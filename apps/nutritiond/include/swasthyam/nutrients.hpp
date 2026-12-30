#pragma once

#include "swasthyam/types.hpp"

namespace swasthyam {

// Scale per-100 g values to amount_g. Missing stays missing, never 0.
Nutrients scale_per_100g(const Nutrients& per_100g, double amount_g);

// Scale a set of values by factor. Missing stays missing. Rounds to 2 decimals.
Nutrients scale_nutrients(const Nutrients& values, double factor);

// Sum item nutrients. All-or-none keys stay missing unless every item has them.
// Optional keys (trans fat, alcohol, caffeine) sum over items that carry them.
Nutrients sum_nutrients(const std::vector<Nutrients>& items);

double round2(double value);

// True when added sugar is absent, total sugar is absent, or added <= total.
bool added_sugar_within_total(Nutrient added, Nutrient total);

void assert_meal_totals(const Nutrients& totals);

}  // namespace swasthyam
