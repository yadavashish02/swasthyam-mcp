#include "swasthyam/engine.hpp"

#include "internal.hpp"
#include "pg.hpp"
#include "swasthyam/foods.hpp"
#include "swasthyam/meal_items.hpp"
#include "swasthyam/nutrients.hpp"
#include "swasthyam/provenance.hpp"
#include "swasthyam/tz.hpp"
#include "swasthyam/units.hpp"

#include <algorithm>
#include <exception>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <unordered_map>

namespace swasthyam {

struct Engine::Impl {
    Clock* clock = nullptr;
    std::uint64_t next_id = 1;
    std::unordered_map<UserId, Profile> profiles;
    std::unordered_map<UserId, std::vector<Meal>> meals;
    std::unordered_map<UserId, std::vector<SavedMeal>> saved;
    std::unordered_map<UserId, std::vector<PlannedMeal>> planned;
    std::unordered_map<UserId, std::vector<WaterEntry>> water;
    std::unordered_map<UserId, std::vector<WeightEntry>> weight;
    std::unordered_map<UserId, std::vector<BodyEntry>> body;
    std::unordered_map<UserId, std::vector<SleepEntry>> sleep;
    std::unordered_map<UserId, std::vector<ActivityEntry>> activity;
    std::unordered_map<UserId, Goals> goals;
    std::unordered_map<UserId, std::vector<std::pair<std::string, Goals>>> goal_history;
    std::vector<CatalogFood> catalog;
    std::unique_ptr<PgStore> pg;
    int sync_depth = 0;
    UserId sync_user;
    UserId locked_user;
    bool catalog_dirty = false;
    bool user_dirty = false;
    bool holding_lock = false;

    std::string new_id(const char* prefix) {
        if (pg) return std::string(prefix) + std::to_string(pg->next_id());
        return std::string(prefix) + std::to_string(next_id++);
    }

    PgSnapshot snapshot() const {
        PgSnapshot snap;
        snap.profiles = profiles;
        snap.meals = meals;
        snap.saved = saved;
        snap.planned = planned;
        snap.water = water;
        snap.weight = weight;
        snap.body = body;
        snap.sleep = sleep;
        snap.activity = activity;
        snap.goals = goals;
        snap.goal_history = goal_history;
        snap.catalog = catalog;
        return snap;
    }

    void restore(PgSnapshot snap) {
        profiles = std::move(snap.profiles);
        meals = std::move(snap.meals);
        saved = std::move(snap.saved);
        planned = std::move(snap.planned);
        water = std::move(snap.water);
        weight = std::move(snap.weight);
        body = std::move(snap.body);
        sleep = std::move(snap.sleep);
        activity = std::move(snap.activity);
        goals = std::move(snap.goals);
        goal_history = std::move(snap.goal_history);
        catalog = std::move(snap.catalog);
    }

    void hydrate(const UserId& user_id) {
        if (!pg) return;
        if (sync_depth > 0) {
            ++sync_depth;
            return;
        }
        pg->lock_user(user_id);
        holding_lock = true;
        locked_user = user_id;
        try {
            PgSnapshot snap = snapshot();
            pg->load_catalog(snap.catalog);
            if (!user_id.empty()) pg->load_user(user_id, snap);
            restore(std::move(snap));
            sync_user = user_id;
            catalog_dirty = false;
            user_dirty = false;
            sync_depth = 1;
        } catch (...) {
            pg->abort_user();
            holding_lock = false;
            locked_user.clear();
            throw;
        }
    }

    void flush() {
        if (!pg) return;
        PgSnapshot snap = snapshot();
        if (!sync_user.empty() && user_dirty) pg->save_user(sync_user, snap);
        if (catalog_dirty) pg->save_catalog(snap.catalog);
    }

    void release_sync(bool persist) {
        if (!pg) return;
        if (sync_depth <= 0) return;
        if (--sync_depth == 0) {
            try {
                if (persist) flush();
            } catch (...) {
                if (holding_lock) pg->abort_user();
                holding_lock = false;
                sync_user.clear();
                locked_user.clear();
                catalog_dirty = false;
                user_dirty = false;
                throw;
            }
            if (holding_lock) {
                try {
                    pg->unlock_user(locked_user);
                } catch (...) {
                    holding_lock = false;
                    sync_user.clear();
                    locked_user.clear();
                    catalog_dirty = false;
                    user_dirty = false;
                    throw;
                }
            }
            holding_lock = false;
            sync_user.clear();
            locked_user.clear();
            catalog_dirty = false;
            user_dirty = false;
        }
    }
};

struct Engine::PersistScope {
    Engine::Impl* impl = nullptr;
    explicit PersistScope(Engine::Impl& impl_, const UserId& user_id, bool persist = true) : impl(&impl_) {
        impl->hydrate(user_id);
        if (persist) impl->user_dirty = true;
    }
    // C++11 destructors are noexcept by default. Flush errors must reach guarded().
    ~PersistScope() noexcept(false) {
        if (!impl) return;
        const bool persist = std::uncaught_exceptions() == 0;
        try {
            impl->release_sync(persist);
        } catch (...) {
            if (persist) throw;
        }
    }
    PersistScope(const PersistScope&) = delete;
    PersistScope& operator=(const PersistScope&) = delete;
};

namespace {

template <typename Fn>
auto guarded(Fn fn) -> decltype(fn()) {
    try {
        return fn();
    } catch (const Error& e) {
        using R = decltype(fn());
        return R::failure(e);
    } catch (const std::exception& e) {
        using R = decltype(fn());
        return R::failure(Error{ErrorCode::invalid_argument, e.what()});
    }
}

template <typename T>
T unwrap(Result<T> result) {
    if (!result.ok()) throw result.error();
    return std::move(result.value());
}

std::string now_iso(Clock& clock) { return format_utc_iso(clock.now_ms()); }

std::string today_of(const Profile& profile, Clock& clock) {
    return date_in_tz(now_iso(clock), profile.timezone);
}

int inclusive_days(std::string_view start, std::string_view end) {
    InstantMs a = 0, b = 0;
    if (!try_parse_utc_iso(std::string(start) + "T00:00:00Z", a) ||
        !try_parse_utc_iso(std::string(end) + "T00:00:00Z", b)) {
        invalid("invalid date");
    }
    int diff = static_cast<int>((b - a) / 86400000);
    if (diff < 0) invalid("end date is before start date");
    return diff + 1;
}

void require_calendar(std::string_view date) {
    InstantMs ms = 0;
    if (date.size() != 10 || !try_parse_utc_iso(std::string(date) + "T00:00:00Z", ms)) {
        invalid("invalid date");
    }
}

std::string fnv_hex(std::string_view s) {
    std::uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    std::ostringstream os;
    os << std::hex << h;
    return os.str();
}

std::string nutrient_token(const Nutrient& n) {
    if (!n) return "";
    std::ostringstream os;
    os << std::setprecision(std::numeric_limits<double>::max_digits10) << *n;
    return os.str();
}

std::string meal_type_token(const std::optional<MealType>& type) {
    if (!type) return "";
    switch (*type) {
        case MealType::breakfast: return "breakfast";
        case MealType::second_breakfast: return "second_breakfast";
        case MealType::lunch: return "lunch";
        case MealType::afternoon_snack: return "afternoon_snack";
        case MealType::dinner: return "dinner";
        case MealType::supper: return "supper";
        case MealType::pre_workout: return "pre_workout";
        case MealType::post_workout: return "post_workout";
        case MealType::snack: return "snack";
    }
    return "";
}

std::string nutrients_basis(const Nutrients& n) {
    std::string out;
    for (NutrientKey key : kNutrientKeys) {
        out += "|";
        out += nutrient_token(nutrient_field(n, key));
    }
    return out;
}

bool catalog_visible(const CatalogFood& food, const UserId& user_id) {
    if (food.source != FoodSource::user && !food.owner_id) return true;
    return food.owner_id.has_value() && *food.owner_id == user_id;
}

const CatalogFood* find_food(const std::vector<CatalogFood>& catalog, std::string_view id,
                             const UserId& user_id) {
    for (const auto& f : catalog) {
        if (!catalog_visible(f, user_id)) continue;
        if (f.id == id || f.source_id == id) return &f;
    }
    return nullptr;
}

const CatalogFood* find_food_for_ref(const std::vector<CatalogFood>& catalog, const FoodRef& ref,
                                     const UserId& user_id) {
    if (ref.source == FoodSource::off) {
        std::string digits = normalize_barcode(ref.id);
        if (digits.empty()) return nullptr;
        for (const auto& f : catalog) {
            if (!catalog_visible(f, user_id)) continue;
            if (f.barcode && normalize_barcode(*f.barcode) == digits) return &f;
            if (f.id == ref.id || f.source_id == ref.id) return &f;
        }
        return nullptr;
    }
    if (ref.source == FoodSource::usda) {
        for (const auto& f : catalog) {
            if (!catalog_visible(f, user_id)) continue;
            if (f.source == FoodSource::usda && (f.id == ref.id || f.source_id == ref.id)) return &f;
        }
        return nullptr;
    }
    return find_food(catalog, ref.id, user_id);
}

ReferenceRecord record_from_food(const CatalogFood& food) {
    ReferenceRecord rec;
    rec.source = food.source;
    rec.id = food.id;
    rec.name = food.name;
    rec.per_100g = true;
    rec.values = food.per_100g;
    return rec;
}

NutrientSources sources_for(const Nutrients& values, const std::optional<FoodRef>& ref,
                            const std::vector<std::string>& user_stated,
                            const std::vector<CatalogFood>& catalog, const UserId& user_id) {
    ProvenanceInput in;
    in.values = values;
    in.user_stated = user_stated;
    ReferenceRecord rec;
    if (ref) {
        in.ref = parse_food_ref(*ref);
        const CatalogFood* food = find_food_for_ref(catalog, *ref, user_id);
        if (food) {
            rec = record_from_food(*food);
            in.record = &rec;
        }
        auto resolved = resolve_nutrient_sources(in);
        return resolved.sources;
    }
    return resolve_nutrient_sources(in).sources;
}

bool totals_sent(const Nutrients& n) { return nutrients_have_any(n); }

struct BuiltMeal {
    Nutrients nutrients;
    NutrientSources sources;
    std::vector<MealItem> items;
};

BuiltMeal build_meal_body(const LogMealRequest& req, const std::vector<CatalogFood>& catalog,
                          const UserId& user_id) {
    assert_food_ref_placement(!req.items.empty(), req.food_ref.has_value());
    BuiltMeal built;
    if (!req.items.empty()) {
        if (totals_sent(req.totals)) invalid("items and meal totals cannot be sent together");
        ValidateItemsOptions opts;
        opts.added_sugar_required = req.added_sugar_required;
        auto validated = validate_items(req.items, opts);
        built.items = validated.items;
        built.nutrients = validated.totals;
        for (std::size_t i = 0; i < req.items.size(); ++i) {
            built.items[i].sources =
                sources_for(built.items[i].nutrients, req.items[i].food_ref, req.items[i].user_stated,
                            catalog, user_id);
        }
        built.sources = sources_for(built.nutrients, std::nullopt, req.user_stated, catalog, user_id);
        return built;
    }
    if (!req.totals.calories || !req.totals.protein_g || !req.totals.carbs_g || !req.totals.fat_g) {
        invalid("calories, protein, carbs and fat are required");
    }
    if (!added_sugar_within_total(req.totals.added_sugar_g, req.totals.sugar_g)) {
        invalid("added sugar cannot exceed total sugar");
    }
    if (req.added_sugar_required && req.totals.sugar_g && !req.totals.added_sugar_g) {
        invalid("added sugar is required when sugar is given");
    }
    assert_meal_totals(req.totals);
    built.nutrients = req.totals;
    built.sources = sources_for(req.totals, req.food_ref, req.user_stated, catalog, user_id);
    return built;
}

std::string resolve_manual_time(const std::optional<std::string>& raw, const Profile& profile, Clock& clock) {
    if (!raw || trim_copy(*raw).empty()) return now_iso(clock);
    return resolve_write_logged_at(*raw, profile.timezone, clock.now_ms()).instant_utc;
}

Goals goals_on_date(const std::unordered_map<UserId, std::vector<std::pair<std::string, Goals>>>& history,
                    const std::unordered_map<UserId, Goals>& goals, const UserId& user_id,
                    std::string_view date) {
    auto hit = history.find(user_id);
    if (hit == history.end() || hit->second.empty()) {
        auto g = goals.find(user_id);
        return g == goals.end() ? Goals{} : g->second;
    }
    const Goals* chosen = &hit->second.front().second;
    std::string best;
    for (const auto& row : hit->second) {
        if (row.first <= date && row.first >= best) {
            best = row.first;
            chosen = &row.second;
        }
    }
    return *chosen;
}

}  // namespace

Engine Engine::in_memory(Clock& clock) {
    auto impl = std::make_unique<Impl>();
    impl->clock = &clock;
    return Engine(std::move(impl));
}

Engine Engine::postgres(Clock& clock, std::string_view conninfo) {
    try {
        auto impl = std::make_unique<Impl>();
        impl->clock = &clock;
        impl->pg = std::make_unique<PgStore>(std::string(conninfo));
        impl->pg->load_catalog(impl->catalog);
        return Engine(std::move(impl));
    } catch (const Error&) {
        throw;
    } catch (const std::exception& e) {
        throw Error(ErrorCode::invalid_argument, e.what());
    }
}

Engine Engine::postgres_from_env(Clock& clock) {
    return postgres(clock, postgres_conninfo_from_env());
}

Engine::Engine(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;
Engine::~Engine() = default;

Result<Profile> Engine::ensure_profile(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        if (user_id.empty()) invalid("user_id is required");
        auto it = impl_->profiles.find(user_id);
        if (it == impl_->profiles.end()) {
            Profile p;
            p.user_id = user_id;
            p.timezone = kDefaultTimezone;
            impl_->profiles[user_id] = p;
            impl_->user_dirty = true;
            it = impl_->profiles.find(user_id);
        }
        return Result<Profile>::success(it->second);
    });
}

Result<Profile> Engine::get_profile(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto it = impl_->profiles.find(user_id);
        if (it == impl_->profiles.end()) fail(ErrorCode::not_found, "profile not found");
        return Result<Profile>::success(it->second);
    });
}

Result<Profile> Engine::set_timezone(const UserId& user_id, std::string_view tz) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = ensure_profile(user_id);
        if (!profile.ok()) return profile;
        if (!validate_tz(tz)) invalid("unknown timezone");
        impl_->profiles[user_id].timezone = std::string(tz);
        impl_->profiles[user_id].timezone_saved = true;
        return Result<Profile>::success(impl_->profiles[user_id]);
    });
}

Result<Profile> Engine::set_weight_unit(const UserId& user_id, WeightUnit unit) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        unwrap(ensure_profile(user_id));
        impl_->profiles[user_id].weight_unit = unit;
        return Result<Profile>::success(impl_->profiles[user_id]);
    });
}

Result<Profile> Engine::set_length_unit(const UserId& user_id, LengthUnit unit) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        unwrap(ensure_profile(user_id));
        impl_->profiles[user_id].length_unit = unit;
        return Result<Profile>::success(impl_->profiles[user_id]);
    });
}

Result<Profile> Engine::set_alcohol_tracking(const UserId& user_id, bool enabled) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        unwrap(ensure_profile(user_id));
        impl_->profiles[user_id].alcohol_tracking = enabled;
        return Result<Profile>::success(impl_->profiles[user_id]);
    });
}

Result<Profile> Engine::set_language(const UserId& user_id, std::string_view language) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        unwrap(ensure_profile(user_id));
        impl_->profiles[user_id].language = std::string(language);
        return Result<Profile>::success(impl_->profiles[user_id]);
    });
}

Result<Profile> Engine::set_activity_credit(const UserId& user_id, std::optional<int> pct) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        unwrap(ensure_profile(user_id));
        if (pct && (*pct < 0 || *pct > 100)) invalid("activity credit must be 0 to 100");
        impl_->profiles[user_id].activity_credit_pct = pct;
        return Result<Profile>::success(impl_->profiles[user_id]);
    });
}

Result<CurrentTime> Engine::current_time(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = ensure_profile(user_id);
        if (!profile.ok()) return Result<CurrentTime>::failure(profile.error());
        CurrentTime t;
        t.timezone = profile.value().timezone;
        t.utc_instant = now_iso(*impl_->clock);
        t.local_datetime = format_local_datetime(t.utc_instant, t.timezone);
        t.local_date = date_in_tz(t.utc_instant, t.timezone);
        t.weekday = weekday_in_tz(t.utc_instant, t.timezone);
        return Result<CurrentTime>::success(t);
    });
}

Result<Meal> Engine::log_meal(const UserId& user_id, const LogMealRequest& req) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        if (req.idempotency_key && !req.idempotency_key->empty()) {
            for (const auto& meal : impl_->meals[user_id]) {
                if (meal.idempotency_key == *req.idempotency_key) return Result<Meal>::success(meal);
            }
        }
        auto built = build_meal_body(req, impl_->catalog, user_id);
        Meal meal;
        meal.id = impl_->new_id("meal-");
        meal.user_id = user_id;
        meal.logged_at = resolve_manual_time(req.logged_at, profile, *impl_->clock);
        meal.meal_type = req.meal_type;
        meal.description = req.description;
        meal.notes = req.notes;
        meal.nutrients = built.nutrients;
        meal.sources = built.sources;
        meal.items = built.items;
        meal.idempotency_key =
            (req.idempotency_key && !req.idempotency_key->empty()) ? *req.idempotency_key : "";
        impl_->meals[user_id].push_back(meal);
        return Result<Meal>::success(meal);
    });
}

Result<Meal> Engine::update_meal(const UserId& user_id, const UpdateMealRequest& req) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        auto& rows = impl_->meals[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const Meal& m) { return m.id == req.meal_id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "meal not found");
        Meal next = *it;
        if (req.logged_at) next.logged_at = resolve_manual_time(req.logged_at, profile, *impl_->clock);
        if (req.meal_type) next.meal_type = req.meal_type;
        if (req.description) next.description = *req.description;
        if (req.notes) next.notes = req.notes;
        if (req.items) {
            if (req.totals && totals_sent(*req.totals)) invalid("items and meal totals cannot be sent together");
            LogMealRequest body;
            body.items = *req.items;
            body.added_sugar_required = req.added_sugar_required;
            auto built = build_meal_body(body, impl_->catalog, user_id);
            next.items = built.items;
            next.nutrients = built.nutrients;
            next.sources = built.sources;
        } else if (req.totals) {
            if (!next.items.empty()) invalid("totals-only update is refused when the meal has items");
            LogMealRequest body;
            body.totals = *req.totals;
            body.added_sugar_required = req.added_sugar_required;
            auto built = build_meal_body(body, impl_->catalog, user_id);
            next.nutrients = built.nutrients;
            next.sources = built.sources;
        }
        *it = std::move(next);
        return Result<Meal>::success(*it);
    });
}

Result<void> Engine::delete_meal(const UserId& user_id, const Id& meal_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->meals[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const Meal& m) { return m.id == meal_id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "meal not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<Meal> Engine::get_meal(const UserId& user_id, const Id& meal_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        for (const auto& meal : impl_->meals[user_id]) {
            if (meal.id == meal_id) return Result<Meal>::success(meal);
        }
        fail(ErrorCode::not_found, "meal not found");
    });
}

Result<std::vector<Meal>> Engine::get_meals_today(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        return get_meals_by_date(user_id, today_of(profile, *impl_->clock));
    });
}

Result<std::vector<Meal>> Engine::get_meals_by_date(const UserId& user_id, std::string_view date) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(date);
        std::vector<Meal> out;
        for (const auto& meal : impl_->meals[user_id]) {
            if (date_in_tz(meal.logged_at, profile.timezone) == date) out.push_back(meal);
        }
        return Result<std::vector<Meal>>::success(std::move(out));
    });
}

Result<std::vector<Meal>> Engine::get_meals_by_date_range(const UserId& user_id, std::string_view start,
                                                          std::string_view end) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(start);
        require_calendar(end);
        if (inclusive_days(start, end) > kMealsRangeMaxDays) invalid("meal range is too long");
        std::vector<Meal> out;
        for (const auto& meal : impl_->meals[user_id]) {
            std::string date = date_in_tz(meal.logged_at, profile.timezone);
            if (date >= start && date <= end) out.push_back(meal);
        }
        return Result<std::vector<Meal>>::success(std::move(out));
    });
}

Result<std::vector<Meal>> Engine::search_meals(const UserId& user_id, std::string_view query) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        std::string q = ascii_lower(trim_copy(query));
        if (q.empty()) invalid("search query is empty");
        std::vector<Meal> out;
        for (const auto& meal : impl_->meals[user_id]) {
            bool hit = ascii_lower(meal.description).find(q) != std::string::npos;
            if (!hit && meal.notes && ascii_lower(*meal.notes).find(q) != std::string::npos) hit = true;
            if (!hit) {
                for (const auto& item : meal.items) {
                    if (ascii_lower(item.name).find(q) != std::string::npos) {
                        hit = true;
                        break;
                    }
                }
            }
            if (hit) out.push_back(meal);
        }
        return Result<std::vector<Meal>>::success(std::move(out));
    });
}

Result<SavedMeal> Engine::save_meal(const UserId& user_id, std::string_view name, const LogMealRequest& req) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        unwrap(ensure_profile(user_id));
        std::string n = normalize_name(name);
        if (n.empty() || n.size() > static_cast<std::size_t>(kMaxSavedMealNameChars)) {
            invalid("saved meal name is invalid");
        }
        if (impl_->saved[user_id].size() >= static_cast<std::size_t>(kMaxSavedMeals)) {
            invalid("saved meal limit reached");
        }
        std::string folded = ascii_lower(n);
        for (const auto& s : impl_->saved[user_id]) {
            if (ascii_lower(s.name) == folded) fail(ErrorCode::conflict, "saved meal name exists");
            if (ascii_lower(s.id) == folded) fail(ErrorCode::conflict, "saved meal name exists");
        }
        auto built = build_meal_body(req, impl_->catalog, user_id);
        SavedMeal saved;
        saved.id = impl_->new_id("saved-");
        saved.user_id = user_id;
        saved.name = n;
        saved.meal_type = req.meal_type;
        saved.nutrients = built.nutrients;
        saved.items = built.items;
        impl_->saved[user_id].push_back(saved);
        return Result<SavedMeal>::success(saved);
    });
}

Result<std::vector<SavedMeal>> Engine::get_saved_meals(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        return Result<std::vector<SavedMeal>>::success(impl_->saved[user_id]);
    });
}

Result<Meal> Engine::log_saved_meal(const UserId& user_id, std::string_view name, double servings,
                                    const std::vector<std::pair<std::string, double>>& item_amounts,
                                    const std::vector<std::string>& leave_out,
                                    std::optional<std::string> logged_at) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        const SavedMeal* found = nullptr;
        std::string q = ascii_lower(normalize_name(name));
        for (const auto& s : impl_->saved[user_id]) {
            if (ascii_lower(s.id) == q) {
                found = &s;
                break;
            }
        }
        if (!found) {
            for (const auto& s : impl_->saved[user_id]) {
                if (ascii_lower(s.name) == q) found = &s;
            }
        }
        if (!found) fail(ErrorCode::not_found, "saved meal not found");
        SavedMealScale scale;
        scale.servings = servings;
        scale.item_amounts = item_amounts;
        scale.leave_out = leave_out;
        Meal meal;
        meal.id = impl_->new_id("meal-");
        meal.user_id = user_id;
        meal.logged_at = resolve_manual_time(logged_at, profile, *impl_->clock);
        meal.meal_type = found->meal_type;
        meal.description = found->name;
        meal.saved_meal_id = found->id;
        auto scaled = scale_saved_meal(found->items, found->nutrients, scale);
        meal.items = scaled.items;
        meal.nutrients = scaled.totals;
        meal.sources = sources_for(meal.nutrients, std::nullopt, {}, impl_->catalog, user_id);
        impl_->meals[user_id].push_back(meal);
        return Result<Meal>::success(meal);
    });
}

Result<SavedMeal> Engine::update_saved_meal(const UserId& user_id, const Id& id, std::string_view name,
                                            const LogMealRequest& req) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        unwrap(ensure_profile(user_id));
        auto& rows = impl_->saved[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const SavedMeal& s) { return s.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "saved meal not found");
        std::string n = normalize_name(name);
        if (n.empty() || n.size() > static_cast<std::size_t>(kMaxSavedMealNameChars)) {
            invalid("saved meal name is invalid");
        }
        for (const auto& s : rows) {
            if (s.id != id && ascii_lower(s.name) == ascii_lower(n)) {
                fail(ErrorCode::conflict, "saved meal name exists");
            }
            if (s.id != id && ascii_lower(s.id) == ascii_lower(n)) {
                fail(ErrorCode::conflict, "saved meal name exists");
            }
        }
        auto built = build_meal_body(req, impl_->catalog, user_id);
        it->name = n;
        it->meal_type = req.meal_type;
        it->nutrients = built.nutrients;
        it->items = built.items;
        return Result<SavedMeal>::success(*it);
    });
}

Result<void> Engine::delete_saved_meal(const UserId& user_id, const Id& id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->saved[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const SavedMeal& s) { return s.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "saved meal not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<PlannedMeal> Engine::plan_meal(const UserId& user_id, std::string_view planned_for,
                                      const LogMealRequest& req) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        if (impl_->planned[user_id].size() >= static_cast<std::size_t>(kMaxPlannedMeals)) {
            invalid("planned meal limit reached");
        }
        auto parsed = parse_logged_at(planned_for, profile.timezone);
        if (!parsed.ok) invalid("planned_for is invalid");
        std::string local = parsed.value.local_date.value_or(date_in_tz(parsed.value.instant_utc, profile.timezone));
        std::string today = today_of(profile, *impl_->clock);
        if (local < today) invalid("planned_for is in the past");
        if (local > shift_local_date(today, kPlanAheadMaxDays)) invalid("planned_for is too far ahead");
        auto built = build_meal_body(req, impl_->catalog, user_id);
        PlannedMeal plan;
        plan.id = impl_->new_id("plan-");
        plan.user_id = user_id;
        plan.planned_for = parsed.value.instant_utc;
        plan.meal_type = req.meal_type;
        plan.description = req.description;
        plan.notes = req.notes;
        plan.nutrients = built.nutrients;
        plan.items = built.items;
        impl_->planned[user_id].push_back(plan);
        return Result<PlannedMeal>::success(plan);
    });
}

Result<std::vector<PlannedMeal>> Engine::get_meal_plan(const UserId& user_id, std::string_view start,
                                                       std::string_view end) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(start);
        require_calendar(end);
        inclusive_days(start, end);
        std::vector<PlannedMeal> out;
        for (const auto& p : impl_->planned[user_id]) {
            std::string date = date_in_tz(p.planned_for, profile.timezone);
            if (date >= start && date <= end) out.push_back(p);
        }
        return Result<std::vector<PlannedMeal>>::success(std::move(out));
    });
}

Result<Meal> Engine::confirm_planned_meal(const UserId& user_id, const Id& plan_id,
                                          std::optional<std::string> logged_at) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        auto& rows = impl_->planned[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const PlannedMeal& p) { return p.id == plan_id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "planned meal not found");
        Meal meal;
        meal.id = impl_->new_id("meal-");
        meal.user_id = user_id;
        if (logged_at) {
            meal.logged_at = resolve_manual_time(logged_at, profile, *impl_->clock);
        } else {
            InstantMs planned_ms = parse_utc_iso(it->planned_for);
            meal.logged_at = planned_ms <= impl_->clock->now_ms() ? it->planned_for : now_iso(*impl_->clock);
        }
        meal.meal_type = it->meal_type;
        meal.description = it->description;
        meal.notes = it->notes;
        meal.nutrients = it->nutrients;
        meal.items = it->items;
        meal.sources = sources_for(meal.nutrients, std::nullopt, {}, impl_->catalog, user_id);
        rows.erase(it);
        impl_->meals[user_id].push_back(meal);
        return Result<Meal>::success(meal);
    });
}

Result<PlannedMeal> Engine::update_planned_meal(const UserId& user_id, const Id& plan_id,
                                                std::optional<std::string> planned_for,
                                                std::optional<MealType> meal_type,
                                                std::optional<std::string> description,
                                                std::optional<std::string> notes) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        auto& rows = impl_->planned[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const PlannedMeal& p) { return p.id == plan_id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "planned meal not found");
        if (planned_for) {
            auto parsed = parse_logged_at(*planned_for, profile.timezone);
            if (!parsed.ok) invalid("planned_for is invalid");
            std::string local =
                parsed.value.local_date.value_or(date_in_tz(parsed.value.instant_utc, profile.timezone));
            std::string today = today_of(profile, *impl_->clock);
            if (local < today) invalid("planned_for is in the past");
            if (local > shift_local_date(today, kPlanAheadMaxDays)) invalid("planned_for is too far ahead");
            it->planned_for = parsed.value.instant_utc;
        }
        if (meal_type) it->meal_type = meal_type;
        if (description) it->description = *description;
        if (notes) it->notes = notes;
        return Result<PlannedMeal>::success(*it);
    });
}

Result<void> Engine::delete_planned_meal(const UserId& user_id, const Id& plan_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->planned[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const PlannedMeal& p) { return p.id == plan_id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "planned meal not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<void> Engine::seed_catalog(const std::vector<CatalogFood>& foods) {
    return guarded([&] {
        PersistScope sync(*impl_, "");
        impl_->catalog = foods;
        impl_->catalog_dirty = true;
        return Result<void>::success();
    });
}

Result<std::vector<FoodSearchHit>> Engine::search_foods(const UserId& user_id, std::string_view query,
                                                        std::optional<std::string> locale) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        std::string loc = locale.value_or(profile.language.value_or("en"));
        return Result<std::vector<FoodSearchHit>>::success(rank_foods(impl_->catalog, query, user_id, loc));
    });
}

Result<FoodMacros> Engine::get_food_macros(const UserId& user_id, std::string_view food_id,
                                           std::optional<double> amount_g) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        const CatalogFood* food = find_food(impl_->catalog, food_id, user_id);
        if (!food) fail(ErrorCode::not_found, "food not found");
        double amount = amount_g.value_or(100.0);
        if (!finite_number(amount) || amount <= 0) invalid("amount_g must be positive");
        FoodMacros out;
        out.food = *food;
        out.amount_g = amount;
        out.nutrients = scale_per_100g(food->per_100g, amount);
        return Result<FoodMacros>::success(out);
    });
}

Result<FoodMacros> Engine::get_food_macros_by_fdc_id(const UserId& user_id, std::string_view fdc_id,
                                                    std::optional<double> amount_g) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        const CatalogFood* food = nullptr;
        for (const auto& f : impl_->catalog) {
            if (f.source == FoodSource::usda && (f.source_id == fdc_id || f.id == fdc_id)) food = &f;
        }
        if (!food) fail(ErrorCode::not_found, "food not found");
        return get_food_macros(user_id, food->id, amount_g);
    });
}

Result<CatalogFood> Engine::lookup_barcode(const UserId& user_id, std::string_view barcode) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        std::string digits = normalize_barcode(barcode);
        if (digits.empty()) invalid("invalid barcode");
        for (const auto& f : impl_->catalog) {
            if (f.barcode && normalize_barcode(*f.barcode) == digits) {
                if (!catalog_visible(f, user_id)) continue;
                return Result<CatalogFood>::success(f);
            }
        }
        fail(ErrorCode::not_found, "barcode not found");
    });
}

Result<WaterEntry> Engine::log_water(const UserId& user_id, int amount_ml, std::optional<std::string> logged_at) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        if (amount_ml < 1 || amount_ml > kMaxWaterMl) invalid("water amount is out of range");
        WaterEntry row;
        row.id = impl_->new_id("water-");
        row.user_id = user_id;
        row.logged_at = resolve_manual_time(logged_at, profile, *impl_->clock);
        row.amount_ml = amount_ml;
        impl_->water[user_id].push_back(row);
        return Result<WaterEntry>::success(row);
    });
}

Result<std::vector<WaterEntry>> Engine::get_water_today(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        return get_water_by_date(user_id, today_of(profile, *impl_->clock));
    });
}

Result<std::vector<WaterEntry>> Engine::get_water_by_date(const UserId& user_id, std::string_view date) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(date);
        std::vector<WaterEntry> out;
        for (const auto& row : impl_->water[user_id]) {
            if (date_in_tz(row.logged_at, profile.timezone) == date) out.push_back(row);
        }
        return Result<std::vector<WaterEntry>>::success(std::move(out));
    });
}

Result<void> Engine::delete_water(const UserId& user_id, const Id& id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->water[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const WaterEntry& r) { return r.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "water entry not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<WeightEntry> Engine::log_weight(const UserId& user_id, double value, std::optional<WeightUnit> unit,
                                       std::optional<std::string> logged_at) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        WeightUnit u = pick_write_unit(unit, profile.weight_unit);
        int grams = to_grams(value, u);
        if (!is_plausible_weight_grams(grams)) invalid("weight is outside the plausible range");
        std::string when = resolve_manual_time(logged_at, profile, *impl_->clock);
        std::string key = fnv_hex(user_id + "|" + std::to_string(grams) + "|" + when);
        for (const auto& row : impl_->weight[user_id]) {
            if (row.idempotency_key == key) return Result<WeightEntry>::success(row);
        }
        WeightEntry row;
        row.id = impl_->new_id("weight-");
        row.user_id = user_id;
        row.logged_at = when;
        row.weight_g = grams;
        row.value_entered = value;
        row.entered_unit = u;
        row.idempotency_key = key;
        impl_->weight[user_id].push_back(row);
        return Result<WeightEntry>::success(row);
    });
}

Result<std::vector<WeightEntry>> Engine::get_weight_today(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        return get_weight_by_date(user_id, today_of(profile, *impl_->clock));
    });
}

Result<std::vector<WeightEntry>> Engine::get_weight_by_date(const UserId& user_id, std::string_view date) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(date);
        std::vector<WeightEntry> out;
        for (const auto& row : impl_->weight[user_id]) {
            if (date_in_tz(row.logged_at, profile.timezone) == date) out.push_back(row);
        }
        return Result<std::vector<WeightEntry>>::success(std::move(out));
    });
}

Result<std::vector<WeightEntry>> Engine::get_weight_by_date_range(const UserId& user_id, std::string_view start,
                                                                  std::string_view end) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(start);
        require_calendar(end);
        if (inclusive_days(start, end) > kWeightRangeMaxDays) invalid("weight range is too long");
        std::vector<WeightEntry> out;
        for (const auto& row : impl_->weight[user_id]) {
            std::string date = date_in_tz(row.logged_at, profile.timezone);
            if (date >= start && date <= end) out.push_back(row);
        }
        return Result<std::vector<WeightEntry>>::success(std::move(out));
    });
}

Result<std::vector<TrendPointWeight>> Engine::get_weight_trends(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        auto days = daily_weight_averages(impl_->weight[user_id], profile.timezone);
        return Result<std::vector<TrendPointWeight>>::success(trend_series(days));
    });
}

Result<WeightEntry> Engine::update_weight(const UserId& user_id, const Id& id, double value,
                                          std::optional<WeightUnit> unit) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        auto& rows = impl_->weight[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const WeightEntry& r) { return r.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "weight entry not found");
        WeightUnit u = pick_write_unit(unit, profile.weight_unit);
        int grams = to_grams(value, u);
        if (!is_plausible_weight_grams(grams)) invalid("weight is outside the plausible range");
        std::string key = fnv_hex(user_id + "|" + std::to_string(grams) + "|" + it->logged_at);
        for (const auto& row : rows) {
            if (row.id != it->id && row.idempotency_key == key) {
                fail(ErrorCode::conflict, "weight already logged for this value and time");
            }
        }
        it->weight_g = grams;
        it->value_entered = value;
        it->entered_unit = u;
        it->idempotency_key = key;
        return Result<WeightEntry>::success(*it);
    });
}

Result<void> Engine::delete_weight(const UserId& user_id, const Id& id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->weight[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const WeightEntry& r) { return r.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "weight entry not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<BodyEntry> Engine::log_body_measurement(const UserId& user_id, BodyKind kind, double value,
                                               std::optional<LengthUnit> unit,
                                               std::optional<std::string> logged_at) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        LengthUnit u = pick_length_write_unit(unit, profile.length_unit);
        int mm = assert_plausible_length(kind, value, u);
        BodyEntry row;
        row.id = impl_->new_id("body-");
        row.user_id = user_id;
        row.logged_at = resolve_manual_time(logged_at, profile, *impl_->clock);
        row.kind = kind;
        row.value_mm = mm;
        row.value_entered = value;
        row.entered_unit = u;
        impl_->body[user_id].push_back(row);
        return Result<BodyEntry>::success(row);
    });
}

Result<std::vector<BodyEntry>> Engine::get_body_measurements(const UserId& user_id, std::optional<BodyKind> kind) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        std::vector<BodyEntry> out;
        for (const auto& row : impl_->body[user_id]) {
            if (!kind || row.kind == *kind) out.push_back(row);
        }
        return Result<std::vector<BodyEntry>>::success(std::move(out));
    });
}

Result<BodyEntry> Engine::update_body_measurement(const UserId& user_id, const Id& id, double value,
                                                  std::optional<LengthUnit> unit) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        auto& rows = impl_->body[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const BodyEntry& r) { return r.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "body measurement not found");
        LengthUnit u = pick_length_write_unit(unit, profile.length_unit);
        it->value_mm = assert_plausible_length(it->kind, value, u);
        it->value_entered = value;
        it->entered_unit = u;
        return Result<BodyEntry>::success(*it);
    });
}

Result<void> Engine::delete_body_measurement(const UserId& user_id, const Id& id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->body[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const BodyEntry& r) { return r.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "body measurement not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<ActivityEntry> Engine::log_active_calories(const UserId& user_id, int kcal, std::optional<std::string> note,
                                                  std::optional<std::string> logged_at) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        if (kcal < kActiveKcalMin || kcal > kActiveKcalMax) invalid("kcal is out of range");
        std::string when = resolve_manual_time(logged_at, profile, *impl_->clock);
        std::string key = fnv_hex(user_id + "|" + std::to_string(kcal) + "|" + note.value_or("") + "|" + when);
        for (const auto& row : impl_->activity[user_id]) {
            if (row.idempotency_key == key) return Result<ActivityEntry>::success(row);
        }
        ActivityEntry row;
        row.id = impl_->new_id("act-");
        row.user_id = user_id;
        row.logged_at = when;
        row.kcal = kcal;
        row.credit_pct = activity_credit_pct(profile.activity_credit_pct);
        row.note = note;
        row.idempotency_key = key;
        impl_->activity[user_id].push_back(row);
        return Result<ActivityEntry>::success(row);
    });
}

Result<std::vector<ActivityEntry>> Engine::get_active_calories(const UserId& user_id, std::string_view date) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(date);
        std::vector<ActivityEntry> out;
        for (const auto& row : impl_->activity[user_id]) {
            if (date_in_tz(row.logged_at, profile.timezone) == date) out.push_back(row);
        }
        return Result<std::vector<ActivityEntry>>::success(std::move(out));
    });
}

Result<void> Engine::delete_active_calories(const UserId& user_id, const Id& id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->activity[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const ActivityEntry& r) { return r.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "activity entry not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<SleepEntry> Engine::log_sleep(const UserId& user_id, const SleepInput& input) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        SleepInput resolved = input;
        if (resolved.bed_time) {
            resolved.bed_time =
                resolve_write_logged_at(*resolved.bed_time, profile.timezone, impl_->clock->now_ms(),
                                        WriteTimeField::bed_time)
                    .instant_utc;
        }
        if (resolved.wake_time) {
            resolved.wake_time =
                resolve_write_logged_at(*resolved.wake_time, profile.timezone, impl_->clock->now_ms(),
                                        WriteTimeField::wake_time)
                    .instant_utc;
        }
        std::string today = today_of(profile, *impl_->clock);
        std::optional<std::string_view> date;
        if (resolved.date) date = *resolved.date;
        std::optional<std::string_view> wake;
        if (resolved.wake_time) wake = *resolved.wake_time;
        std::string sleep_date = resolve_sleep_date(date, wake, profile.timezone, today);
        if (auto err = sleep_entry_error(resolved, sleep_date, profile.timezone, impl_->clock->now_ms())) {
            invalid(*err);
        }
        for (auto& row : impl_->sleep[user_id]) {
            if (row.sleep_date != sleep_date) continue;
            bool same = row.asleep_minutes == resolved.asleep_minutes && row.bed_time == resolved.bed_time &&
                        row.wake_time == resolved.wake_time && row.notes == resolved.notes;
            if (same) return Result<SleepEntry>::success(row);
            fail(ErrorCode::conflict, "sleep already logged for this date");
        }
        SleepEntry row;
        row.id = impl_->new_id("sleep-");
        row.user_id = user_id;
        row.sleep_date = sleep_date;
        row.asleep_minutes = resolved.asleep_minutes;
        row.bed_time = resolved.bed_time;
        row.wake_time = resolved.wake_time;
        row.notes = resolved.notes;
        impl_->sleep[user_id].push_back(row);
        return Result<SleepEntry>::success(row);
    });
}

Result<std::vector<SleepEntry>> Engine::get_sleep(const UserId& user_id, std::string_view start,
                                                  std::string_view end) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        require_calendar(start);
        require_calendar(end);
        if (inclusive_days(start, end) > kSleepRangeMaxDays) invalid("sleep range is too long");
        std::vector<SleepEntry> out;
        for (const auto& row : impl_->sleep[user_id]) {
            if (row.sleep_date >= start && row.sleep_date <= end) out.push_back(row);
        }
        return Result<std::vector<SleepEntry>>::success(std::move(out));
    });
}

Result<void> Engine::delete_sleep(const UserId& user_id, const Id& id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto& rows = impl_->sleep[user_id];
        auto it = std::find_if(rows.begin(), rows.end(), [&](const SleepEntry& r) { return r.id == id; });
        if (it == rows.end()) fail(ErrorCode::not_found, "sleep entry not found");
        rows.erase(it);
        return Result<void>::success();
    });
}

Result<Goals> Engine::set_nutrition_goals(const UserId& user_id, const Goals& goals) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        impl_->goals[user_id] = goals;
        impl_->goal_history[user_id].push_back({today_of(profile, *impl_->clock), goals});
        return Result<Goals>::success(goals);
    });
}

Result<Goals> Engine::get_nutrition_goals(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        unwrap(ensure_profile(user_id));
        auto it = impl_->goals.find(user_id);
        if (it == impl_->goals.end()) return Result<Goals>::success(Goals{});
        return Result<Goals>::success(it->second);
    });
}

Result<GoalProgress> Engine::get_goal_progress(const UserId& user_id, std::optional<std::string> date) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        std::string day = date.value_or(today_of(profile, *impl_->clock));
        require_calendar(day);
        auto meals = unwrap(get_meals_by_date(user_id, day));
        auto water = unwrap(get_water_by_date(user_id, day));
        auto activity = unwrap(get_active_calories(user_id, day));
        GoalProgress p;
        p.date = day;
        std::vector<Nutrients> values;
        for (const auto& m : meals) values.push_back(m.nutrients);
        p.intake = values.empty() ? Nutrients{} : sum_nutrients(values);
        if (!values.empty()) {
            if (!p.intake.calories) p.intake.calories = 0;
            if (!p.intake.protein_g) p.intake.protein_g = 0;
            if (!p.intake.carbs_g) p.intake.carbs_g = 0;
            if (!p.intake.fat_g) p.intake.fat_g = 0;
        }
        p.goals = goals_on_date(impl_->goal_history, impl_->goals, user_id, day);
        for (const auto& w : water) p.water_ml += w.amount_ml;
        if (!activity.empty()) {
            auto totals = sum_activity(activity);
            p.credited_activity_kcal = totals.credited_kcal;
            int intake = static_cast<int>(std::lround(p.intake.calories.value_or(0)));
            p.net_intake_kcal = net_intake_kcal(intake, totals.credited_kcal);
        }
        return Result<GoalProgress>::success(p);
    });
}

Result<NutritionSummary> Engine::get_nutrition_summary(const UserId& user_id, std::string_view start,
                                                       std::string_view end) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        require_calendar(start);
        require_calendar(end);
        if (inclusive_days(start, end) > kSummaryRangeMaxDays) invalid("summary range is too long");
        auto buckets = build_daily_buckets(impl_->meals[user_id], impl_->water[user_id], start, end,
                                           profile.timezone);
        return Result<NutritionSummary>::success(summarize(buckets));
    });
}

Result<Digest> Engine::get_digest(const UserId& user_id, std::string_view period) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        std::string today = today_of(profile, *impl_->clock);
        std::string start = today;
        std::string end = today;
        std::string prev_start = shift_local_date(today, -1);
        std::string prev_end = prev_start;
        if (period == "yesterday") {
            start = end = shift_local_date(today, -1);
            prev_start = prev_end = shift_local_date(today, -2);
        } else if (period == "last_7_days") {
            end = shift_local_date(today, -1);
            start = shift_local_date(end, -6);
            prev_end = shift_local_date(start, -1);
            prev_start = shift_local_date(prev_end, -6);
        } else if (period == "last_30_days") {
            end = shift_local_date(today, -1);
            start = shift_local_date(end, -29);
            prev_end = shift_local_date(start, -1);
            prev_start = shift_local_date(prev_end, -29);
        } else if (period != "today") {
            invalid("unknown digest period");
        }
        Digest d;
        d.period = std::string(period);
        d.current = unwrap(get_nutrition_summary(user_id, start, end));
        d.previous = unwrap(get_nutrition_summary(user_id, prev_start, prev_end));
        return Result<Digest>::success(d);
    });
}

Result<Trends> Engine::get_trends(const UserId& user_id, int days) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        if (days < 1 || days > kSummaryRangeMaxDays) invalid("trend window is out of range");
        std::string end = today_of(profile, *impl_->clock);
        std::string start = shift_local_date(end, -(days - 1));
        auto buckets =
            build_daily_buckets(impl_->meals[user_id], impl_->water[user_id], start, end, profile.timezone);
        return Result<Trends>::success(compute_trends(buckets));
    });
}

Result<std::vector<MealPattern>> Engine::get_meal_patterns(const UserId& user_id, int days) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = unwrap(ensure_profile(user_id));
        if (days < 1 || days > kSummaryRangeMaxDays) invalid("pattern window is out of range");
        std::string end = today_of(profile, *impl_->clock);
        std::string start = shift_local_date(end, -(days - 1));
        auto buckets =
            build_daily_buckets(impl_->meals[user_id], impl_->water[user_id], start, end, profile.timezone);
        return Result<std::vector<MealPattern>>::success(compute_meal_patterns(buckets));
    });
}

Result<ImportResult> Engine::bulk_import_meals(const UserId& user_id, const std::vector<ImportRow>& rows) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        auto profile = unwrap(ensure_profile(user_id));
        if (rows.size() > static_cast<std::size_t>(kMaxImportRows)) invalid("import row cap exceeded");
        ImportResult result;
        result.status = "ok";
        std::unordered_map<std::string, int> ordinals;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            ImportRowResult row;
            row.index = static_cast<int>(i);
            try {
                const auto& in = rows[i];
                std::string tz = profile.timezone;
                if (in.timezone && !trim_copy(*in.timezone).empty()) {
                    if (!validate_tz(*in.timezone)) invalid("unrecognized timezone");
                    tz = *in.timezone;
                }
                if (!in.logged_at) invalid("logged_at is missing");
                auto parsed = resolve_import_logged_at(*in.logged_at, tz, impl_->clock->now_ms());
                if (!in.nutrients.calories || !in.nutrients.protein_g || !in.nutrients.carbs_g ||
                    !in.nutrients.fat_g) {
                    invalid("import row needs calories, protein, carbs and fat");
                }
                if (!added_sugar_within_total(in.nutrients.added_sugar_g, in.nutrients.sugar_g)) {
                    invalid("added sugar cannot exceed total sugar");
                }
                assert_meal_totals(in.nutrients);
                std::string basis;
                if (in.source_id && !in.source_id->empty()) {
                    basis = "src:" + *in.source_id;
                } else {
                    basis = fnv_hex(user_id + "|" + in.description + "|" + parsed.instant_utc + "|" +
                                    meal_type_token(in.meal_type) + nutrients_basis(in.nutrients));
                }
                int ordinal = ordinals[basis]++;
                std::string key = "import:" + basis + ":" + std::to_string(ordinal);
                Meal* existing = nullptr;
                for (auto& meal : impl_->meals[user_id]) {
                    if (meal.idempotency_key == key) existing = &meal;
                }
                if (existing) {
                    row.status = "deduplicated";
                    row.meal_id = existing->id;
                } else {
                    Meal meal;
                    meal.id = impl_->new_id("meal-");
                    meal.user_id = user_id;
                    meal.logged_at = parsed.instant_utc;
                    meal.meal_type = in.meal_type;
                    meal.description = in.description;
                    meal.nutrients = in.nutrients;
                    meal.sources = sources_for(meal.nutrients, std::nullopt, {}, impl_->catalog, user_id);
                    meal.idempotency_key = key;
                    impl_->meals[user_id].push_back(meal);
                    row.status = "inserted";
                    row.meal_id = meal.id;
                }
            } catch (const Error& e) {
                row.status = "failed";
                row.error = e.message();
                result.status = "failed";
            }
            result.rows.push_back(row);
        }
        return Result<ImportResult>::success(result);
    });
}

Result<ExportBundle> Engine::export_all_data(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id, false);
        auto profile = get_profile(user_id);
        if (!profile.ok()) return Result<ExportBundle>::failure(profile.error());
        ExportBundle out;
        out.profile = profile.value();
        out.meals = impl_->meals[user_id];
        out.saved_meals = impl_->saved[user_id];
        out.planned_meals = impl_->planned[user_id];
        out.water = impl_->water[user_id];
        out.weight = impl_->weight[user_id];
        out.body = impl_->body[user_id];
        out.sleep = impl_->sleep[user_id];
        out.activity = impl_->activity[user_id];
        auto g = impl_->goals.find(user_id);
        if (g != impl_->goals.end()) out.goals = g->second;
        return Result<ExportBundle>::success(std::move(out));
    });
}

Result<void> Engine::delete_account(const UserId& user_id) {
    return guarded([&] {
        PersistScope sync(*impl_, user_id);
        if (impl_->profiles.find(user_id) == impl_->profiles.end()) {
            fail(ErrorCode::not_found, "profile not found");
        }
        impl_->profiles.erase(user_id);
        impl_->meals.erase(user_id);
        impl_->saved.erase(user_id);
        impl_->planned.erase(user_id);
        impl_->water.erase(user_id);
        impl_->weight.erase(user_id);
        impl_->body.erase(user_id);
        impl_->sleep.erase(user_id);
        impl_->activity.erase(user_id);
        impl_->goals.erase(user_id);
        impl_->goal_history.erase(user_id);
        impl_->catalog.erase(std::remove_if(impl_->catalog.begin(), impl_->catalog.end(),
                                            [&](const CatalogFood& f) {
                                                return f.owner_id && *f.owner_id == user_id;
                                            }),
                             impl_->catalog.end());
        if (impl_->pg) {
            impl_->pg->delete_user(user_id);
            impl_->sync_user.clear();
            impl_->user_dirty = false;
            impl_->catalog_dirty = false;
        }
        return Result<void>::success();
    });
}

}  // namespace swasthyam
