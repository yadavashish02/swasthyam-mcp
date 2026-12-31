#include "swasthyam/insights.hpp"

#include "internal.hpp"
#include "swasthyam/nutrients.hpp"
#include "swasthyam/tz.hpp"

#include <map>

namespace swasthyam {
namespace {

int date_diff_days(std::string_view start, std::string_view end) {
    InstantMs a = 0, b = 0;
    if (!try_parse_utc_iso(std::string(start) + "T00:00:00Z", a) ||
        !try_parse_utc_iso(std::string(end) + "T00:00:00Z", b)) {
        invalid("invalid date");
    }
    return static_cast<int>(std::llround((b - a) / 86400000.0));
}

NutrientKey key_from_name(std::string_view name) {
    for (NutrientKey key : kNutrientKeys) {
        if (name == nutrient_key_name(key)) return key;
    }
    invalid("unknown nutrient");
}

bool carries_key(const std::vector<Meal>& meals, NutrientKey key) {
    for (const auto& m : meals) {
        if (nutrient_field(m.nutrients, key).has_value()) return true;
    }
    return false;
}

void add_missing_as_zero(Nutrient& dest, const Nutrient& src, bool missing_as_zero) {
    if (src.has_value()) {
        dest = dest.value_or(0) + *src;
    } else if (missing_as_zero) {
        dest = dest.value_or(0);
    }
}

void fill_bucket_totals(DailyBucket& b) {
    b.totals = Nutrients{};
    b.carries_fiber = carries_key(b.meals, NutrientKey::fiber_g);
    b.carries_sugar = carries_key(b.meals, NutrientKey::sugar_g);
    b.carries_added_sugar = carries_key(b.meals, NutrientKey::added_sugar_g);
    b.carries_saturated_fat = carries_key(b.meals, NutrientKey::saturated_fat_g);
    b.carries_trans_fat = carries_key(b.meals, NutrientKey::trans_fat_g);
    b.carries_alcohol = carries_key(b.meals, NutrientKey::alcohol_g);
    b.carries_caffeine = carries_key(b.meals, NutrientKey::caffeine_mg);
    b.carries_sodium = carries_key(b.meals, NutrientKey::sodium_mg);

    for (const auto& m : b.meals) {
        add_missing_as_zero(b.totals.calories, m.nutrients.calories, true);
        add_missing_as_zero(b.totals.protein_g, m.nutrients.protein_g, true);
        add_missing_as_zero(b.totals.carbs_g, m.nutrients.carbs_g, true);
        add_missing_as_zero(b.totals.fat_g, m.nutrients.fat_g, true);
        if (b.carries_saturated_fat) add_missing_as_zero(b.totals.saturated_fat_g, m.nutrients.saturated_fat_g, true);
        if (b.carries_trans_fat) add_missing_as_zero(b.totals.trans_fat_g, m.nutrients.trans_fat_g, true);
        if (b.carries_fiber) add_missing_as_zero(b.totals.fiber_g, m.nutrients.fiber_g, true);
        if (b.carries_sugar) add_missing_as_zero(b.totals.sugar_g, m.nutrients.sugar_g, true);
        if (b.carries_added_sugar) add_missing_as_zero(b.totals.added_sugar_g, m.nutrients.added_sugar_g, true);
        if (b.carries_alcohol) add_missing_as_zero(b.totals.alcohol_g, m.nutrients.alcohol_g, true);
        if (b.carries_caffeine) add_missing_as_zero(b.totals.caffeine_mg, m.nutrients.caffeine_mg, true);
        if (b.carries_sodium) add_missing_as_zero(b.totals.sodium_mg, m.nutrients.sodium_mg, true);
    }
    for (NutrientKey key : kNutrientKeys) {
        Nutrient& v = nutrient_field(b.totals, key);
        if (v.has_value()) v = round2(*v);
    }
}

bool logged_day(const DailyBucket& b) { return !b.meals.empty() || b.water_ml > 0; }

}  // namespace

std::vector<DailyBucket> build_daily_buckets(const std::vector<Meal>& meals, const std::vector<WaterEntry>& water,
                                             std::string_view start_date, std::string_view end_date,
                                             std::string_view tz) {
    int span = date_diff_days(start_date, end_date);
    if (span < 0) invalid("end date is before start date");
    std::vector<DailyBucket> buckets;
    buckets.reserve(static_cast<std::size_t>(span + 1));
    std::map<std::string, std::size_t> index;
    for (int i = 0; i <= span; ++i) {
        DailyBucket b;
        b.date = shift_local_date(start_date, i);
        index[b.date] = buckets.size();
        buckets.push_back(std::move(b));
    }
    for (const auto& m : meals) {
        std::string date = date_in_tz(m.logged_at, tz);
        auto it = index.find(date);
        if (it == index.end()) continue;
        buckets[it->second].meals.push_back(m);
    }
    for (const auto& w : water) {
        std::string date = date_in_tz(w.logged_at, tz);
        auto it = index.find(date);
        if (it == index.end()) continue;
        buckets[it->second].water_ml += w.amount_ml;
    }
    for (auto& b : buckets) fill_bucket_totals(b);
    return buckets;
}

bool day_carries(const std::vector<Meal>& meals, std::string_view nutrient_key) {
    return carries_key(meals, key_from_name(nutrient_key));
}

NutritionSummary summarize(const std::vector<DailyBucket>& buckets) {
    NutritionSummary s;
    if (buckets.empty()) return s;
    s.start_date = buckets.front().date;
    s.end_date = buckets.back().date;
    int fiber_days = 0, sugar_days = 0, added_days = 0, sat_days = 0, trans_days = 0, alc_days = 0,
        caf_days = 0, sod_days = 0;
    double fiber = 0, sugar = 0, added = 0, sat = 0, trans = 0, alc = 0, caf = 0, sod = 0;
    double cal = 0, pro = 0, carb = 0, fat = 0;
    for (const auto& b : buckets) {
        if (logged_day(b)) ++s.logged_days;
        s.meal_count += static_cast<int>(b.meals.size());
        s.water_ml += b.water_ml;
        cal += b.totals.calories.value_or(0);
        pro += b.totals.protein_g.value_or(0);
        carb += b.totals.carbs_g.value_or(0);
        fat += b.totals.fat_g.value_or(0);
        if (b.carries_fiber) {
            ++fiber_days;
            fiber += b.totals.fiber_g.value_or(0);
        }
        if (b.carries_sugar) {
            ++sugar_days;
            sugar += b.totals.sugar_g.value_or(0);
        }
        if (b.carries_added_sugar) {
            ++added_days;
            added += b.totals.added_sugar_g.value_or(0);
        }
        if (b.carries_saturated_fat) {
            ++sat_days;
            sat += b.totals.saturated_fat_g.value_or(0);
        }
        if (b.carries_trans_fat) {
            ++trans_days;
            trans += b.totals.trans_fat_g.value_or(0);
        }
        if (b.carries_alcohol) {
            ++alc_days;
            alc += b.totals.alcohol_g.value_or(0);
        }
        if (b.carries_caffeine) {
            ++caf_days;
            caf += b.totals.caffeine_mg.value_or(0);
        }
        if (b.carries_sodium) {
            ++sod_days;
            sod += b.totals.sodium_mg.value_or(0);
        }
    }
    s.totals.calories = round2(cal);
    s.totals.protein_g = round2(pro);
    s.totals.carbs_g = round2(carb);
    s.totals.fat_g = round2(fat);
    if (fiber_days) s.totals.fiber_g = round2(fiber);
    if (sugar_days) s.totals.sugar_g = round2(sugar);
    if (added_days) s.totals.added_sugar_g = round2(added);
    if (sat_days) s.totals.saturated_fat_g = round2(sat);
    if (trans_days) s.totals.trans_fat_g = round2(trans);
    if (alc_days) s.totals.alcohol_g = round2(alc);
    if (caf_days) s.totals.caffeine_mg = round2(caf);
    if (sod_days) s.totals.sodium_mg = round2(sod);

    if (s.logged_days > 0) {
        s.averages.calories = round2(cal / s.logged_days);
        s.averages.protein_g = round2(pro / s.logged_days);
        s.averages.carbs_g = round2(carb / s.logged_days);
        s.averages.fat_g = round2(fat / s.logged_days);
    }
    if (fiber_days) s.averages.fiber_g = round2(fiber / fiber_days);
    if (sugar_days) s.averages.sugar_g = round2(sugar / sugar_days);
    if (added_days) s.averages.added_sugar_g = round2(added / added_days);
    if (sat_days) s.averages.saturated_fat_g = round2(sat / sat_days);
    if (trans_days) s.averages.trans_fat_g = round2(trans / trans_days);
    if (alc_days) s.averages.alcohol_g = round2(alc / alc_days);
    if (caf_days) s.averages.caffeine_mg = round2(caf / caf_days);
    if (sod_days) s.averages.sodium_mg = round2(sod / sod_days);
    return s;
}

Trends compute_trends(const std::vector<DailyBucket>& buckets) {
    Trends t;
    if (buckets.empty()) return t;
    t.start_date = buckets.front().date;
    t.end_date = buckets.back().date;
    double cal_sum = 0;
    int cal_days = 0;
    double fiber_sum = 0;
    int fiber_days = 0;
    for (const auto& b : buckets) {
        TrendPoint p;
        p.date = b.date;
        if (!b.meals.empty()) {
            p.calories = b.totals.calories.value_or(0);
            cal_sum += *p.calories;
            ++cal_days;
        }
        p.protein_g = b.meals.empty() ? Nutrient{} : Nutrient{b.totals.protein_g.value_or(0)};
        if (b.carries_fiber) {
            p.fiber_g = b.totals.fiber_g.value_or(0);
            fiber_sum += *p.fiber_g;
            ++fiber_days;
        }
        t.days.push_back(p);
    }
    if (cal_days) t.avg_calories = round2(cal_sum / cal_days);
    if (fiber_days) t.avg_fiber_g = round2(fiber_sum / fiber_days);
    return t;
}

std::vector<MealPattern> compute_meal_patterns(const std::vector<DailyBucket>& buckets) {
    int logged = 0;
    for (const auto& b : buckets) {
        if (logged_day(b)) ++logged;
    }
    const MealType base[] = {MealType::breakfast, MealType::lunch, MealType::dinner, MealType::snack};
    const MealType extra[] = {MealType::second_breakfast, MealType::afternoon_snack, MealType::supper,
                              MealType::pre_workout, MealType::post_workout};

    auto present_days = [&](MealType type) {
        int n = 0;
        for (const auto& b : buckets) {
            if (!logged_day(b)) continue;
            for (const auto& m : b.meals) {
                if (m.meal_type && *m.meal_type == type) {
                    ++n;
                    break;
                }
            }
        }
        return n;
    };

    std::vector<MealPattern> out;
    for (MealType type : base) {
        MealPattern p;
        p.type = type;
        p.days_present = present_days(type);
        p.logged_days = logged;
        out.push_back(p);
    }
    for (MealType type : extra) {
        int n = present_days(type);
        if (n == 0) continue;
        MealPattern p;
        p.type = type;
        p.days_present = n;
        p.logged_days = logged;
        out.push_back(p);
    }
    return out;
}

}  // namespace swasthyam
