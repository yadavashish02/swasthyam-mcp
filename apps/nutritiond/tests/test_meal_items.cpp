#include "harness.hpp"
#include "support.hpp"
#include "swasthyam/meal_items.hpp"

#include <vector>

using namespace swasthyam;

TEST(validate_items_requires_the_four_macros) {
    auto bad = item("dal", 100, 5, 10, 2);
    bad.nutrients.fat_g.reset();
    CHECK_ERROR(validate_items({bad}, {}), ErrorCode::invalid_argument);
}

TEST(validate_items_sums_totals) {
    auto a = item("roti", 120, 4, 22, 2);
    auto b = item("dal", 180, 10, 20, 4);
    auto out = validate_items({a, b}, {});
    CHECK_EQ(out.items.size(), 2u);
    CHECK_EQ(out.items[0].position, 1);
    CHECK_NEAR(*out.totals.calories, 300, 0.001);
    CHECK_NEAR(*out.totals.protein_g, 14, 0.001);
}

TEST(fiber_sugar_sodium_saturated_fat_are_all_or_none) {
    auto a = item("roti", 120, 4, 22, 2);
    auto b = item("dal", 180, 10, 20, 4);
    a.nutrients.fiber_g = 3;
    CHECK_THROWS(validate_items({a, b}, {}));
    b.nutrients.fiber_g = 6;
    auto out = validate_items({a, b}, {});
    CHECK_NEAR(*out.totals.fiber_g, 9, 0.001);
}

TEST(caffeine_and_trans_fat_sum_over_items_that_carry_them) {
    auto a = item("chai", 50, 2, 6, 2);
    auto b = item("roti", 120, 4, 22, 2);
    a.nutrients.caffeine_mg = 40;
    auto out = validate_items({a, b}, {});
    CHECK_NEAR(*out.totals.caffeine_mg, 40, 0.001);
}

TEST(item_count_and_amount_bounds) {
    CHECK_ERROR(validate_items({}, {}), ErrorCode::invalid_argument);
    std::vector<MealItemInput> many(31, item("x", 1, 0, 0, 0));
    CHECK_ERROR(validate_items(many, {}), ErrorCode::invalid_argument);
    auto bad = item("rice", 100, 2, 20, 0);
    bad.amount = 0;
    CHECK_ERROR(validate_items({bad}, {}), ErrorCode::invalid_argument);
}

TEST(added_sugar_gate_and_added_le_total) {
    auto a = item("lassi", 150, 5, 20, 4);
    a.nutrients.sugar_g = 18;
    CHECK_THROWS(validate_items({a}, ValidateItemsOptions{true}));
    a.nutrients.added_sugar_g = 20;
    CHECK_THROWS(validate_items({a}, ValidateItemsOptions{false}));
    a.nutrients.added_sugar_g = 12;
    auto out = validate_items({a}, ValidateItemsOptions{true});
    CHECK_NEAR(*out.totals.added_sugar_g, 12, 0.001);
}

TEST(saved_meal_servings_then_item_amounts_then_leave_out) {
    MealItem roti;
    roti.position = 1;
    roti.name = "roti";
    roti.amount = 40;
    roti.unit = "g";
    roti.nutrients = macros(120, 4, 22, 2);
    MealItem dal;
    dal.position = 2;
    dal.name = "dal";
    dal.amount = 150;
    dal.unit = "g";
    dal.nutrients = macros(180, 10, 20, 4);

    SavedMealScale scale;
    scale.servings = 2;
    scale.item_amounts = {{"roti", 40}};  // ate one roti, not two
    scale.leave_out = {"dal"};
    auto out = scale_saved_meal({roti, dal}, macros(300, 14, 42, 6), scale);
    CHECK_EQ(out.items.size(), 1u);
    CHECK_EQ(out.items[0].name, "roti");
    CHECK_NEAR(*out.totals.calories, 120, 0.5);
}

TEST(repeated_leave_out_does_not_count_as_two_items) {
    MealItem roti;
    roti.position = 1;
    roti.name = "roti";
    roti.amount = 40;
    roti.unit = "g";
    roti.nutrients = macros(120, 4, 22, 2);
    MealItem dal;
    dal.position = 2;
    dal.name = "dal";
    dal.amount = 150;
    dal.unit = "g";
    dal.nutrients = macros(180, 10, 20, 4);

    SavedMealScale scale;
    scale.leave_out = {"roti", "roti"};
    auto out = scale_saved_meal({roti, dal}, macros(300, 14, 42, 6), scale);
    CHECK_EQ(out.items.size(), 1u);
    CHECK_EQ(out.items[0].name, "dal");
}

TEST(oversized_numeric_item_ref_is_refused) {
    MealItem roti;
    roti.position = 1;
    roti.name = "roti";
    roti.amount = 40;
    roti.unit = "g";
    roti.nutrients = macros(120, 4, 22, 2);

    SavedMealScale scale;
    scale.leave_out = {"9999999999"};
    CHECK_ERROR(scale_saved_meal({roti}, macros(120, 4, 22, 2), scale), ErrorCode::invalid_argument);
}

TEST(normalize_name_trims_and_is_case_ready) {
    CHECK_EQ(normalize_name("  Dal Tadka  "), "Dal Tadka");
}
