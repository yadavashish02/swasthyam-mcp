#include "harness.hpp"
#include "support.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

using namespace swasthyam;

// Postgres harness for Engine::postgres.
//
// `make test-cpp` skips these checks. To develop the persistence code:
//
//   DATABASE_URL='postgresql://...' make -C apps/nutritiond test
//
// DATABASE_URL is a standard Postgres URI. While developing, that URI is the
// Supabase database connection string. The same tests run against a later
// self-hosted Postgres by changing only the URI. libpq PGHOST, PGDATABASE,
// PGUSER, and PGPASSWORD are accepted when DATABASE_URL is unset.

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

bool skip_postgres() {
    if (postgres_configured()) return false;
    static bool announced = false;
    if (!announced) {
        std::cout << "SKIP  postgres harness: set DATABASE_URL to the Supabase "
                     "Postgres URI, or to any standard Postgres URI\n";
        announced = true;
    }
    return true;
}

Engine open_postgres(FrozenClock& clock) {
    try {
        std::string url = env_or_empty("DATABASE_URL");
        if (!url.empty()) return Engine::postgres(clock, url);
        return Engine::postgres_from_env(clock);
    } catch (const Error& err) {
        throw CheckFail{__FILE__, __LINE__, "postgres harness could not connect: " + err.message()};
    }
}

void reset_user(Engine& engine, const UserId& user_id) {
    engine.delete_account(user_id);
    REQUIRE_OK(engine.ensure_profile(user_id));
}

std::string shell_quote(const std::string& value) {
    std::string out = "'";
    for (char c : value) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

std::string psql_query(const std::string& sql) {
    std::string cmd = "psql -v ON_ERROR_STOP=1 -At";
    std::string url = env_or_empty("DATABASE_URL");
    if (!url.empty()) cmd += " " + shell_quote(url);
    cmd += " -c " + shell_quote(sql);
    std::array<char, 256> buf{};
    std::string out;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        throw CheckFail{__FILE__, __LINE__, "could not start psql for schema checks"};
    }
    while (fgets(buf.data(), static_cast<int>(buf.size()), pipe)) out += buf.data();
    int status = pclose(pipe);
    if (status != 0) {
        throw CheckFail{__FILE__, __LINE__, "psql schema check failed: " + out};
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

}  // namespace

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

TEST(postgres_user_journey_survives_reconnect) {
    if (skip_postgres()) return;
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

TEST(postgres_from_env_sees_the_same_database_as_database_url) {
    if (skip_postgres()) return;
    if (env_or_empty("DATABASE_URL").empty()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-env-user";
    {
        auto engine = Engine::postgres(clock, env_or_empty("DATABASE_URL"));
        reset_user(engine, user);
        REQUIRE_OK(engine.log_meal(user, meal_req("env meal", macros(400, 12, 50, 10))));
    }
    auto engine = Engine::postgres_from_env(clock);
    auto today = engine.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    CHECK_EQ(today.value()[0].description, "env meal");
}

TEST(postgres_idempotent_meal_retry_survives_reconnect) {
    if (skip_postgres()) return;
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
    if (skip_postgres()) return;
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
    if (skip_postgres()) return;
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

TEST(postgres_planned_meal_does_not_count_until_confirmed_after_reconnect) {
    if (skip_postgres()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-plan-user";
    Id plan_id;
    {
        auto engine = open_postgres(clock);
        reset_user(engine, user);
        auto planned = engine.plan_meal(user, "2026-03-15T13:00", meal_req("planned thali", macros(500, 20, 60, 15)));
        REQUIRE_OK(planned);
        plan_id = planned.value().id;
        auto today = engine.get_meals_today(user);
        REQUIRE_OK(today);
        CHECK_EQ(today.value().size(), 0u);
    }
    auto engine = open_postgres(clock);
    auto plan = engine.get_meal_plan(user, "2026-03-15", "2026-03-15");
    REQUIRE_OK(plan);
    CHECK_EQ(plan.value().size(), 1u);
    CHECK_EQ(plan.value()[0].id, plan_id);
    auto confirmed = engine.confirm_planned_meal(user, plan_id, std::nullopt);
    REQUIRE_OK(confirmed);
    auto today = engine.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    auto gone = engine.get_meal_plan(user, "2026-03-15", "2026-03-15");
    REQUIRE_OK(gone);
    CHECK_EQ(gone.value().size(), 0u);
}

TEST(postgres_activity_and_body_survive_reconnect) {
    if (skip_postgres()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-metrics-user";
    {
        auto engine = open_postgres(clock);
        reset_user(engine, user);
        REQUIRE_OK(engine.set_activity_credit(user, 50));
        REQUIRE_OK(engine.set_length_unit(user, LengthUnit::cm));
        REQUIRE_OK(engine.log_active_calories(user, 400, std::string("walk"), std::nullopt));
        REQUIRE_OK(engine.log_body_measurement(user, BodyKind::waist, 80, std::nullopt, std::nullopt));
    }
    auto engine = open_postgres(clock);
    auto activity = engine.get_active_calories(user, "2026-03-15");
    REQUIRE_OK(activity);
    CHECK_EQ(activity.value().size(), 1u);
    CHECK_EQ(activity.value()[0].kcal, 400);
    CHECK_EQ(activity.value()[0].credit_pct, 50);
    auto body = engine.get_body_measurements(user, BodyKind::waist);
    REQUIRE_OK(body);
    CHECK_EQ(body.value().size(), 1u);
    CHECK_EQ(body.value()[0].value_mm, 800);
}

// SWA-4 identity: app.users is keyed by Google sub, stores email for display,
// and has no password or credential columns. Nutrition rows reference app.users.
TEST(postgres_users_are_keyed_by_google_sub_without_passwords) {
    if (skip_postgres()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string google_sub = "google-sub-118233445566";
    {
        auto engine = open_postgres(clock);
        reset_user(engine, google_sub);
        REQUIRE_OK(engine.log_meal(google_sub, meal_req("idli", macros(180, 6, 36, 2))));
    }

    CHECK_EQ(psql_query("SELECT COUNT(*) FROM information_schema.schemata WHERE schema_name IN ('app','food')"),
             "2");
    CHECK_EQ(psql_query(
                 "SELECT COUNT(*) FROM information_schema.columns "
                 "WHERE table_schema = 'app' AND table_name = 'users' AND column_name = 'email'"),
             "1");
    CHECK_EQ(psql_query(
                 "SELECT COUNT(*) FROM information_schema.columns "
                 "WHERE table_schema = 'app' AND table_name = 'users' AND column_name IN "
                 "('password','passwd','password_hash','credential','credentials','secret')"),
             "0");
    CHECK_EQ(psql_query(
                 "SELECT COUNT(*) FROM pg_constraint c "
                 "JOIN pg_class src ON src.oid = c.conrelid "
                 "JOIN pg_namespace n ON n.oid = src.relnamespace "
                 "JOIN pg_class dst ON dst.oid = c.confrelid "
                 "JOIN pg_namespace dn ON dn.oid = dst.relnamespace "
                 "WHERE c.contype = 'f' AND n.nspname = 'app' AND src.relname = 'meals' "
                 "AND dn.nspname = 'app' AND dst.relname = 'users'"),
             "1");
    CHECK_EQ(psql_query(
                 "SELECT COUNT(*) FROM pg_constraint c "
                 "JOIN pg_class dst ON dst.oid = c.confrelid "
                 "JOIN pg_namespace dn ON dn.oid = dst.relnamespace "
                 "WHERE c.contype = 'f' AND dn.nspname = 'auth' AND dst.relname = 'users'"),
             "0");

    auto engine = open_postgres(clock);
    auto today = engine.get_meals_today(google_sub);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    CHECK_EQ(today.value()[0].user_id, google_sub);
}

TEST(postgres_catalog_search_survives_reconnect) {
    if (skip_postgres()) return;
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
