#include "harness.hpp"
#include "support.hpp"
#include "swasthyam/nutrients.hpp"

using namespace swasthyam;

TEST(scale_per_100g_keeps_missing_missing) {
    Nutrients per;
    per.calories = 200;
    per.protein_g = 10;
    per.carbs_g = 20;
    per.fat_g = 5;
    // fiber missing
    auto scaled = scale_per_100g(per, 50);
    CHECK_NEAR(*scaled.calories, 100, 0.001);
    CHECK_NEAR(*scaled.protein_g, 5, 0.001);
    CHECK(!scaled.fiber_g.has_value());
}

TEST(scale_never_turns_missing_into_zero) {
    Nutrients per;
    per.calories = 100;
    auto scaled = scale_nutrients(per, 2);
    CHECK(!scaled.sodium_mg.has_value());
    CHECK_NEAR(*scaled.calories, 200, 0.001);
}

TEST(sum_items_rounds_to_two_decimals) {
    Nutrients a = macros(100.126, 10.111, 0, 1);
    Nutrients b = macros(50.126, 5.111, 0, 1);
    auto sum = sum_nutrients({a, b});
    CHECK_NEAR(*sum.calories, 150.25, 0.001);
    CHECK_NEAR(*sum.protein_g, 15.22, 0.001);
}

TEST(sum_optional_nutrient_stays_missing_when_nobody_recorded_it) {
    auto sum = sum_nutrients({macros(100, 10, 10, 1), macros(50, 5, 5, 1)});
    CHECK(!sum.fiber_g.has_value());
    CHECK(!sum.caffeine_mg.has_value());
}

TEST(added_sugar_cannot_exceed_total_sugar) {
    CHECK(added_sugar_within_total(5, 10));
    CHECK(added_sugar_within_total(std::nullopt, 10));
    CHECK(added_sugar_within_total(5, std::nullopt));
    CHECK(!added_sugar_within_total(12, 10));
}

TEST(meal_totals_reject_typo_ceilings) {
    Nutrients ok = macros(20000, 10, 10, 10);
    assert_meal_totals(ok);
    Nutrients too_much = macros(20001, 10, 10, 10);
    CHECK_THROWS(assert_meal_totals(too_much));
    Nutrients sodium = macros(100, 10, 10, 10);
    sodium.sodium_mg = 20001;
    CHECK_THROWS(assert_meal_totals(sodium));
}

TEST(measured_zero_is_kept) {
    Nutrients n = macros(0, 0, 0, 0);
    CHECK(n.calories.has_value());
    CHECK_EQ(*n.calories, 0);
    auto scaled = scale_per_100g(n, 50);
    CHECK(scaled.calories.has_value());
    CHECK_EQ(*scaled.calories, 0);
}
