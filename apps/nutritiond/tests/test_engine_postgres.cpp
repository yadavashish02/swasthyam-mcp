#include "harness.hpp"
#include "support.hpp"

#include <cstdlib>
#include <string>

using namespace swasthyam;

namespace {

std::string database_url() {
    const char* url = std::getenv("DATABASE_URL");
    return url ? std::string(url) : std::string();
}

bool postgres_configured() {
    if (!database_url().empty()) return true;
    const char* host = std::getenv("PGHOST");
    const char* db = std::getenv("PGDATABASE");
    return (host && host[0]) || (db && db[0]);
}

Engine open_engine(FrozenClock& clock) {
    if (!database_url().empty()) return Engine::postgres(clock, database_url());
    return Engine::postgres_from_env(clock);
}

}  // namespace

TEST(postgres_engine_requires_connection_settings_when_unset) {
    if (postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    CHECK_THROWS(Engine::postgres_from_env(clock));
}

TEST(postgres_persists_profile_and_meal_across_reconnect) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-persist-user";
    {
        auto engine = open_engine(clock);
        engine.delete_account(user);
        REQUIRE_OK(engine.ensure_profile(user));
        REQUIRE_OK(engine.set_timezone(user, "Asia/Kolkata"));
        auto logged = engine.log_meal(user, meal_req("dal chawal", macros(650, 22, 90, 12)));
        REQUIRE_OK(logged);
        CHECK(!logged.value().nutrients.fiber_g.has_value());
        REQUIRE_OK(engine.log_water(user, 250, std::nullopt));
    }

    auto engine = open_engine(clock);
    auto profile = engine.get_profile(user);
    REQUIRE_OK(profile);
    CHECK_EQ(profile.value().timezone, "Asia/Kolkata");
    CHECK(profile.value().timezone_saved);

    auto today = engine.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    CHECK_EQ(today.value()[0].description, "dal chawal");
    CHECK_NEAR(*today.value()[0].nutrients.calories, 650, 0.5);
    CHECK(!today.value()[0].nutrients.fiber_g.has_value());

    auto water = engine.get_water_today(user);
    REQUIRE_OK(water);
    CHECK_EQ(water.value().size(), 1u);
    CHECK_EQ(water.value()[0].amount_ml, 250);
}

TEST(postgres_isolates_users_and_deletes_only_one_account) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    auto engine = open_engine(clock);
    engine.delete_account("pg-iso-a");
    engine.delete_account("pg-iso-b");
    REQUIRE_OK(engine.ensure_profile("pg-iso-a"));
    REQUIRE_OK(engine.ensure_profile("pg-iso-b"));
    REQUIRE_OK(engine.log_meal("pg-iso-a", meal_req("private-a", macros(100, 1, 1, 1))));
    REQUIRE_OK(engine.log_meal("pg-iso-b", meal_req("private-b", macros(200, 2, 2, 2))));

    auto b_meals = engine.get_meals_today("pg-iso-b");
    REQUIRE_OK(b_meals);
    CHECK_EQ(b_meals.value().size(), 1u);
    CHECK_EQ(b_meals.value()[0].description, "private-b");

    REQUIRE_OK(engine.delete_account("pg-iso-a"));
    REQUIRE_ERR(engine.get_profile("pg-iso-a"), ErrorCode::not_found);
    auto still_b = engine.get_profile("pg-iso-b");
    REQUIRE_OK(still_b);
    auto b_after = engine.get_meals_today("pg-iso-b");
    REQUIRE_OK(b_after);
    CHECK_EQ(b_after.value().size(), 1u);
}

TEST(postgres_catalog_survives_reconnect) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    {
        auto engine = open_engine(clock);
        REQUIRE_OK(engine.ensure_profile("pg-catalog-user"));
        REQUIRE_OK(engine.seed_catalog({food("ifct-rice", FoodSource::ifct, "Rice", {"chawal"},
                                            macros(130, 2.7, 28, 0.3))}));
        auto hits = engine.search_foods("pg-catalog-user", "chawal", std::nullopt);
        REQUIRE_OK(hits);
        CHECK(!hits.value().empty());
    }
    auto engine = open_engine(clock);
    REQUIRE_OK(engine.ensure_profile("pg-catalog-user"));
    auto macros_out = engine.get_food_macros("pg-catalog-user", "ifct-rice", 100);
    REQUIRE_OK(macros_out);
    CHECK_EQ(macros_out.value().food.name, "Rice");
}

TEST(postgres_round_trips_goals_saved_meals_and_weight) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-roundtrip-user";
    {
        auto engine = open_engine(clock);
        engine.delete_account(user);
        REQUIRE_OK(engine.ensure_profile(user));
        Goals g;
        g.daily_calories = 2100;
        g.daily_protein_g = 90;
        REQUIRE_OK(engine.set_nutrition_goals(user, g));
        REQUIRE_OK(engine.save_meal(user, "Poha", meal_req("poha", macros(300, 8, 50, 6))));
        REQUIRE_OK(engine.set_weight_unit(user, WeightUnit::kg));
        REQUIRE_OK(engine.log_weight(user, 70.5, WeightUnit::kg, std::nullopt));
        SleepInput sleep;
        sleep.asleep_minutes = 420;
        REQUIRE_OK(engine.log_sleep(user, sleep));
    }
    auto engine = open_engine(clock);
    auto goals = engine.get_nutrition_goals(user);
    REQUIRE_OK(goals);
    CHECK(goals.value().daily_calories.has_value());
    CHECK_NEAR(*goals.value().daily_calories, 2100, 0.001);
    auto saved = engine.get_saved_meals(user);
    REQUIRE_OK(saved);
    CHECK_EQ(saved.value().size(), 1u);
    CHECK_EQ(saved.value()[0].name, "Poha");
    auto weight = engine.get_weight_today(user);
    REQUIRE_OK(weight);
    CHECK_EQ(weight.value().size(), 1u);
    CHECK_EQ(weight.value()[0].weight_g, 70500);
    auto nights = engine.get_sleep(user, "2026-03-15", "2026-03-15");
    REQUIRE_OK(nights);
    CHECK_EQ(nights.value().size(), 1u);
    CHECK_EQ(nights.value()[0].asleep_minutes, 420);
}

TEST(in_memory_engine_still_works_without_postgres) {
    FrozenClock clock{kNoonIstMs};
    auto engine = Engine::in_memory(clock);
    REQUIRE_OK(engine.ensure_profile("user-a"));
    auto logged = engine.log_meal("user-a", meal_req("in-memory", macros(300, 10, 40, 8)));
    REQUIRE_OK(logged);
    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
}
