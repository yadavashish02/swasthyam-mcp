#include "harness.hpp"
#include "support.hpp"

using namespace swasthyam;

static void seed(Engine& engine) {
    auto atta = food("ifct-atta", FoodSource::ifct, "Wheat flour, atta", {"atta", "आटा"},
                     macros(341, 12.1, 69.4, 1.7));
    atta.per_100g.fiber_g = 11.2;
    auto roti = food("indb-roti", FoodSource::indb, "Roti", {"roti", "chapati", "रोटी"},
                     macros(300, 9, 55, 4));
    roti.portions = {{"roti", 40, "1 roti"}};
    auto usda = food("usda-rice", FoodSource::usda, "Rice, cooked", {"rice"}, macros(130, 2.7, 28, 0.3));
    usda.source_id = "168878";
    auto maggi = food("off-maggi", FoodSource::off, "Maggi", {"maggi"}, macros(400, 8, 60, 14));
    maggi.barcode = "8901058852334";
    REQUIRE_OK(engine.seed_catalog({atta, roti, usda, maggi}));
}

TEST(engine_search_and_macros_scale_from_catalog) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    seed(engine);
    auto hits = engine.search_foods("user-a", "roti", std::nullopt);
    REQUIRE_OK(hits);
    CHECK(!hits.value().empty());
    CHECK_EQ(hits.value().front().food.id, "indb-roti");

    auto macros100 = engine.get_food_macros("user-a", "ifct-atta", 100);
    REQUIRE_OK(macros100);
    CHECK_NEAR(*macros100.value().nutrients.calories, 341, 0.2);

    auto half = engine.get_food_macros("user-a", "ifct-atta", 50);
    REQUIRE_OK(half);
    CHECK_NEAR(*half.value().nutrients.calories, 170.5, 0.2);
    CHECK(half.value().nutrients.fiber_g.has_value());
}

TEST(fdc_id_is_an_alias_for_usda_catalog_rows) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    seed(engine);
    auto row = engine.get_food_macros_by_fdc_id("user-a", "168878", 200);
    REQUIRE_OK(row);
    CHECK_NEAR(*row.value().nutrients.calories, 260, 0.2);
}

TEST(barcode_lookup_and_invalid_barcode) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    seed(engine);
    auto hit = engine.lookup_barcode("user-a", "8901-0588-52334");
    REQUIRE_OK(hit);
    CHECK_EQ(hit.value().id, "off-maggi");
    REQUIRE_ERR(engine.lookup_barcode("user-a", "123"), ErrorCode::invalid_argument);
    REQUIRE_ERR(engine.lookup_barcode("user-a", "00000000"), ErrorCode::not_found);
}

TEST(catalog_serving_ref_logs_the_meal_as_an_estimate) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    seed(engine);

    auto atta = meal_req("atta", macros(341, 12.1, 69.4, 1.7));
    FoodRef atta_ref;
    atta_ref.source = FoodSource::ifct;
    atta_ref.id = "ifct-atta";
    atta_ref.servings = 1;
    atta.food_ref = atta_ref;
    atta.user_stated = {"protein_g"};
    auto logged_atta = engine.log_meal("user-a", atta);
    REQUIRE_OK(logged_atta);
    CHECK(logged_atta.value().sources.calories.has_value());
    CHECK(logged_atta.value().sources.calories->source == NutrientSource::estimate);
    CHECK(logged_atta.value().sources.protein_g.has_value());
    CHECK(logged_atta.value().sources.protein_g->source == NutrientSource::user);

    auto maggi = food("8901058852334", FoodSource::off, "Maggi", {"maggi"}, macros(400, 8, 60, 14));
    maggi.barcode = "8901058852334";
    REQUIRE_OK(engine.seed_catalog({maggi}));
    auto packet = meal_req("maggi", macros(400, 8, 60, 14));
    FoodRef off_ref;
    off_ref.source = FoodSource::off;
    off_ref.id = "8901058852334";
    off_ref.servings = 1;
    packet.food_ref = off_ref;
    auto logged_off = engine.log_meal("user-a", packet);
    REQUIRE_OK(logged_off);
    CHECK(logged_off.value().sources.calories.has_value());
    CHECK(logged_off.value().sources.calories->source == NutrientSource::estimate);

    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 2u);
}

TEST(off_barcode_and_usda_fdc_id_verify_the_logged_meal) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    seed(engine);

    auto maggi = meal_req("maggi", macros(400, 8, 60, 14));
    FoodRef off_ref;
    off_ref.source = FoodSource::off;
    off_ref.id = "8901058852334";
    off_ref.amount_g = 100;
    maggi.food_ref = off_ref;
    auto logged_off = engine.log_meal("user-a", maggi);
    REQUIRE_OK(logged_off);
    CHECK(logged_off.value().sources.calories.has_value());
    CHECK(logged_off.value().sources.calories->source == NutrientSource::off);

    auto rice = meal_req("rice", macros(260, 5.4, 56, 0.6));
    FoodRef usda_ref;
    usda_ref.source = FoodSource::usda;
    usda_ref.id = "168878";
    usda_ref.amount_g = 200;
    rice.food_ref = usda_ref;
    auto logged_rice = engine.log_meal("user-a", rice);
    REQUIRE_OK(logged_rice);
    CHECK(logged_rice.value().sources.calories.has_value());
    CHECK(logged_rice.value().sources.calories->source == NutrientSource::usda);
}

TEST(verified_food_ref_is_labelled_on_the_logged_meal) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    seed(engine);
    auto req = meal_req("atta roti", macros(136.4, 4.84, 27.76, 0.68));
    FoodRef ref;
    ref.source = FoodSource::ifct;
    ref.id = "ifct-atta";
    ref.amount_g = 40;
    req.food_ref = ref;
    auto logged = engine.log_meal("user-a", req);
    REQUIRE_OK(logged);
    CHECK(logged.value().sources.calories.has_value());
    CHECK(logged.value().sources.calories->source == NutrientSource::ifct);
}
