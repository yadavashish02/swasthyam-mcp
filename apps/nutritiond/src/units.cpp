#include "swasthyam/units.hpp"

#include "internal.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace swasthyam {
namespace {

constexpr double kGramsPerKg = 1000.0;
constexpr double kGramsPerLb = 453.59237;
constexpr double kMmPerCm = 10.0;
constexpr double kMmPerIn = 25.4;

struct Range {
    int min;
    int max;
};

Range length_range(BodyKind kind) {
    switch (kind) {
        case BodyKind::waist: return {350, 2500};
        case BodyKind::hips: return {500, 3000};
        case BodyKind::neck: return {200, 900};
        case BodyKind::chest: return {500, 2500};
        case BodyKind::shoulders: return {600, 2500};
        case BodyKind::upper_arm: return {120, 1000};
        case BodyKind::forearm: return {120, 700};
        case BodyKind::thigh: return {250, 1500};
        case BodyKind::calf: return {150, 1200};
    }
    return {0, 0};
}

double round1(double v) { return std::round(v * 10.0) / 10.0; }

int stored_count(double value, const char* outside_range) {
    if (value < static_cast<double>(std::numeric_limits<long>::min()) ||
        value > static_cast<double>(std::numeric_limits<long>::max())) {
        invalid(outside_range);
    }
    long rounded = std::lround(value);
    if (rounded < std::numeric_limits<int>::min() || rounded > std::numeric_limits<int>::max()) {
        invalid(outside_range);
    }
    return static_cast<int>(rounded);
}

std::string format_one_decimal(double v, const char* unit) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f %s", v, unit);
    std::string s(buf);
    // Drop a trailing .0 so 80 cm stays "80 cm"? Tests expect "80 cm" and "75.5 kg".
    auto dot = s.find('.');
    auto sp = s.find(' ');
    if (dot != std::string::npos && sp != std::string::npos && s[dot + 1] == '0' && dot + 2 == sp) {
        s.erase(dot, 2);
    }
    return s;
}

}  // namespace

int to_grams(double value, WeightUnit unit) {
    if (!finite_number(value)) invalid("invalid weight value");
    double grams = unit == WeightUnit::kg ? value * kGramsPerKg : value * kGramsPerLb;
    return stored_count(grams, "weight is outside the plausible range");
}

double from_grams(int grams, WeightUnit unit) {
    return unit == WeightUnit::kg ? grams / kGramsPerKg : grams / kGramsPerLb;
}

std::string format_weight(int grams, WeightUnit unit) {
    return format_one_decimal(from_grams(grams, unit), unit == WeightUnit::kg ? "kg" : "lb");
}

bool is_plausible_weight_grams(int grams) {
    return grams >= kMinWeightG && grams <= kMaxWeightG;
}

WeightUnit pick_write_unit(std::optional<WeightUnit> explicit_unit,
                           std::optional<WeightUnit> preference) {
    if (explicit_unit) return *explicit_unit;
    if (preference) return *preference;
    invalid("no weight unit given and no preference set");
}

int to_millimetres(double value, LengthUnit unit) {
    if (!finite_number(value)) invalid("invalid length value");
    double mm = unit == LengthUnit::cm ? value * kMmPerCm : value * kMmPerIn;
    return stored_count(mm, "length is outside the plausible range");
}

double from_millimetres(int mm, LengthUnit unit) {
    double v = unit == LengthUnit::cm ? mm / kMmPerCm : mm / kMmPerIn;
    return round1(v);
}

std::string format_length(int mm, LengthUnit unit) {
    return format_one_decimal(from_millimetres(mm, unit), unit == LengthUnit::cm ? "cm" : "in");
}

bool is_plausible_length_mm(BodyKind kind, int mm) {
    Range r = length_range(kind);
    return mm >= r.min && mm <= r.max;
}

int assert_plausible_length(BodyKind kind, double value, LengthUnit unit) {
    int mm = to_millimetres(value, unit);
    if (!is_plausible_length_mm(kind, mm)) invalid("length is outside the plausible range");
    return mm;
}

LengthUnit pick_length_write_unit(std::optional<LengthUnit> explicit_unit,
                                  std::optional<LengthUnit> preference) {
    if (explicit_unit) return *explicit_unit;
    if (preference) return *preference;
    invalid("no length unit given and no preference set");
}

bool is_body_kind(std::string_view kind) { return parse_body_kind(kind).has_value(); }

std::optional<BodyKind> parse_body_kind(std::string_view kind) {
    if (kind == "waist") return BodyKind::waist;
    if (kind == "hips") return BodyKind::hips;
    if (kind == "neck") return BodyKind::neck;
    if (kind == "chest") return BodyKind::chest;
    if (kind == "shoulders") return BodyKind::shoulders;
    if (kind == "upper_arm") return BodyKind::upper_arm;
    if (kind == "forearm") return BodyKind::forearm;
    if (kind == "thigh") return BodyKind::thigh;
    if (kind == "calf") return BodyKind::calf;
    return std::nullopt;
}

int to_stored_integer(double value) { return static_cast<int>(std::lround(value)); }

}  // namespace swasthyam
