#include "swasthyam/foods.hpp"

#include "internal.hpp"

#include <algorithm>

namespace swasthyam {
namespace {

bool visible_to(const CatalogFood& food, const UserId& user_id) {
    if (food.source != FoodSource::user && !food.owner_id) return true;
    return food.owner_id.has_value() && *food.owner_id == user_id;
}

std::string fold(std::string_view s) { return ascii_lower(trim_copy(s)); }

bool exact_match(const CatalogFood& food, std::string_view query) {
    std::string q = fold(query);
    if (fold(food.name) == q) return true;
    for (const auto& alias : food.aliases) {
        if (fold(alias) == q) return true;
    }
    return false;
}

bool loose_match(const CatalogFood& food, std::string_view query) {
    if (exact_match(food, query)) return true;
    std::string q = fold(query);
    if (q.empty()) return false;
    if (fold(food.name).find(q) != std::string::npos) return true;
    for (const auto& alias : food.aliases) {
        if (fold(alias).find(q) != std::string::npos) return true;
    }
    return false;
}

int source_rank(FoodSource source) {
    switch (source) {
        case FoodSource::ifct: return 0;
        case FoodSource::indb: return 0;
        case FoodSource::usda: return 1;
        case FoodSource::off: return 2;
        case FoodSource::user: return 0;
    }
    return 3;
}

}  // namespace

std::string normalize_barcode(std::string_view raw) {
    std::string digits;
    for (char c : raw) {
        if (c >= '0' && c <= '9') digits.push_back(c);
    }
    if (digits.size() < 8 || digits.size() > 14) return {};
    return digits;
}

std::vector<FoodSearchHit> rank_foods(const std::vector<CatalogFood>& catalog, std::string_view query,
                                      const UserId& user_id, std::string_view locale) {
    (void)locale;
    if (trim_copy(query).empty()) invalid("search query is empty");

    struct Ranked {
        FoodSearchHit hit;
        int exact = 1;
        int user = 1;
        int source = 3;
    };
    std::vector<Ranked> ranked;
    for (const auto& food : catalog) {
        if (!visible_to(food, user_id)) continue;
        if (!loose_match(food, query)) continue;
        Ranked row;
        row.hit.food = food;
        row.exact = exact_match(food, query) ? 0 : 1;
        row.user = (food.owner_id && *food.owner_id == user_id) ? 0 : 1;
        row.source = source_rank(food.source);
        ranked.push_back(std::move(row));
    }
    std::sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
        if (a.exact != b.exact) return a.exact < b.exact;
        if (a.user != b.user) return a.user < b.user;
        if (a.source != b.source) return a.source < b.source;
        return a.hit.food.name < b.hit.food.name;
    });
    std::vector<FoodSearchHit> hits;
    hits.reserve(ranked.size());
    for (std::size_t i = 0; i < ranked.size(); ++i) {
        ranked[i].hit.rank = static_cast<int>(i);
        hits.push_back(std::move(ranked[i].hit));
    }
    return hits;
}

}  // namespace swasthyam
