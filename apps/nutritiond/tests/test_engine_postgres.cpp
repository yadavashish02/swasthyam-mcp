#include "harness.hpp"
#include "support.hpp"

#include <cstdlib>
#include <string>

using namespace swasthyam;

namespace {

std::string env_or_empty(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

bool postgres_configured() {
    if (!env_or_empty("DATABASE_URL").empty()) return true;
    return !env_or_empty("PGHOST").empty() || !env_or_empty("PGDATABASE").empty() ||
           !env_or_empty("PGUSER").empty();
}

Engine open_postgres(FrozenClock& clock) {
    std::string url = env_or_empty("DATABASE_URL");
    if (!url.empty()) return Engine::postgres(clock, url);
    return Engine::postgres_from_env(clock);
}

void reset_user(Engine& engine, const UserId& user_id) {
    engine.delete_account(user_id);
    REQUIRE_OK(engine.ensure_profile(user_id));
}

}  // namespace

// Local harness path stays in process memory. A new Engine::in_memory does
// not see another engine's meals.
TEST(in_memory_engine_does_not_survive_a_new_instance) {
    FrozenClock clock{kNoonIstMs};
    {
        auto engine = Engine::in_memory(clock);
        REQUIRE_OK(engine.ensure_profile("user-a"));
        REQUIRE_OK(engine.log_meal("user-a", meal_req("memory only", macros(300, 10, 40, 8))));
    }
    auto engine = Engine::in_memory(clock);
    REQUIRE_ERR(engine.get_profile("user-a"), ErrorCode::not_found);
}

TEST(postgres_from_env_requires_database_url_or_pg_settings) {
    if (postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    CHECK_THROWS(Engine::postgres_from_env(clock));
}

// Hosted Postgres (including Supabase) and later self-hosted Postgres share
// this factory. A stub that throws not_implemented fails this contract.
TEST(postgres_factory_is_implemented) {
    FrozenClock clock{kNoonIstMs};
    try {
        auto engine = Engine::postgres(clock, "postgresql://127.0.0.1:1/swasthyam");
        (void)engine;
    } catch (const Error& err) {
        CHECK(err.code() != ErrorCode::not_implemented);
    }
}

TEST(postgres_from_env_is_implemented_when_configured) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    try {
        auto engine = Engine::postgres_from_env(clock);
        (void)engine;
    } catch (const Error& err) {
        CHECK(err.code() != ErrorCode::not_implemented);
    }
}

// User journey: create a profile, log lunch and water, restart the process,
// and still see today's food on the Asia/Kolkata calendar day.
TEST(postgres_user_journey_survives_reconnect) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-journey-user";
    {
        auto engine = open_postgres(clock);
        reset_user(engine, user);
        auto profile = engine.get_profile(user);
        REQUIRE_OK(profile);
        CHECK_EQ(profile.value().timezone, "Asia/Kolkata");
        REQUIRE_OK(engine.set_timezone(user, "Asia/Kolkata"));

        auto logged = engine.log_meal(user, meal_req("dal chawal", macros(650, 22, 90, 12)));
        REQUIRE_OK(logged);
        CHECK(!logged.value().nutrients.fiber_g.has_value());
        REQUIRE_OK(engine.log_water(user, 250, std::nullopt));
    }

    auto engine = open_postgres(clock);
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

TEST(postgres_idempotent_meal_retry_survives_reconnect) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-idempotent-user";
    Id meal_id;
    {
        auto engine = open_postgres(clock);
        reset_user(engine, user);
        auto req = meal_req("poha", macros(300, 8, 50, 6));
        req.idempotency_key = "client-1";
        auto first = engine.log_meal(user, req);
        REQUIRE_OK(first);
        meal_id = first.value().id;
    }
    auto engine = open_postgres(clock);
    auto req = meal_req("poha", macros(300, 8, 50, 6));
    req.idempotency_key = "client-1";
    auto second = engine.log_meal(user, req);
    REQUIRE_OK(second);
    CHECK_EQ(second.value().id, meal_id);
    auto today = engine.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
}

TEST(postgres_users_cannot_see_or_delete_each_others_data) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    auto engine = open_postgres(clock);
    reset_user(engine, "pg-iso-a");
    reset_user(engine, "pg-iso-b");
    auto logged = engine.log_meal("pg-iso-a", meal_req("private-a", macros(100, 1, 1, 1)));
    REQUIRE_OK(logged);
    REQUIRE_OK(engine.log_meal("pg-iso-b", meal_req("private-b", macros(200, 2, 2, 2))));

    REQUIRE_ERR(engine.get_meal("pg-iso-b", logged.value().id), ErrorCode::not_found);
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

TEST(postgres_goals_saved_meals_weight_and_sleep_survive_reconnect) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-roundtrip-user";
    {
        auto engine = open_postgres(clock);
        reset_user(engine, user);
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

    auto engine = open_postgres(clock);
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

TEST(postgres_catalog_search_survives_reconnect) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    {
        auto engine = open_postgres(clock);
        reset_user(engine, "pg-catalog-user");
        REQUIRE_OK(engine.seed_catalog({food("ifct-rice", FoodSource::ifct, "Rice", {"chawal"},
                                            macros(130, 2.7, 28, 0.3))}));
        auto hits = engine.search_foods("pg-catalog-user", "chawal", std::nullopt);
        REQUIRE_OK(hits);
        CHECK(!hits.value().empty());
    }
    auto engine = open_postgres(clock);
    REQUIRE_OK(engine.ensure_profile("pg-catalog-user"));
    auto macros_out = engine.get_food_macros("pg-catalog-user", "ifct-rice", 100);
    REQUIRE_OK(macros_out);
    CHECK_EQ(macros_out.value().food.name, "Rice");
    CHECK(!macros_out.value().nutrients.fiber_g.has_value());
}

// Swapping Supabase for self-hosted Postgres is a connection-string change.
// The same factory accepts a standard postgres URI.
TEST(postgres_accepts_standard_connection_uris) {
    FrozenClock clock{kNoonIstMs};
    try {
        auto engine = Engine::postgres(clock, "postgres://127.0.0.1:1/swasthyam");
        (void)engine;
    } catch (const Error& err) {
        CHECK(err.code() != ErrorCode::not_implemented);
    }
}
