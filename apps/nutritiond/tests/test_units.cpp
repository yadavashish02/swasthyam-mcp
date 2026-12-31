#include "harness.hpp"
#include "swasthyam/units.hpp"

#include <cmath>

using namespace swasthyam;

TEST(weight_kg_and_lb_round_trip) {
    CHECK_EQ(to_grams(75.5, WeightUnit::kg), 75500);
    CHECK_EQ(to_grams(1, WeightUnit::lb), 454);
    CHECK_EQ(to_grams(165, WeightUnit::lb), 74843);
    CHECK_NEAR(from_grams(75500, WeightUnit::kg), 75.5, 0.001);
    CHECK_NEAR(from_grams(74843, WeightUnit::kg), 74.843, 0.001);
    CHECK_EQ(format_weight(75500, WeightUnit::kg), "75.5 kg");
}

TEST(weight_plausible_range_is_a_typo_guard) {
    CHECK(is_plausible_weight_grams(20000));
    CHECK(is_plausible_weight_grams(500000));
    CHECK(!is_plausible_weight_grams(19999));
    CHECK(!is_plausible_weight_grams(500001));
    CHECK_THROWS(to_grams(NAN, WeightUnit::kg));
}

TEST(huge_weight_and_length_do_not_wrap_into_the_stored_range) {
    CHECK_EQ(to_grams(20, WeightUnit::kg), 20000);
    CHECK_EQ(to_grams(500, WeightUnit::kg), 500000);
    CHECK_THROWS(to_grams(536870992, WeightUnit::kg));
    CHECK_THROWS(to_grams(-536870992, WeightUnit::kg));
    CHECK_THROWS(to_millimetres(2147483728, LengthUnit::cm));
    CHECK_THROWS(to_millimetres(-2147483728, LengthUnit::cm));
}

TEST(pick_write_unit_refuses_to_guess) {
    CHECK(pick_write_unit(WeightUnit::lb, WeightUnit::kg) == WeightUnit::lb);
    CHECK(pick_write_unit(std::nullopt, WeightUnit::lb) == WeightUnit::lb);
    CHECK_THROWS(pick_write_unit(std::nullopt, std::nullopt));
}

TEST(length_cm_and_in_store_millimetres) {
    CHECK_EQ(to_millimetres(80, LengthUnit::cm), 800);
    CHECK_EQ(to_millimetres(31.5, LengthUnit::in), 800);
    CHECK_NEAR(from_millimetres(800, LengthUnit::cm), 80.0, 0.001);
    CHECK_EQ(format_length(800, LengthUnit::cm), "80 cm");
}

TEST(length_write_unit_ignores_weight_preference) {
    CHECK(pick_length_write_unit(LengthUnit::in, LengthUnit::cm) == LengthUnit::in);
    CHECK_THROWS(pick_length_write_unit(std::nullopt, std::nullopt));
}

TEST(body_site_plausible_range) {
    CHECK(is_body_kind("waist"));
    CHECK(is_body_kind("upper_arm"));
    CHECK(!is_body_kind("left_arm"));
    CHECK(parse_body_kind("calf").has_value());
    CHECK(is_plausible_length_mm(BodyKind::waist, 800));
    CHECK(!is_plausible_length_mm(BodyKind::waist, 80));  // 80 mm, likely cm typed as mm
    CHECK_EQ(assert_plausible_length(BodyKind::waist, 80, LengthUnit::cm), 800);
    CHECK_THROWS(assert_plausible_length(BodyKind::waist, 8, LengthUnit::cm));
}

TEST(stored_integer_rounds) {
    CHECK_EQ(to_stored_integer(388.54), 389);
    CHECK_EQ(to_stored_integer(388.4), 388);
}
