#include "swasthyam/meal_items.hpp"

#include "internal.hpp"
#include "swasthyam/nutrients.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <system_error>

namespace swasthyam {
namespace {

void check_nutrient_range(const Nutrients& n) {
    for (NutrientKey key : kNutrientKeys) {
        const Nutrient& v = nutrient_field(n, key);
        if (!v.has_value()) continue;
        if (!finite_number(*v) || *v < 0 || *v > nutrient_max(key)) {
            invalid("nutrient value is out of range");
        }
    }
}

MealItem find_item(const std::vector<MealItem>& items, std::string_view ref) {
    std::string q = normalize_name(ref);
    std::vector<const MealItem*> matches;
    bool by_pos = !q.empty();
    for (char c : q) {
        if (c < '0' || c > '9') by_pos = false;
    }
    if (by_pos) {
        int pos = 0;
        auto parsed = std::from_chars(q.data(), q.data() + q.size(), pos);
        if (parsed.ec != std::errc() || parsed.ptr != q.data() + q.size()) {
            invalid("item reference did not match exactly one item");
        }
        for (const auto& item : items) {
            if (item.position == pos) matches.push_back(&item);
        }
    } else {
        std::string ql = ascii_lower(q);
        for (const auto& item : items) {
            if (ascii_lower(item.name) == ql) matches.push_back(&item);
        }
    }
    if (matches.size() != 1) invalid("item reference did not match exactly one item");
    return *matches.front();
}

void retag_estimates(MealItem& item) {
    for (NutrientKey key : kNutrientKeys) {
        if (!nutrient_field(item.nutrients, key).has_value()) continue;
        NutrientTag tag;
        tag.source = NutrientSource::estimate;
        source_field(item.sources, key) = tag;
    }
}

double scale_amount(double amount, double factor) {
    if (factor == 1.0) return amount;
    double exact = amount * factor;
    double rounded = std::round(exact * 10000.0) / 10000.0;
    return rounded > 0 ? rounded : exact;
}

}  // namespace

std::string normalize_name(std::string_view name) { return trim_copy(name); }

ValidatedItems validate_items(const std::vector<MealItemInput>& items, const ValidateItemsOptions& opts) {
    if (items.empty() || items.size() > static_cast<std::size_t>(kMaxItemsPerMeal)) {
        invalid("items list must hold between 1 and 30 items");
    }

    std::vector<std::string> names;
    names.reserve(items.size());
    for (const auto& item : items) {
        std::string name = normalize_name(item.name);
        if (name.empty() || name.size() > static_cast<std::size_t>(kMaxItemNameChars)) {
            invalid("item name must be 1 to 200 characters");
        }
        names.push_back(std::move(name));
        if (item.amount.has_value()) {
            double a = *item.amount;
            if (!finite_number(a) || a <= 0 || a > kMaxItemAmount) invalid("item amount is out of range");
        }
        for (NutrientKey key : {NutrientKey::calories, NutrientKey::protein_g, NutrientKey::carbs_g,
                                NutrientKey::fat_g}) {
            if (!nutrient_field(item.nutrients, key).has_value()) {
                invalid("every item needs calories, protein, carbs and fat");
            }
        }
        check_nutrient_range(item.nutrients);
    }

    for (NutrientKey key : kNutrientKeys) {
        if (!is_all_or_none(key)) continue;
        int present = 0;
        for (const auto& item : items) {
            if (nutrient_field(item.nutrients, key).has_value()) ++present;
        }
        if (present != 0 && present != static_cast<int>(items.size())) {
            invalid("all-or-none nutrient is missing on some items");
        }
    }

    for (const auto& item : items) {
        if (!added_sugar_within_total(item.nutrients.added_sugar_g, item.nutrients.sugar_g)) {
            invalid("added sugar cannot exceed total sugar");
        }
        if (opts.added_sugar_required && item.nutrients.sugar_g.has_value() &&
            !item.nutrients.added_sugar_g.has_value()) {
            invalid("added sugar is required when sugar is given");
        }
    }

    ValidatedItems out;
    std::vector<Nutrients> values;
    for (std::size_t i = 0; i < items.size(); ++i) {
        MealItem item;
        item.position = static_cast<int>(i + 1);
        item.name = names[i];
        item.amount = items[i].amount;
        if (items[i].unit) {
            std::string unit = normalize_name(*items[i].unit);
            if (unit.size() > 20) invalid("item unit must be at most 20 characters");
            if (!unit.empty()) item.unit = unit;
        }
        item.nutrients = items[i].nutrients;
        out.items.push_back(item);
        values.push_back(item.nutrients);
    }
    out.totals = sum_nutrients(values);
    assert_meal_totals(out.totals);
    return out;
}

ValidatedItems scale_saved_meal(const std::vector<MealItem>& items, const Nutrients& totals,
                                const SavedMealScale& scale) {
    if (!finite_number(scale.servings) || scale.servings <= 0 || scale.servings > kMaxServings) {
        invalid("servings must be above 0 and at most 20");
    }
    if (items.empty()) {
        if (!scale.leave_out.empty() || !scale.item_amounts.empty()) {
            invalid("item reference did not match exactly one item");
        }
        ValidatedItems out;
        out.totals = scale_nutrients(totals, scale.servings);
        assert_meal_totals(out.totals);
        return out;
    }

    std::vector<MealItem> scaled = items;
    if (scale.servings != 1.0) {
        for (auto& item : scaled) {
            item.nutrients = scale_nutrients(item.nutrients, scale.servings);
            if (item.amount) item.amount = scale_amount(*item.amount, scale.servings);
            retag_estimates(item);
        }
    }

    std::vector<int> leave;
    for (const auto& name : scale.leave_out) {
        int pos = find_item(scaled, name).position;
        if (std::find(leave.begin(), leave.end(), pos) == leave.end()) leave.push_back(pos);
    }
    if (!leave.empty() && leave.size() >= scaled.size()) invalid("leave_out cannot remove every item");

    for (const auto& change : scale.item_amounts) {
        MealItem target = find_item(scaled, change.first);
        for (int pos : leave) {
            if (pos == target.position) invalid("item is both left out and given an amount");
        }
        if (!target.amount) invalid("item has no amount to change");
        if (!finite_number(change.second) || change.second <= 0 || change.second > kMaxItemAmount) {
            invalid("item amount is out of range");
        }
        for (auto& item : scaled) {
            if (item.position != target.position) continue;
            double factor = change.second / *item.amount;
            item.nutrients = scale_nutrients(item.nutrients, factor);
            item.amount = change.second;
            if (factor != 1.0) retag_estimates(item);
        }
    }

    ValidatedItems out;
    std::vector<Nutrients> values;
    int pos = 1;
    for (const auto& item : scaled) {
        bool skip = false;
        for (int p : leave) {
            if (p == item.position) skip = true;
        }
        if (skip) continue;
        MealItem kept = item;
        kept.position = pos++;
        out.items.push_back(kept);
        values.push_back(kept.nutrients);
    }
    out.totals = sum_nutrients(values);
    assert_meal_totals(out.totals);
    return out;
}

}  // namespace swasthyam
