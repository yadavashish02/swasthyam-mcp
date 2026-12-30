#pragma once

#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <vector>

namespace swasthyam {

inline constexpr double kToleranceGrams = 0.5;
inline constexpr double kToleranceKcal = 1.0;
inline constexpr double kToleranceMg = 1.0;
inline constexpr double kToleranceRelative = 0.01;

struct ReferenceRecord {
    FoodSource source = FoodSource::usda;
    std::string id;
    std::string name;
    std::optional<std::string> data_type;
    bool per_100g = true;
    Nutrients values;
    bool added_sugar_estimated = false;
    bool serving_is_100g = false;
};

double tolerance_for(std::string_view nutrient_key, double expected);

FoodRef parse_food_ref(const FoodRef& raw);

// Catalog ids are accepted. USDA may also be named by fdc_id.
// OFF ids are barcodes of 8 to 14 digits.
void assert_food_ref_placement(bool has_items, bool has_meal_level_ref);

struct ProvenanceInput {
    Nutrients values;
    std::optional<FoodRef> ref;
    const ReferenceRecord* record = nullptr;  // null = cache/catalog miss
    std::vector<std::string> user_stated;
};

struct ProvenanceResult {
    NutrientSources sources;
};

// Precedence: verified record, then user_stated, then estimate.
// A claimed source is kept only when the logged value matches the record
// for the declared amount, within tolerance. A miss labels estimates.
ProvenanceResult resolve_nutrient_sources(const ProvenanceInput& input);

}  // namespace swasthyam
