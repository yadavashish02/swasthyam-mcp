#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace swasthyam {

using UserId = std::string;
using Id = std::string;
using InstantMs = std::int64_t;

// Missing stays empty. A stored 0 is a measured zero.
using Nutrient = std::optional<double>;

enum class MealType {
    breakfast,
    second_breakfast,
    lunch,
    afternoon_snack,
    dinner,
    supper,
    pre_workout,
    post_workout,
    snack,
};

enum class FoodSource { ifct, indb, usda, off, user };

enum class NutrientSource { ifct, indb, usda, off, user, estimate };

enum class WeightUnit { kg, lb };

enum class LengthUnit { cm, in };

enum class BodyKind {
    waist,
    hips,
    neck,
    chest,
    shoulders,
    upper_arm,
    forearm,
    thigh,
    calf,
};

struct Nutrients {
    Nutrient calories;
    Nutrient protein_g;
    Nutrient carbs_g;
    Nutrient fat_g;
    Nutrient saturated_fat_g;
    Nutrient trans_fat_g;
    Nutrient fiber_g;
    Nutrient sugar_g;
    Nutrient added_sugar_g;
    Nutrient alcohol_g;
    Nutrient caffeine_mg;
    Nutrient sodium_mg;
};

struct NutrientTag {
    NutrientSource source = NutrientSource::estimate;
    std::optional<std::string> ref;
};

struct NutrientSources {
    std::optional<NutrientTag> calories;
    std::optional<NutrientTag> protein_g;
    std::optional<NutrientTag> carbs_g;
    std::optional<NutrientTag> fat_g;
    std::optional<NutrientTag> saturated_fat_g;
    std::optional<NutrientTag> trans_fat_g;
    std::optional<NutrientTag> fiber_g;
    std::optional<NutrientTag> sugar_g;
    std::optional<NutrientTag> added_sugar_g;
    std::optional<NutrientTag> alcohol_g;
    std::optional<NutrientTag> caffeine_mg;
    std::optional<NutrientTag> sodium_mg;
};

struct FoodRef {
    FoodSource source = FoodSource::usda;
    std::string id;
    std::optional<double> amount_g;
    std::optional<double> servings;
};

struct MealItemInput {
    std::string name;
    std::optional<double> amount;
    std::optional<std::string> unit;
    Nutrients nutrients;
    std::optional<FoodRef> food_ref;
    std::vector<std::string> user_stated;
};

struct MealItem {
    int position = 0;
    std::string name;
    std::optional<double> amount;
    std::optional<std::string> unit;
    Nutrients nutrients;
    NutrientSources sources;
};

struct Meal {
    Id id;
    UserId user_id;
    std::string logged_at;  // UTC ISO-8601
    std::optional<MealType> meal_type;
    std::string description;
    std::optional<std::string> notes;
    Nutrients nutrients;
    NutrientSources sources;
    std::vector<MealItem> items;
    std::optional<Id> saved_meal_id;
    std::string idempotency_key;
};

struct Profile {
    UserId user_id;
    std::string timezone = "Asia/Kolkata";
    bool timezone_saved = false;
    std::optional<WeightUnit> weight_unit;
    std::optional<LengthUnit> length_unit;
    bool alcohol_tracking = false;
    std::optional<int> activity_credit_pct;
    std::optional<std::string> language;
};

inline constexpr const char* kDefaultTimezone = "Asia/Kolkata";

inline constexpr int kMaxCalories = 20000;
inline constexpr int kMaxMacroG = 5000;
inline constexpr int kMaxAlcoholG = 500;
inline constexpr int kMaxCaffeineMg = 5000;
inline constexpr int kMaxSodiumMg = 20000;
inline constexpr int kMaxWaterMl = 100000;
inline constexpr int kMaxItemsPerMeal = 30;
inline constexpr int kMaxItemNameChars = 200;
inline constexpr int kMaxItemAmount = 100000;
inline constexpr int kMaxSavedMeals = 200;
inline constexpr int kMaxSavedMealNameChars = 100;
inline constexpr int kMaxServings = 20;
inline constexpr int kMaxPlannedMeals = 200;
inline constexpr int kPlanAheadMaxDays = 92;
inline constexpr int kMealsRangeMaxDays = 31;
inline constexpr int kSummaryRangeMaxDays = 92;
inline constexpr int kWeightRangeMaxDays = 366;
inline constexpr int kBodyRangeMaxDays = 366;
inline constexpr int kSleepRangeMaxDays = 92;
inline constexpr int kMaxImportRows = 50;
inline constexpr int kMinWeightG = 20000;
inline constexpr int kMaxWeightG = 500000;
inline constexpr int kActiveKcalMin = 1;
inline constexpr int kActiveKcalMax = 10000;
inline constexpr int kAsleepMinutesMin = 1;
inline constexpr int kAsleepMinutesMax = 1440;
inline constexpr int kWriteFutureToleranceMs = 5 * 60 * 1000;
inline constexpr int kImportFutureHours = 48;
inline constexpr int kImportPastYears = 20;

}  // namespace swasthyam
