#include "swasthyam/provenance.hpp"

#include "internal.hpp"
#include "swasthyam/foods.hpp"

#include <cmath>

namespace swasthyam {
namespace {

bool positive_bounded(double v, double max) { return finite_number(v) && v > 0 && v <= max; }

bool digits_only(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

double basis_factor(const FoodRef& ref, const ReferenceRecord& record) {
    if (record.per_100g) {
        if (ref.servings.has_value()) {
            if (record.serving_is_100g) return *ref.servings;
            invalid("record is stored per 100 g; give amount_g");
        }
        if (!ref.amount_g.has_value()) invalid("record is stored per 100 g; give amount_g");
        return *ref.amount_g / 100.0;
    }
    if (ref.amount_g.has_value()) invalid("record is stored per serving; give servings");
    if (!ref.servings.has_value()) invalid("record is stored per serving; give servings");
    return *ref.servings;
}

bool user_stated_has(const std::vector<std::string>& stated, NutrientKey key) {
    const char* name = nutrient_key_name(key);
    for (const auto& s : stated) {
        if (s == name) return true;
    }
    return false;
}

}  // namespace

double tolerance_for(std::string_view nutrient_key, double expected) {
    double floor = kToleranceGrams;
    if (nutrient_key == "calories") floor = kToleranceKcal;
    else if (nutrient_key == "caffeine_mg" || nutrient_key == "sodium_mg") floor = kToleranceMg;
    return std::max(floor, kToleranceRelative * std::fabs(expected));
}

FoodRef parse_food_ref(const FoodRef& raw) {
    if (raw.id.empty()) invalid("food_ref needs an id");
    FoodRef out = raw;
    if (raw.amount_g && !positive_bounded(*raw.amount_g, kMaxItemAmount)) {
        invalid("food_ref amount_g is out of range");
    }
    if (raw.servings && !positive_bounded(*raw.servings, kMaxServings)) {
        invalid("food_ref servings is out of range");
    }

    if (raw.source == FoodSource::off) {
        if (!digits_only(raw.id) || raw.id.size() < 8 || raw.id.size() > 14) {
            invalid("food_ref off id is not a barcode");
        }
        if (raw.amount_g.has_value() == raw.servings.has_value()) {
            invalid("food_ref off needs exactly one of servings or amount_g");
        }
        return out;
    }

    if (raw.source == FoodSource::usda) {
        if (!raw.amount_g.has_value()) invalid("food_ref usda needs amount_g");
        if (raw.servings.has_value()) invalid("food_ref usda takes amount_g, not servings");
        return out;
    }

    // Catalog sources: IFCT, INDB, user. Amount is required so values can be checked.
    if (!raw.amount_g.has_value() && !raw.servings.has_value()) {
        invalid("food_ref needs amount_g");
    }
    return out;
}

void assert_food_ref_placement(bool has_items, bool has_meal_level_ref) {
    if (has_items && has_meal_level_ref) {
        invalid("a meal-level food_ref cannot sit beside items");
    }
}

ProvenanceResult resolve_nutrient_sources(const ProvenanceInput& input) {
    ProvenanceResult out;
    std::optional<FoodRef> parsed;
    if (input.ref) parsed = parse_food_ref(*input.ref);

    for (NutrientKey key : kNutrientKeys) {
        const Nutrient& logged = nutrient_field(input.values, key);
        if (!logged.has_value()) continue;

        NutrientTag tag;
        tag.source = NutrientSource::estimate;
        bool verified = false;
        if (parsed && input.record != nullptr) {
            const Nutrient& per = nutrient_field(input.record->values, key);
            if (per.has_value() && !(key == NutrientKey::added_sugar_g && input.record->added_sugar_estimated)) {
                double factor = basis_factor(*parsed, *input.record);
                double expected = *per * factor;
                if (std::fabs(*logged - expected) <= tolerance_for(nutrient_key_name(key), expected)) {
                    verified = true;
                    tag.source = food_source_as_nutrient(input.record->source);
                    tag.ref = parsed->id;
                }
            }
        }
        if (!verified && user_stated_has(input.user_stated, key)) {
            tag.source = NutrientSource::user;
            tag.ref.reset();
        }
        source_field(out.sources, key) = tag;
    }
    return out;
}

}  // namespace swasthyam
