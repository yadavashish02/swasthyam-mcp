#include "harness.hpp"
#include "swasthyam/portions.hpp"

using namespace swasthyam;

TEST(grams_and_kg_are_exact) {
    CHECK_NEAR(grams_for_amount(40, "g"), 40, 0.001);
    CHECK_NEAR(grams_for_amount(1.5, "kg"), 1500, 0.001);
}

TEST(indian_household_defaults) {
    CHECK_NEAR(grams_for_amount(1, "roti"), 40, 0.001);
    CHECK_NEAR(grams_for_amount(2, "chapati"), 80, 0.001);
    CHECK_NEAR(grams_for_amount(1, "phulka"), 40, 0.001);
    CHECK_NEAR(grams_for_amount(1, "katori"), 150, 0.001);
    CHECK_NEAR(grams_for_amount(2, "idli"), 80, 0.001);
    CHECK_NEAR(grams_for_amount(1, "cup"), 240, 0.001);
    CHECK_NEAR(grams_for_amount(1, "tbsp"), 15, 0.001);
}

TEST(food_portion_overrides_default) {
    std::vector<FoodPortion> portions{{"roti", 55, "1 roti"}};
    CHECK_NEAR(grams_for_amount(1, "roti", portions), 55, 0.001);
    CHECK_NEAR(grams_for_amount(2, "roti", portions), 110, 0.001);
}

TEST(unknown_or_non_positive_amount_is_refused) {
    CHECK(is_known_unit("katori"));
    CHECK(!is_known_unit("bowl"));
    CHECK_THROWS(grams_for_amount(1, "bowl"));
    CHECK_THROWS(grams_for_amount(0, "g"));
    CHECK_THROWS(grams_for_amount(-1, "roti"));
}
