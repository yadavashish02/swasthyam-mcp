#pragma once

#include "swasthyam/error.hpp"
#include "swasthyam/types.hpp"

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace swasthyam {

[[noreturn]] inline void fail(ErrorCode code, std::string message) {
    throw Error(code, std::move(message));
}

[[noreturn]] inline void invalid(std::string message) {
    fail(ErrorCode::invalid_argument, std::move(message));
}

inline std::string trim_copy(std::string_view s) {
    std::size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\n' || s[b] == '\r')) ++b;
    std::size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\n' || s[e - 1] == '\r')) --e;
    return std::string(s.substr(b, e - b));
}

inline std::string ascii_lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

inline bool finite_number(double v) { return std::isfinite(v); }

enum class NutrientKey {
    calories,
    protein_g,
    carbs_g,
    fat_g,
    saturated_fat_g,
    trans_fat_g,
    fiber_g,
    sugar_g,
    added_sugar_g,
    alcohol_g,
    caffeine_mg,
    sodium_mg,
};

inline constexpr NutrientKey kNutrientKeys[] = {
    NutrientKey::calories,     NutrientKey::protein_g, NutrientKey::carbs_g,
    NutrientKey::fat_g,        NutrientKey::saturated_fat_g, NutrientKey::trans_fat_g,
    NutrientKey::fiber_g,      NutrientKey::sugar_g, NutrientKey::added_sugar_g,
    NutrientKey::alcohol_g,    NutrientKey::caffeine_mg, NutrientKey::sodium_mg,
};

inline const char* nutrient_key_name(NutrientKey key) {
    switch (key) {
        case NutrientKey::calories: return "calories";
        case NutrientKey::protein_g: return "protein_g";
        case NutrientKey::carbs_g: return "carbs_g";
        case NutrientKey::fat_g: return "fat_g";
        case NutrientKey::saturated_fat_g: return "saturated_fat_g";
        case NutrientKey::trans_fat_g: return "trans_fat_g";
        case NutrientKey::fiber_g: return "fiber_g";
        case NutrientKey::sugar_g: return "sugar_g";
        case NutrientKey::added_sugar_g: return "added_sugar_g";
        case NutrientKey::alcohol_g: return "alcohol_g";
        case NutrientKey::caffeine_mg: return "caffeine_mg";
        case NutrientKey::sodium_mg: return "sodium_mg";
    }
    return "";
}

inline Nutrient& nutrient_field(Nutrients& n, NutrientKey key) {
    switch (key) {
        case NutrientKey::calories: return n.calories;
        case NutrientKey::protein_g: return n.protein_g;
        case NutrientKey::carbs_g: return n.carbs_g;
        case NutrientKey::fat_g: return n.fat_g;
        case NutrientKey::saturated_fat_g: return n.saturated_fat_g;
        case NutrientKey::trans_fat_g: return n.trans_fat_g;
        case NutrientKey::fiber_g: return n.fiber_g;
        case NutrientKey::sugar_g: return n.sugar_g;
        case NutrientKey::added_sugar_g: return n.added_sugar_g;
        case NutrientKey::alcohol_g: return n.alcohol_g;
        case NutrientKey::caffeine_mg: return n.caffeine_mg;
        case NutrientKey::sodium_mg: return n.sodium_mg;
    }
    return n.calories;
}

inline const Nutrient& nutrient_field(const Nutrients& n, NutrientKey key) {
    return nutrient_field(const_cast<Nutrients&>(n), key);
}

inline std::optional<NutrientTag>& source_field(NutrientSources& s, NutrientKey key) {
    switch (key) {
        case NutrientKey::calories: return s.calories;
        case NutrientKey::protein_g: return s.protein_g;
        case NutrientKey::carbs_g: return s.carbs_g;
        case NutrientKey::fat_g: return s.fat_g;
        case NutrientKey::saturated_fat_g: return s.saturated_fat_g;
        case NutrientKey::trans_fat_g: return s.trans_fat_g;
        case NutrientKey::fiber_g: return s.fiber_g;
        case NutrientKey::sugar_g: return s.sugar_g;
        case NutrientKey::added_sugar_g: return s.added_sugar_g;
        case NutrientKey::alcohol_g: return s.alcohol_g;
        case NutrientKey::caffeine_mg: return s.caffeine_mg;
        case NutrientKey::sodium_mg: return s.sodium_mg;
    }
    return s.calories;
}

inline const std::optional<NutrientTag>& source_field(const NutrientSources& s, NutrientKey key) {
    return source_field(const_cast<NutrientSources&>(s), key);
}

inline bool is_all_or_none(NutrientKey key) {
    return key == NutrientKey::saturated_fat_g || key == NutrientKey::sodium_mg ||
           key == NutrientKey::fiber_g || key == NutrientKey::sugar_g ||
           key == NutrientKey::added_sugar_g;
}

inline bool is_optional_sum(NutrientKey key) {
    return key == NutrientKey::trans_fat_g || key == NutrientKey::alcohol_g ||
           key == NutrientKey::caffeine_mg;
}

inline bool is_required_macro(NutrientKey key) {
    return key == NutrientKey::calories || key == NutrientKey::protein_g ||
           key == NutrientKey::carbs_g || key == NutrientKey::fat_g;
}

inline double nutrient_max(NutrientKey key) {
    switch (key) {
        case NutrientKey::calories: return kMaxCalories;
        case NutrientKey::alcohol_g: return kMaxAlcoholG;
        case NutrientKey::caffeine_mg: return kMaxCaffeineMg;
        case NutrientKey::sodium_mg: return kMaxSodiumMg;
        default: return kMaxMacroG;
    }
}

inline bool nutrients_have_any(const Nutrients& n) {
    for (NutrientKey key : kNutrientKeys) {
        if (nutrient_field(n, key).has_value()) return true;
    }
    return false;
}

inline NutrientSource food_source_as_nutrient(FoodSource source) {
    switch (source) {
        case FoodSource::ifct: return NutrientSource::ifct;
        case FoodSource::indb: return NutrientSource::indb;
        case FoodSource::usda: return NutrientSource::usda;
        case FoodSource::off: return NutrientSource::off;
        case FoodSource::user: return NutrientSource::user;
    }
    return NutrientSource::estimate;
}

std::string format_utc_iso(InstantMs ms);
InstantMs parse_utc_iso(std::string_view iso);
bool try_parse_utc_iso(std::string_view iso, InstantMs& out);

}  // namespace swasthyam
