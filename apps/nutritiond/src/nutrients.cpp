#include "swasthyam/nutrients.hpp"

#include "internal.hpp"

#include <cmath>

namespace swasthyam {

double round2(double value) { return std::round(value * 100.0) / 100.0; }

Nutrients scale_nutrients(const Nutrients& values, double factor) {
    Nutrients out;
    if (factor == 1.0) return values;
    for (NutrientKey key : kNutrientKeys) {
        const Nutrient& v = nutrient_field(values, key);
        if (v.has_value()) nutrient_field(out, key) = round2(*v * factor);
    }
    return out;
}

Nutrients scale_per_100g(const Nutrients& per_100g, double amount_g) {
    return scale_nutrients(per_100g, amount_g / 100.0);
}

Nutrients sum_nutrients(const std::vector<Nutrients>& items) {
    Nutrients out;
    if (items.empty()) return out;
    for (NutrientKey key : kNutrientKeys) {
        int present = 0;
        double sum = 0;
        for (const auto& item : items) {
            const Nutrient& v = nutrient_field(item, key);
            if (v.has_value()) {
                ++present;
                sum += *v;
            }
        }
        if (present == 0) continue;
        if (is_all_or_none(key) && present != static_cast<int>(items.size())) continue;
        nutrient_field(out, key) = round2(sum);
    }
    return out;
}

bool added_sugar_within_total(Nutrient added, Nutrient total) {
    if (!added.has_value() || !total.has_value()) return true;
    return *added <= *total;
}

void assert_meal_totals(const Nutrients& totals) {
    for (NutrientKey key : kNutrientKeys) {
        const Nutrient& v = nutrient_field(totals, key);
        if (!v.has_value()) continue;
        if (!finite_number(*v) || *v < 0 || *v > nutrient_max(key)) {
            invalid("meal totals exceed the allowed range");
        }
    }
}

}  // namespace swasthyam
