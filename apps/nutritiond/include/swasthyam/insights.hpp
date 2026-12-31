#pragma once

#include "swasthyam/types.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace swasthyam {

struct WaterEntry {
    Id id;
    UserId user_id;
    std::string logged_at;
    int amount_ml = 0;
    std::string idempotency_key;
};

struct DailyBucket {
    std::string date;
    std::vector<Meal> meals;
    int water_ml = 0;
    Nutrients totals;  // calories/protein/carbs/fat sum missing as 0
    // Partial nutrients: totals stay missing when no meal that day recorded them.
    bool carries_fiber = false;
    bool carries_sugar = false;
    bool carries_added_sugar = false;
    bool carries_saturated_fat = false;
    bool carries_trans_fat = false;
    bool carries_alcohol = false;
    bool carries_caffeine = false;
    bool carries_sodium = false;
};

std::vector<DailyBucket> build_daily_buckets(const std::vector<Meal>& meals,
                                             const std::vector<WaterEntry>& water,
                                             std::string_view start_date, std::string_view end_date,
                                             std::string_view tz);

bool day_carries(const std::vector<Meal>& meals, std::string_view nutrient_key);

struct NutritionSummary {
    std::string start_date;
    std::string end_date;
    int logged_days = 0;  // meal or water days; activity alone does not count
    int meal_count = 0;
    Nutrients totals;
    Nutrients averages;  // partial nutrients averaged over carrying days only
    int water_ml = 0;
};

NutritionSummary summarize(const std::vector<DailyBucket>& buckets);

struct TrendPoint {
    std::string date;
    Nutrient calories;
    Nutrient protein_g;
    Nutrient fiber_g;
};

struct Trends {
    std::string start_date;
    std::string end_date;
    std::vector<TrendPoint> days;
    Nutrient avg_calories;
    Nutrient avg_fiber_g;  // carrying days only
};

Trends compute_trends(const std::vector<DailyBucket>& buckets);

struct MealPattern {
    MealType type = MealType::breakfast;
    int days_present = 0;
    int logged_days = 0;
};

// Always includes breakfast, lunch, dinner, snack. Other types only if present.
std::vector<MealPattern> compute_meal_patterns(const std::vector<DailyBucket>& buckets);

struct Digest {
    std::string period;
    NutritionSummary current;
    NutritionSummary previous;
};

}  // namespace swasthyam
