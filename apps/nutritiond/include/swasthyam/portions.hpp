#pragma once

#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace swasthyam {

struct FoodPortion {
    std::string unit;
    double grams = 0;
    std::string label;
};

// Household defaults used when a food has no portion for that unit.
inline constexpr double kDefaultRotiGrams = 40;
inline constexpr double kDefaultKatoriGrams = 150;
inline constexpr double kDefaultIdliGrams = 40;
inline constexpr double kDefaultCupGrams = 240;
inline constexpr double kDefaultTbspGrams = 15;
inline constexpr double kDefaultTspGrams = 5;

// Convert amount+unit to grams. Food portions win over defaults.
// Accepted units: g, kg, roti, chapati, phulka, katori, idli, cup, tbsp, tsp.
double grams_for_amount(double amount, std::string_view unit,
                        const std::vector<FoodPortion>& portions = {});

bool is_known_unit(std::string_view unit);

}  // namespace swasthyam
