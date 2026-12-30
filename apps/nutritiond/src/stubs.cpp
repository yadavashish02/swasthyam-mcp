// Temporary stubs so the test harness links. Replace each function with the
// real implementation; tests already describe the required behavior.

#include "swasthyam/swasthyam.hpp"

#include <utility>

namespace swasthyam {
namespace {

[[noreturn]] void ni(const char* name) {
    throw Error(ErrorCode::not_implemented, name);
}

template <typename T>
Result<T> ni_result(const char* name) {
    return Result<T>::failure(ErrorCode::not_implemented, name);
}

}  // namespace

bool validate_tz(std::string_view) { ni("validate_tz"); }
std::string date_in_tz(std::string_view, std::string_view) { ni("date_in_tz"); }
std::string format_local_datetime(std::string_view, std::string_view) {
    ni("format_local_datetime");
}
std::string weekday_in_tz(std::string_view, std::string_view) { ni("weekday_in_tz"); }
int hour_in_tz(std::string_view, std::string_view) { ni("hour_in_tz"); }
int dow_in_tz(std::string_view, std::string_view) { ni("dow_in_tz"); }
std::string zoned_day_start_utc(std::string_view, std::string_view) { ni("zoned_day_start_utc"); }
std::string zoned_next_day_start_utc(std::string_view, std::string_view) {
    ni("zoned_next_day_start_utc");
}
std::string zoned_hour_utc(std::string_view, std::string_view, int) { ni("zoned_hour_utc"); }
WallClock zoned_wall_clock_to_utc(int, int, int, int, int, int, std::string_view) {
    ni("zoned_wall_clock_to_utc");
}
std::string shift_local_date(std::string_view, int) { ni("shift_local_date"); }
ParseLoggedAtResult parse_logged_at(std::optional<std::string_view>, std::string_view) {
    ni("parse_logged_at");
}
ParsedLoggedAt resolve_write_logged_at(std::string_view, std::string_view, InstantMs, WriteTimeField) {
    ni("resolve_write_logged_at");
}
ParsedLoggedAt resolve_import_logged_at(std::string_view, std::string_view, InstantMs) {
    ni("resolve_import_logged_at");
}

int to_grams(double, WeightUnit) { ni("to_grams"); }
double from_grams(int, WeightUnit) { ni("from_grams"); }
std::string format_weight(int, WeightUnit) { ni("format_weight"); }
bool is_plausible_weight_grams(int) { ni("is_plausible_weight_grams"); }
WeightUnit pick_write_unit(std::optional<WeightUnit>, std::optional<WeightUnit>) {
    ni("pick_write_unit");
}
int to_millimetres(double, LengthUnit) { ni("to_millimetres"); }
double from_millimetres(int, LengthUnit) { ni("from_millimetres"); }
std::string format_length(int, LengthUnit) { ni("format_length"); }
bool is_plausible_length_mm(BodyKind, int) { ni("is_plausible_length_mm"); }
int assert_plausible_length(BodyKind, double, LengthUnit) { ni("assert_plausible_length"); }
LengthUnit pick_length_write_unit(std::optional<LengthUnit>, std::optional<LengthUnit>) {
    ni("pick_length_write_unit");
}
bool is_body_kind(std::string_view) { ni("is_body_kind"); }
std::optional<BodyKind> parse_body_kind(std::string_view) { ni("parse_body_kind"); }
int to_stored_integer(double) { ni("to_stored_integer"); }

Nutrients scale_per_100g(const Nutrients&, double) { ni("scale_per_100g"); }
Nutrients scale_nutrients(const Nutrients&, double) { ni("scale_nutrients"); }
Nutrients sum_nutrients(const std::vector<Nutrients>&) { ni("sum_nutrients"); }
double round2(double) { ni("round2"); }
bool added_sugar_within_total(Nutrient, Nutrient) { ni("added_sugar_within_total"); }
void assert_meal_totals(const Nutrients&) { ni("assert_meal_totals"); }

double grams_for_amount(double, std::string_view, const std::vector<FoodPortion>&) {
    ni("grams_for_amount");
}
bool is_known_unit(std::string_view) { ni("is_known_unit"); }

ValidatedItems validate_items(const std::vector<MealItemInput>&, const ValidateItemsOptions&) {
    ni("validate_items");
}
ValidatedItems scale_saved_meal(const std::vector<MealItem>&, const Nutrients&, const SavedMealScale&) {
    ni("scale_saved_meal");
}
std::string normalize_name(std::string_view) { ni("normalize_name"); }

double tolerance_for(std::string_view, double) { ni("tolerance_for"); }
FoodRef parse_food_ref(const FoodRef&) { ni("parse_food_ref"); }
void assert_food_ref_placement(bool, bool) { ni("assert_food_ref_placement"); }
ProvenanceResult resolve_nutrient_sources(const ProvenanceInput&) { ni("resolve_nutrient_sources"); }

std::string normalize_barcode(std::string_view) { ni("normalize_barcode"); }
std::vector<FoodSearchHit> rank_foods(const std::vector<CatalogFood>&, std::string_view, const UserId&,
                                      std::string_view) {
    ni("rank_foods");
}

int activity_credit_pct(std::optional<int>) { ni("activity_credit_pct"); }
int credited_kcal(int, int) { ni("credited_kcal"); }
ActivityTotals sum_activity(const std::vector<ActivityEntry>&) { ni("sum_activity"); }
int net_intake_kcal(int, int) { ni("net_intake_kcal"); }
int deficit_vs_goal(int, int) { ni("deficit_vs_goal"); }

std::string resolve_sleep_date(std::optional<std::string_view>, std::optional<std::string_view>,
                               std::string_view, std::string_view) {
    ni("resolve_sleep_date");
}
std::optional<std::string> sleep_entry_error(const SleepInput&, std::string_view, std::string_view,
                                             InstantMs) {
    ni("sleep_entry_error");
}

std::vector<DailyBucket> build_daily_buckets(const std::vector<Meal>&, const std::vector<WaterEntry>&,
                                             std::string_view, std::string_view, std::string_view) {
    ni("build_daily_buckets");
}
bool day_carries(const std::vector<Meal>&, std::string_view) { ni("day_carries"); }
NutritionSummary summarize(const std::vector<DailyBucket>&) { ni("summarize"); }
Trends compute_trends(const std::vector<DailyBucket>&) { ni("compute_trends"); }
std::vector<MealPattern> compute_meal_patterns(const std::vector<DailyBucket>&) {
    ni("compute_meal_patterns");
}

std::vector<DailyWeight> daily_weight_averages(const std::vector<WeightEntry>&, std::string_view) {
    ni("daily_weight_averages");
}
std::vector<TrendPointWeight> trend_series(const std::vector<DailyWeight>&, double) {
    ni("trend_series");
}
std::optional<double> weekly_rate(const std::vector<TrendPointWeight>&, std::string_view) {
    ni("weekly_rate");
}

bool authorize_internal(std::string_view, std::string_view, std::string_view) {
    ni("authorize_internal");
}

struct Engine::Impl {};

Engine Engine::in_memory(Clock&) { ni("Engine::in_memory"); }
Engine::Engine(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;
Engine::~Engine() = default;

Result<Profile> Engine::ensure_profile(const UserId&) { return ni_result<Profile>("ensure_profile"); }
Result<Profile> Engine::get_profile(const UserId&) { return ni_result<Profile>("get_profile"); }
Result<Profile> Engine::set_timezone(const UserId&, std::string_view) {
    return ni_result<Profile>("set_timezone");
}
Result<Profile> Engine::set_weight_unit(const UserId&, WeightUnit) {
    return ni_result<Profile>("set_weight_unit");
}
Result<Profile> Engine::set_length_unit(const UserId&, LengthUnit) {
    return ni_result<Profile>("set_length_unit");
}
Result<Profile> Engine::set_alcohol_tracking(const UserId&, bool) {
    return ni_result<Profile>("set_alcohol_tracking");
}
Result<Profile> Engine::set_language(const UserId&, std::string_view) {
    return ni_result<Profile>("set_language");
}
Result<Profile> Engine::set_activity_credit(const UserId&, std::optional<int>) {
    return ni_result<Profile>("set_activity_credit");
}
Result<CurrentTime> Engine::current_time(const UserId&) {
    return ni_result<CurrentTime>("current_time");
}

Result<Meal> Engine::log_meal(const UserId&, const LogMealRequest&) {
    return ni_result<Meal>("log_meal");
}
Result<Meal> Engine::update_meal(const UserId&, const UpdateMealRequest&) {
    return ni_result<Meal>("update_meal");
}
Result<void> Engine::delete_meal(const UserId&, const Id&) { return ni_result<void>("delete_meal"); }
Result<Meal> Engine::get_meal(const UserId&, const Id&) { return ni_result<Meal>("get_meal"); }
Result<std::vector<Meal>> Engine::get_meals_today(const UserId&) {
    return ni_result<std::vector<Meal>>("get_meals_today");
}
Result<std::vector<Meal>> Engine::get_meals_by_date(const UserId&, std::string_view) {
    return ni_result<std::vector<Meal>>("get_meals_by_date");
}
Result<std::vector<Meal>> Engine::get_meals_by_date_range(const UserId&, std::string_view,
                                                          std::string_view) {
    return ni_result<std::vector<Meal>>("get_meals_by_date_range");
}
Result<std::vector<Meal>> Engine::search_meals(const UserId&, std::string_view) {
    return ni_result<std::vector<Meal>>("search_meals");
}

Result<SavedMeal> Engine::save_meal(const UserId&, std::string_view, const LogMealRequest&) {
    return ni_result<SavedMeal>("save_meal");
}
Result<std::vector<SavedMeal>> Engine::get_saved_meals(const UserId&) {
    return ni_result<std::vector<SavedMeal>>("get_saved_meals");
}
Result<Meal> Engine::log_saved_meal(const UserId&, std::string_view, double,
                                    const std::vector<std::pair<std::string, double>>&,
                                    const std::vector<std::string>&, std::optional<std::string>) {
    return ni_result<Meal>("log_saved_meal");
}
Result<SavedMeal> Engine::update_saved_meal(const UserId&, const Id&, std::string_view,
                                            const LogMealRequest&) {
    return ni_result<SavedMeal>("update_saved_meal");
}
Result<void> Engine::delete_saved_meal(const UserId&, const Id&) {
    return ni_result<void>("delete_saved_meal");
}

Result<PlannedMeal> Engine::plan_meal(const UserId&, std::string_view, const LogMealRequest&) {
    return ni_result<PlannedMeal>("plan_meal");
}
Result<std::vector<PlannedMeal>> Engine::get_meal_plan(const UserId&, std::string_view,
                                                       std::string_view) {
    return ni_result<std::vector<PlannedMeal>>("get_meal_plan");
}
Result<Meal> Engine::confirm_planned_meal(const UserId&, const Id&, std::optional<std::string>) {
    return ni_result<Meal>("confirm_planned_meal");
}
Result<PlannedMeal> Engine::update_planned_meal(const UserId&, const Id&, std::optional<std::string>,
                                                std::optional<MealType>, std::optional<std::string>,
                                                std::optional<std::string>) {
    return ni_result<PlannedMeal>("update_planned_meal");
}
Result<void> Engine::delete_planned_meal(const UserId&, const Id&) {
    return ni_result<void>("delete_planned_meal");
}

Result<void> Engine::seed_catalog(const std::vector<CatalogFood>&) {
    return ni_result<void>("seed_catalog");
}
Result<std::vector<FoodSearchHit>> Engine::search_foods(const UserId&, std::string_view,
                                                        std::optional<std::string>) {
    return ni_result<std::vector<FoodSearchHit>>("search_foods");
}
Result<FoodMacros> Engine::get_food_macros(const UserId&, std::string_view, std::optional<double>) {
    return ni_result<FoodMacros>("get_food_macros");
}
Result<FoodMacros> Engine::get_food_macros_by_fdc_id(const UserId&, std::string_view,
                                                    std::optional<double>) {
    return ni_result<FoodMacros>("get_food_macros_by_fdc_id");
}
Result<CatalogFood> Engine::lookup_barcode(const UserId&, std::string_view) {
    return ni_result<CatalogFood>("lookup_barcode");
}

Result<WaterEntry> Engine::log_water(const UserId&, int, std::optional<std::string>) {
    return ni_result<WaterEntry>("log_water");
}
Result<std::vector<WaterEntry>> Engine::get_water_today(const UserId&) {
    return ni_result<std::vector<WaterEntry>>("get_water_today");
}
Result<std::vector<WaterEntry>> Engine::get_water_by_date(const UserId&, std::string_view) {
    return ni_result<std::vector<WaterEntry>>("get_water_by_date");
}
Result<void> Engine::delete_water(const UserId&, const Id&) { return ni_result<void>("delete_water"); }

Result<WeightEntry> Engine::log_weight(const UserId&, double, std::optional<WeightUnit>,
                                       std::optional<std::string>) {
    return ni_result<WeightEntry>("log_weight");
}
Result<std::vector<WeightEntry>> Engine::get_weight_today(const UserId&) {
    return ni_result<std::vector<WeightEntry>>("get_weight_today");
}
Result<std::vector<WeightEntry>> Engine::get_weight_by_date(const UserId&, std::string_view) {
    return ni_result<std::vector<WeightEntry>>("get_weight_by_date");
}
Result<std::vector<WeightEntry>> Engine::get_weight_by_date_range(const UserId&, std::string_view,
                                                                  std::string_view) {
    return ni_result<std::vector<WeightEntry>>("get_weight_by_date_range");
}
Result<std::vector<TrendPointWeight>> Engine::get_weight_trends(const UserId&) {
    return ni_result<std::vector<TrendPointWeight>>("get_weight_trends");
}
Result<WeightEntry> Engine::update_weight(const UserId&, const Id&, double, std::optional<WeightUnit>) {
    return ni_result<WeightEntry>("update_weight");
}
Result<void> Engine::delete_weight(const UserId&, const Id&) {
    return ni_result<void>("delete_weight");
}

Result<BodyEntry> Engine::log_body_measurement(const UserId&, BodyKind, double,
                                               std::optional<LengthUnit>,
                                               std::optional<std::string>) {
    return ni_result<BodyEntry>("log_body_measurement");
}
Result<std::vector<BodyEntry>> Engine::get_body_measurements(const UserId&, std::optional<BodyKind>) {
    return ni_result<std::vector<BodyEntry>>("get_body_measurements");
}
Result<BodyEntry> Engine::update_body_measurement(const UserId&, const Id&, double,
                                                  std::optional<LengthUnit>) {
    return ni_result<BodyEntry>("update_body_measurement");
}
Result<void> Engine::delete_body_measurement(const UserId&, const Id&) {
    return ni_result<void>("delete_body_measurement");
}

Result<ActivityEntry> Engine::log_active_calories(const UserId&, int, std::optional<std::string>,
                                                  std::optional<std::string>) {
    return ni_result<ActivityEntry>("log_active_calories");
}
Result<std::vector<ActivityEntry>> Engine::get_active_calories(const UserId&, std::string_view) {
    return ni_result<std::vector<ActivityEntry>>("get_active_calories");
}
Result<void> Engine::delete_active_calories(const UserId&, const Id&) {
    return ni_result<void>("delete_active_calories");
}

Result<SleepEntry> Engine::log_sleep(const UserId&, const SleepInput&) {
    return ni_result<SleepEntry>("log_sleep");
}
Result<std::vector<SleepEntry>> Engine::get_sleep(const UserId&, std::string_view, std::string_view) {
    return ni_result<std::vector<SleepEntry>>("get_sleep");
}
Result<void> Engine::delete_sleep(const UserId&, const Id&) { return ni_result<void>("delete_sleep"); }

Result<Goals> Engine::set_nutrition_goals(const UserId&, const Goals&) {
    return ni_result<Goals>("set_nutrition_goals");
}
Result<Goals> Engine::get_nutrition_goals(const UserId&) { return ni_result<Goals>("get_nutrition_goals"); }
Result<GoalProgress> Engine::get_goal_progress(const UserId&, std::optional<std::string>) {
    return ni_result<GoalProgress>("get_goal_progress");
}

Result<NutritionSummary> Engine::get_nutrition_summary(const UserId&, std::string_view,
                                                       std::string_view) {
    return ni_result<NutritionSummary>("get_nutrition_summary");
}
Result<Digest> Engine::get_digest(const UserId&, std::string_view) {
    return ni_result<Digest>("get_digest");
}
Result<Trends> Engine::get_trends(const UserId&, int) { return ni_result<Trends>("get_trends"); }
Result<std::vector<MealPattern>> Engine::get_meal_patterns(const UserId&, int) {
    return ni_result<std::vector<MealPattern>>("get_meal_patterns");
}

Result<ImportResult> Engine::bulk_import_meals(const UserId&, const std::vector<ImportRow>&) {
    return ni_result<ImportResult>("bulk_import_meals");
}
Result<ExportBundle> Engine::export_all_data(const UserId&) {
    return ni_result<ExportBundle>("export_all_data");
}
Result<void> Engine::delete_account(const UserId&) { return ni_result<void>("delete_account"); }

}  // namespace swasthyam
