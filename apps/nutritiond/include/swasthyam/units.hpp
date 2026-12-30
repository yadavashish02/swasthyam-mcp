#pragma once

#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace swasthyam {

int to_grams(double value, WeightUnit unit);
double from_grams(int grams, WeightUnit unit);
std::string format_weight(int grams, WeightUnit unit);
bool is_plausible_weight_grams(int grams);
WeightUnit pick_write_unit(std::optional<WeightUnit> explicit_unit,
                           std::optional<WeightUnit> preference);

int to_millimetres(double value, LengthUnit unit);
double from_millimetres(int mm, LengthUnit unit);
std::string format_length(int mm, LengthUnit unit);
bool is_plausible_length_mm(BodyKind kind, int mm);
int assert_plausible_length(BodyKind kind, double value, LengthUnit unit);
LengthUnit pick_length_write_unit(std::optional<LengthUnit> explicit_unit,
                                  std::optional<LengthUnit> preference);
bool is_body_kind(std::string_view kind);
std::optional<BodyKind> parse_body_kind(std::string_view kind);

int to_stored_integer(double value);

}  // namespace swasthyam
