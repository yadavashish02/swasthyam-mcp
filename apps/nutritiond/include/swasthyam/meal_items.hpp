#pragma once

#include "swasthyam/types.hpp"

#include <string_view>
#include <utility>
#include <vector>

namespace swasthyam {

struct ValidateItemsOptions {
    bool added_sugar_required = false;
};

struct ValidatedItems {
    std::vector<MealItem> items;
    Nutrients totals;
};

// Requires calories, protein, carbs, fat on every item.
// saturated fat, sodium, fiber, sugar, added sugar: every item or none.
// Trans fat, alcohol, caffeine: summed over items that carry them.
ValidatedItems validate_items(const std::vector<MealItemInput>& items,
                              const ValidateItemsOptions& opts);

// Scale a saved meal: servings first, then per-item amounts, then leave_out.
struct SavedMealScale {
    double servings = 1;
    std::vector<std::pair<std::string, double>> item_amounts;  // name -> new amount
    std::vector<std::string> leave_out;
};

ValidatedItems scale_saved_meal(const std::vector<MealItem>& items, const Nutrients& totals,
                                const SavedMealScale& scale);

std::string normalize_name(std::string_view name);

}  // namespace swasthyam
