#pragma once

#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <vector>

namespace swasthyam {

inline constexpr double kTrendAlpha = 0.15;
inline constexpr int kRateLookbackDays = 14;
inline constexpr int kRateMinWeighIns = 4;
inline constexpr int kRateDensityDays = 21;
inline constexpr int kRateMinSpanDays = 10;

struct WeightEntry {
    Id id;
    UserId user_id;
    std::string logged_at;
    int weight_g = 0;
    double value_entered = 0;
    WeightUnit entered_unit = WeightUnit::kg;
    std::string idempotency_key;
};

struct DailyWeight {
    std::string date;
    double weight_g = 0;
};

struct TrendPointWeight {
    std::string date;
    double weight_g = 0;
    double trend_g = 0;
};

std::vector<DailyWeight> daily_weight_averages(const std::vector<WeightEntry>& entries,
                                               std::string_view tz);

std::vector<TrendPointWeight> trend_series(const std::vector<DailyWeight>& days,
                                           double alpha = kTrendAlpha);

// Grams per week. Empty when the series is too thin to trust.
std::optional<double> weekly_rate(const std::vector<TrendPointWeight>& series,
                                  std::string_view end_date);

}  // namespace swasthyam
