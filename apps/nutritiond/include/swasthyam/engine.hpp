#pragma once

#include "swasthyam/activity.hpp"
#include "swasthyam/clock.hpp"
#include "swasthyam/error.hpp"
#include "swasthyam/foods.hpp"
#include "swasthyam/insights.hpp"
#include "swasthyam/sleep.hpp"
#include "swasthyam/types.hpp"
#include "swasthyam/weight_trend.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace swasthyam {

struct LogMealRequest {
    std::optional<std::string> logged_at;
    std::optional<MealType> meal_type;
    std::string description;
    std::optional<std::string> notes;
    Nutrients totals;
    std::vector<MealItemInput> items;
    std::optional<FoodRef> food_ref;
    std::vector<std::string> user_stated;
    std::optional<std::string> idempotency_key;
    bool added_sugar_required = false;
};

struct UpdateMealRequest {
    Id meal_id;
    std::optional<std::string> logged_at;
    std::optional<MealType> meal_type;
    std::optional<std::string> description;
    std::optional<std::string> notes;
    std::optional<Nutrients> totals;
    std::optional<std::vector<MealItemInput>> items;
    bool added_sugar_required = false;
};

struct SavedMeal {
    Id id;
    UserId user_id;
    std::string name;
    std::optional<MealType> meal_type;
    Nutrients nutrients;  // one serving
    std::vector<MealItem> items;
};

struct PlannedMeal {
    Id id;
    UserId user_id;
    std::string planned_for;
    std::optional<MealType> meal_type;
    std::string description;
    std::optional<std::string> notes;
    Nutrients nutrients;
    std::vector<MealItem> items;
};

struct Goals {
    Nutrient daily_calories;
    Nutrient daily_protein_g;
    Nutrient daily_carbs_g;
    Nutrient daily_fat_g;
    Nutrient daily_fiber_g;
    Nutrient daily_sugar_g;
    Nutrient daily_added_sugar_g;
    Nutrient daily_sodium_mg;
    Nutrient daily_water_ml;
    Nutrient target_weight_g;
    // ISO weekday 1=Monday .. 7=Sunday -> partial goal overrides
    std::optional<std::string> weekday_goals_json;
};

struct GoalProgress {
    std::string date;
    Nutrients intake;
    Goals goals;
    int water_ml = 0;
    std::optional<int> credited_activity_kcal;
    std::optional<int> net_intake_kcal;
};

struct BodyEntry {
    Id id;
    UserId user_id;
    std::string logged_at;
    BodyKind kind = BodyKind::waist;
    int value_mm = 0;
    double value_entered = 0;
    LengthUnit entered_unit = LengthUnit::cm;
    std::string idempotency_key;
};

struct ImportRow {
    std::optional<std::string> logged_at;
    std::optional<std::string> timezone;
    std::optional<std::string> source_id;
    std::optional<MealType> meal_type;
    std::string description;
    Nutrients nutrients;
};

struct ImportRowResult {
    int index = 0;
    std::string status;  // inserted | deduplicated | failed
    std::optional<Id> meal_id;
    std::optional<std::string> error;
};

struct ImportResult {
    std::string status;  // ok | failed
    std::vector<ImportRowResult> rows;
};

struct ExportBundle {
    std::vector<Meal> meals;
    std::vector<SavedMeal> saved_meals;
    std::vector<PlannedMeal> planned_meals;
    std::vector<WaterEntry> water;
    std::vector<WeightEntry> weight;
    std::vector<BodyEntry> body;
    std::vector<SleepEntry> sleep;
    std::vector<ActivityEntry> activity;
    std::optional<Goals> goals;
    Profile profile;
};

struct CurrentTime {
    std::string timezone;
    std::string local_datetime;
    std::string utc_instant;
    std::string local_date;
    std::string weekday;
};

class Engine {
public:
    static Engine in_memory(Clock& clock);

    // Standard Postgres. conninfo is a DATABASE_URL / postgres URI or a
    // libpq keyword string. Hosted Postgres such as Supabase uses the same
    // entry point. Applies pending files in db/migrations.
    static Engine postgres(Clock& clock, std::string_view conninfo);
    // DATABASE_URL if set, otherwise libpq PGHOST / PGDATABASE / PGUSER / ...
    static Engine postgres_from_env(Clock& clock);

    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;
    ~Engine();

    Result<Profile> ensure_profile(const UserId& user_id);
    Result<Profile> get_profile(const UserId& user_id);
    Result<Profile> set_timezone(const UserId& user_id, std::string_view tz);
    Result<Profile> set_weight_unit(const UserId& user_id, WeightUnit unit);
    Result<Profile> set_length_unit(const UserId& user_id, LengthUnit unit);
    Result<Profile> set_alcohol_tracking(const UserId& user_id, bool enabled);
    Result<Profile> set_language(const UserId& user_id, std::string_view language);
    Result<Profile> set_activity_credit(const UserId& user_id, std::optional<int> pct);
    Result<CurrentTime> current_time(const UserId& user_id);

    Result<Meal> log_meal(const UserId& user_id, const LogMealRequest& req);
    Result<Meal> update_meal(const UserId& user_id, const UpdateMealRequest& req);
    Result<void> delete_meal(const UserId& user_id, const Id& meal_id);
    Result<Meal> get_meal(const UserId& user_id, const Id& meal_id);
    Result<std::vector<Meal>> get_meals_today(const UserId& user_id);
    Result<std::vector<Meal>> get_meals_by_date(const UserId& user_id, std::string_view date);
    Result<std::vector<Meal>> get_meals_by_date_range(const UserId& user_id, std::string_view start,
                                                      std::string_view end);
    Result<std::vector<Meal>> search_meals(const UserId& user_id, std::string_view query);

    Result<SavedMeal> save_meal(const UserId& user_id, std::string_view name, const LogMealRequest& req);
    Result<std::vector<SavedMeal>> get_saved_meals(const UserId& user_id);
    Result<Meal> log_saved_meal(const UserId& user_id, std::string_view name, double servings,
                                const std::vector<std::pair<std::string, double>>& item_amounts,
                                const std::vector<std::string>& leave_out,
                                std::optional<std::string> logged_at);
    Result<SavedMeal> update_saved_meal(const UserId& user_id, const Id& id, std::string_view name,
                                        const LogMealRequest& req);
    Result<void> delete_saved_meal(const UserId& user_id, const Id& id);

    Result<PlannedMeal> plan_meal(const UserId& user_id, std::string_view planned_for,
                                  const LogMealRequest& req);
    Result<std::vector<PlannedMeal>> get_meal_plan(const UserId& user_id, std::string_view start,
                                                   std::string_view end);
    Result<Meal> confirm_planned_meal(const UserId& user_id, const Id& plan_id,
                                      std::optional<std::string> logged_at);
    Result<PlannedMeal> update_planned_meal(const UserId& user_id, const Id& plan_id,
                                            std::optional<std::string> planned_for,
                                            std::optional<MealType> meal_type,
                                            std::optional<std::string> description,
                                            std::optional<std::string> notes);
    Result<void> delete_planned_meal(const UserId& user_id, const Id& plan_id);

    Result<void> seed_catalog(const std::vector<CatalogFood>& foods);
    Result<std::vector<FoodSearchHit>> search_foods(const UserId& user_id, std::string_view query,
                                                    std::optional<std::string> locale);
    Result<FoodMacros> get_food_macros(const UserId& user_id, std::string_view food_id,
                                       std::optional<double> amount_g);
    Result<FoodMacros> get_food_macros_by_fdc_id(const UserId& user_id, std::string_view fdc_id,
                                                std::optional<double> amount_g);
    Result<CatalogFood> lookup_barcode(const UserId& user_id, std::string_view barcode);

    Result<WaterEntry> log_water(const UserId& user_id, int amount_ml,
                                 std::optional<std::string> logged_at);
    Result<std::vector<WaterEntry>> get_water_today(const UserId& user_id);
    Result<std::vector<WaterEntry>> get_water_by_date(const UserId& user_id, std::string_view date);
    Result<void> delete_water(const UserId& user_id, const Id& id);

    Result<WeightEntry> log_weight(const UserId& user_id, double value,
                                   std::optional<WeightUnit> unit,
                                   std::optional<std::string> logged_at);
    Result<std::vector<WeightEntry>> get_weight_today(const UserId& user_id);
    Result<std::vector<WeightEntry>> get_weight_by_date(const UserId& user_id, std::string_view date);
    Result<std::vector<WeightEntry>> get_weight_by_date_range(const UserId& user_id,
                                                              std::string_view start,
                                                              std::string_view end);
    Result<std::vector<TrendPointWeight>> get_weight_trends(const UserId& user_id);
    Result<WeightEntry> update_weight(const UserId& user_id, const Id& id, double value,
                                      std::optional<WeightUnit> unit);
    Result<void> delete_weight(const UserId& user_id, const Id& id);

    Result<BodyEntry> log_body_measurement(const UserId& user_id, BodyKind kind, double value,
                                           std::optional<LengthUnit> unit,
                                           std::optional<std::string> logged_at);
    Result<std::vector<BodyEntry>> get_body_measurements(const UserId& user_id,
                                                         std::optional<BodyKind> kind);
    Result<BodyEntry> update_body_measurement(const UserId& user_id, const Id& id, double value,
                                              std::optional<LengthUnit> unit);
    Result<void> delete_body_measurement(const UserId& user_id, const Id& id);

    Result<ActivityEntry> log_active_calories(const UserId& user_id, int kcal,
                                              std::optional<std::string> note,
                                              std::optional<std::string> logged_at);
    Result<std::vector<ActivityEntry>> get_active_calories(const UserId& user_id,
                                                           std::string_view date);
    Result<void> delete_active_calories(const UserId& user_id, const Id& id);

    Result<SleepEntry> log_sleep(const UserId& user_id, const SleepInput& input);
    Result<std::vector<SleepEntry>> get_sleep(const UserId& user_id, std::string_view start,
                                              std::string_view end);
    Result<void> delete_sleep(const UserId& user_id, const Id& id);

    Result<Goals> set_nutrition_goals(const UserId& user_id, const Goals& goals);
    Result<Goals> get_nutrition_goals(const UserId& user_id);
    Result<GoalProgress> get_goal_progress(const UserId& user_id, std::optional<std::string> date);

    Result<NutritionSummary> get_nutrition_summary(const UserId& user_id, std::string_view start,
                                                   std::string_view end);
    Result<Digest> get_digest(const UserId& user_id, std::string_view period);
    Result<Trends> get_trends(const UserId& user_id, int days);
    Result<std::vector<MealPattern>> get_meal_patterns(const UserId& user_id, int days);

    Result<ImportResult> bulk_import_meals(const UserId& user_id, const std::vector<ImportRow>& rows);
    Result<ExportBundle> export_all_data(const UserId& user_id);
    Result<void> delete_account(const UserId& user_id);

private:
    struct Impl;
    struct PersistScope;
    explicit Engine(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace swasthyam
