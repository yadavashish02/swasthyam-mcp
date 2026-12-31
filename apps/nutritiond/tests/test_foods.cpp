#include "harness.hpp"
#include "support.hpp"
#include "swasthyam/foods.hpp"

using namespace swasthyam;

static std::vector<CatalogFood> catalog() {
    auto atta = food("ifct-atta", FoodSource::ifct, "Wheat flour, atta",
                     {"atta", "gehun ka atta", "आटा"}, macros(341, 12.1, 69.4, 1.7));
    auto roti = food("indb-roti", FoodSource::indb, "Roti", {"roti", "chapati", "phulka", "रोटी"},
                     macros(300, 9, 55, 4));
    roti.portions = {{"roti", 40, "1 roti"}};
    auto usda_bread = food("usda-bread", FoodSource::usda, "Bread, wheat", {"bread", "roti bread", "atta"},
                           macros(250, 10, 45, 3));
    usda_bread.source_id = "98765";
    auto maggi = food("off-maggi", FoodSource::off, "Maggi 2-Minute Noodles", {"maggi"},
                      macros(400, 8, 60, 14));
    maggi.barcode = "8901058852334";
    auto mine = food("user-sambar", FoodSource::user, "Mom's sambar", {"sambar", "mom sambar"},
                     macros(80, 4, 10, 2));
    mine.owner_id = "user-a";
    return {atta, roti, usda_bread, maggi, mine};
}

TEST(barcode_keeps_digits_and_checks_length) {
    CHECK_EQ(normalize_barcode("8 901058 852334"), "8901058852334");
    CHECK_EQ(normalize_barcode("123"), "");
    CHECK_EQ(normalize_barcode("123456789012345"), "");
}

TEST(search_ranks_exact_alias_then_indian_sources) {
    auto hits = rank_foods(catalog(), "roti", "user-a");
    CHECK(!hits.empty());
    CHECK_EQ(hits.front().food.id, "indb-roti");
}

TEST(search_accepts_hindi) {
    auto hits = rank_foods(catalog(), "रोटी", "user-a", "hi");
    CHECK(!hits.empty());
    CHECK_EQ(hits.front().food.id, "indb-roti");
}

TEST(search_prefers_ifct_over_usda_when_both_match) {
    auto hits = rank_foods(catalog(), "atta", "user-a");
    CHECK(hits.size() >= 2u);
    CHECK_EQ(hits.front().food.id, "ifct-atta");
    bool saw_usda = false;
    for (const auto& hit : hits) {
        if (hit.food.id == "usda-bread") saw_usda = true;
    }
    CHECK(saw_usda);
}

TEST(user_food_is_visible_to_owner) {
    auto hits = rank_foods(catalog(), "sambar", "user-a");
    CHECK(!hits.empty());
    CHECK_EQ(hits.front().food.id, "user-sambar");
}

TEST(user_food_is_hidden_from_other_users) {
    auto hits = rank_foods(catalog(), "sambar", "user-b");
    for (const auto& hit : hits) {
        CHECK(hit.food.id != "user-sambar");
    }
}

TEST(empty_search_query_is_refused) {
    CHECK_ERROR(rank_foods(catalog(), "   ", "user-a"), ErrorCode::invalid_argument);
}
