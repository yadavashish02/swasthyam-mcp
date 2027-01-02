#include "harness.hpp"
#include "support.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <string>
#include <thread>
#include <unistd.h>

using namespace swasthyam;

// Extra Postgres checks for reconnect, concurrent idempotency, and libpq PG*
// settings. The merged harness in test_engine_postgres.cpp stays the contract.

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
        throw CheckFail{__FILE__, __LINE__, "could not start psql"};
    }
    while (fgets(buf.data(), static_cast<int>(buf.size()), pipe)) out += buf.data();
    int status = pclose(pipe);
    if (status != 0) {
        throw CheckFail{__FILE__, __LINE__, "psql failed: " + out};
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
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

std::string sleep_trigger_count() {
    return psql_query("SELECT COUNT(*) FROM pg_trigger WHERE tgname = 'pg_test_sleep_meal'");
}

struct SleepMealTriggerGuard {
    SleepMealTriggerGuard() {
        psql_query(
            "CREATE OR REPLACE FUNCTION app.pg_test_sleep_meal() RETURNS trigger AS $$ "
            "BEGIN PERFORM pg_sleep(2); RETURN NEW; END; $$ LANGUAGE plpgsql");
        psql_query("DROP TRIGGER IF EXISTS pg_test_sleep_meal ON app.meals");
        psql_query(
            "CREATE TRIGGER pg_test_sleep_meal BEFORE INSERT ON app.meals "
            "FOR EACH ROW EXECUTE PROCEDURE app.pg_test_sleep_meal()");
    }
    ~SleepMealTriggerGuard() {
        try {
            psql_query("DROP TRIGGER IF EXISTS pg_test_sleep_meal ON app.meals");
            psql_query("DROP FUNCTION IF EXISTS app.pg_test_sleep_meal()");
        } catch (...) {
        }
    }
    SleepMealTriggerGuard(const SleepMealTriggerGuard&) = delete;
    SleepMealTriggerGuard& operator=(const SleepMealTriggerGuard&) = delete;
};

std::string pgbouncer_bin() {
    if (std::FILE* pipe = popen("command -v pgbouncer || true", "r")) {
        std::array<char, 256> buf{};
        std::string out;
        if (fgets(buf.data(), static_cast<int>(buf.size()), pipe)) out += buf.data();
        pclose(pipe);
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        if (!out.empty()) return out;
    }
    if (access("/usr/sbin/pgbouncer", X_OK) == 0) return "/usr/sbin/pgbouncer";
    return {};
}

}  // namespace

TEST(postgres_engine_reconnects_after_backend_drop) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-drop-user";
    auto engine = open_postgres(clock);
    engine.delete_account(user);
    REQUIRE_OK(engine.ensure_profile(user));
    REQUIRE_OK(engine.log_meal(user, meal_req("before drop", macros(210, 8, 30, 4))));

    psql_query(
        "SELECT pg_terminate_backend(pid) FROM pg_stat_activity "
        "WHERE datname = current_database() AND pid <> pg_backend_pid() "
        "AND usename = current_user");

    auto today = engine.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    CHECK_EQ(today.value()[0].description, "before drop");
    REQUIRE_OK(engine.log_meal(user, meal_req("after drop", macros(180, 6, 20, 5))));
    auto again = engine.get_meals_today(user);
    REQUIRE_OK(again);
    CHECK_EQ(again.value().size(), 2u);
}

TEST(postgres_two_engines_share_idempotent_meal_retry) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-two-engine-user";
    auto first = open_postgres(clock);
    first.delete_account(user);
    REQUIRE_OK(first.ensure_profile(user));
    auto req = meal_req("shared retry", macros(320, 11, 40, 9));
    req.idempotency_key = "shared-1";
    auto logged = first.log_meal(user, req);
    REQUIRE_OK(logged);

    auto second = open_postgres(clock);
    auto retry = second.log_meal(user, req);
    REQUIRE_OK(retry);
    CHECK_EQ(retry.value().id, logged.value().id);
    auto today = second.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
}

TEST(postgres_from_env_accepts_libpq_pg_settings) {
    std::string url = env_or_empty("DATABASE_URL");
    if (url.empty()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-libpq-env-user";
    {
        auto engine = Engine::postgres(clock, url);
        engine.delete_account(user);
        REQUIRE_OK(engine.ensure_profile(user));
        REQUIRE_OK(engine.log_meal(user, meal_req("pg env meal", macros(150, 5, 18, 3))));
    }

    // postgres://user:pass@host:port/db
    std::string rest = url;
    auto scheme = rest.find("://");
    if (scheme != std::string::npos) rest = rest.substr(scheme + 3);
    std::string userinfo;
    auto at = rest.find('@');
    if (at != std::string::npos) {
        userinfo = rest.substr(0, at);
        rest = rest.substr(at + 1);
    }
    std::string hostport = rest;
    std::string dbname;
    auto slash = rest.find('/');
    if (slash != std::string::npos) {
        hostport = rest.substr(0, slash);
        dbname = rest.substr(slash + 1);
        auto q = dbname.find('?');
        if (q != std::string::npos) dbname.resize(q);
    }
    std::string host = hostport;
    std::string port = "5432";
    auto colon = hostport.rfind(':');
    if (colon != std::string::npos) {
        host = hostport.substr(0, colon);
        port = hostport.substr(colon + 1);
    }
    std::string pguser = userinfo;
    std::string pgpass;
    auto colon_user = userinfo.find(':');
    if (colon_user != std::string::npos) {
        pguser = userinfo.substr(0, colon_user);
        pgpass = userinfo.substr(colon_user + 1);
    }
    setenv("PGHOST", host.c_str(), 1);
    setenv("PGPORT", port.c_str(), 1);
    setenv("PGDATABASE", dbname.c_str(), 1);
    setenv("PGUSER", pguser.c_str(), 1);
    setenv("PGPASSWORD", pgpass.c_str(), 1);
    unsetenv("DATABASE_URL");
    auto engine = Engine::postgres_from_env(clock);
    auto today = engine.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    CHECK_EQ(today.value()[0].description, "pg env meal");
    setenv("DATABASE_URL", url.c_str(), 1);
}

TEST(postgres_failed_write_does_not_leave_a_partial_meal) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-partial-user";
    auto engine = open_postgres(clock);
    engine.delete_account(user);
    REQUIRE_OK(engine.ensure_profile(user));
    LogMealRequest bad;
    bad.description = "missing macros";
    REQUIRE_ERR(engine.log_meal(user, bad), ErrorCode::invalid_argument);
    auto today = engine.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 0u);

    auto engine2 = open_postgres(clock);
    auto persisted = engine2.get_meals_today(user);
    REQUIRE_OK(persisted);
    CHECK_EQ(persisted.value().size(), 0u);
}

TEST(postgres_delete_account_does_not_rewrite_a_stale_catalog) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    auto keeper = open_postgres(clock);
    reset_user(keeper, "pg-del-a");
    reset_user(keeper, "pg-del-b");

    CatalogFood shared = food("ifct-rice-del", FoodSource::ifct, "Rice", {"chawal"}, macros(130, 2.7, 28, 0.3));
    CatalogFood food_a = food("user-a-dal", FoodSource::user, "A dal", {"dal-a"}, macros(110, 7, 16, 1));
    food_a.owner_id = "pg-del-a";
    CatalogFood food_b = food("user-b-dal", FoodSource::user, "B dal", {"dal-b"}, macros(112, 7, 16, 1));
    food_b.owner_id = "pg-del-b";
    REQUIRE_OK(keeper.seed_catalog({shared, food_a, food_b}));

    auto stale = open_postgres(clock);
    auto loaded = stale.search_foods("pg-del-a", "dal-a", std::nullopt);
    REQUIRE_OK(loaded);
    CHECK(!loaded.value().empty());

    REQUIRE_OK(keeper.delete_account("pg-del-b"));
    REQUIRE_OK(stale.delete_account("pg-del-a"));

    CHECK_EQ(psql_query("SELECT COUNT(*) FROM food.catalog WHERE id = 'user-b-dal'"), "0");
    CHECK_EQ(psql_query("SELECT COUNT(*) FROM food.catalog WHERE id = 'user-a-dal'"), "0");
    CHECK_EQ(psql_query("SELECT COUNT(*) FROM food.catalog WHERE id = 'ifct-rice-del'"), "1");
    CHECK_EQ(psql_query("SELECT COUNT(*) FROM app.users WHERE id = 'pg-del-b'"), "0");
    CHECK_EQ(psql_query("SELECT COUNT(*) FROM app.users WHERE id = 'pg-del-a'"), "0");
}

TEST(postgres_reconnect_during_locked_write_does_not_retry_unlocked) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-lock-drop-user";
    auto engine = open_postgres(clock);
    engine.delete_account(user);
    REQUIRE_OK(engine.ensure_profile(user));

    {
        SleepMealTriggerGuard guard;
        std::string error;
        std::thread worker([&] {
            try {
                auto logged = engine.log_meal(user, meal_req("during drop", macros(210, 8, 30, 4)));
                if (!logged.ok()) error = logged.error().message();
            } catch (const std::exception& ex) {
                error = ex.what();
            }
        });

        bool saw_sleep = false;
        for (int i = 0; i < 40; ++i) {
            std::string sleeping = psql_query(
                "SELECT COUNT(*) FROM pg_stat_activity WHERE query ILIKE '%pg_sleep%' "
                "OR query ILIKE '%INSERT INTO app.meals%'");
            if (sleeping != "0") {
                saw_sleep = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (saw_sleep) {
            psql_query(
                "SELECT pg_terminate_backend(pid) FROM pg_stat_activity "
                "WHERE datname = current_database() AND pid <> pg_backend_pid() "
                "AND usename = current_user");
        }
        worker.join();
        CHECK(saw_sleep);
        CHECK(!error.empty());
    }
    CHECK_EQ(sleep_trigger_count(), "0");

    auto recovered = open_postgres(clock);
    auto today = recovered.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK(today.value().size() <= 1u);
    REQUIRE_OK(recovered.log_meal(user, meal_req("after drop", macros(180, 6, 20, 5))));
    auto again = recovered.get_meals_today(user);
    REQUIRE_OK(again);
    CHECK(again.value().size() >= 1u);
    CHECK(again.value().size() <= 2u);
}

TEST(postgres_sleep_trigger_is_dropped_after_a_failed_check) {
    if (!postgres_configured()) return;
    try {
        SleepMealTriggerGuard guard;
        CHECK_EQ(sleep_trigger_count(), "1");
        throw CheckFail{__FILE__, __LINE__, "forced failure while the sleep trigger is installed"};
    } catch (const CheckFail& fail) {
        CHECK(fail.message.find("forced failure") != std::string::npos);
    }
    CHECK_EQ(sleep_trigger_count(), "0");
}

TEST(postgres_transaction_pooler_overlapping_writes_keep_both_meals) {
    if (!postgres_configured()) return;
    std::string bin = pgbouncer_bin();
    if (bin.empty()) {
        throw CheckFail{__FILE__, __LINE__, "pgbouncer is required to prove transaction-mode locking"};
    }
    std::string url = env_or_empty("DATABASE_URL");
    if (url.empty()) {
        throw CheckFail{__FILE__, __LINE__, "DATABASE_URL is required for the pooler test"};
    }

    const std::string dir = "/tmp/swasthyam-pgbouncer-test";
    std::system(("mkdir -p " + dir).c_str());
    {
        std::ofstream userlist(dir + "/userlist.txt");
        userlist << "\"swasthyam\" \"swasthyam\"\n";
        std::ofstream ini(dir + "/pgbouncer.ini");
        ini << "[databases]\n"
            << "swasthyam = host=127.0.0.1 port=5432 dbname=swasthyam\n\n"
            << "[pgbouncer]\n"
            << "listen_addr = 127.0.0.1\n"
            << "listen_port = 6433\n"
            << "auth_type = plain\n"
            << "auth_file = " << dir << "/userlist.txt\n"
            << "pool_mode = transaction\n"
            << "max_prepared_statements = 100\n"
            << "ignore_startup_parameters = extra_float_digits\n"
            << "pidfile = " << dir << "/pgbouncer.pid\n"
            << "logfile = " << dir << "/pgbouncer.log\n";
    }
    std::system(("pkill -f 'pgbouncer " + dir + "/pgbouncer.ini' || true").c_str());
    int started = std::system((bin + " -d " + dir + "/pgbouncer.ini").c_str());
    CHECK_EQ(started, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    struct StopPooler {
        std::string dir;
        ~StopPooler() {
            std::system(("pkill -f 'pgbouncer " + dir + "/pgbouncer.ini' || true").c_str());
        }
    } stop{dir};

    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-pooler-user";
    const std::string pool_url = "postgresql://swasthyam:swasthyam@127.0.0.1:6433/swasthyam";
    {
        auto setup = Engine::postgres(clock, url);
        reset_user(setup, user);
    }

    auto first = Engine::postgres(clock, pool_url);
    auto second = Engine::postgres(clock, pool_url);
    std::atomic<int> ready{0};
    std::string err_a;
    std::string err_b;
    std::thread a([&] {
        ready.fetch_add(1);
        while (ready.load() < 2) std::this_thread::yield();
        auto logged = first.log_meal(user, meal_req("pooler meal a", macros(210, 8, 30, 4)));
        if (!logged.ok()) err_a = logged.error().message();
    });
    std::thread b([&] {
        ready.fetch_add(1);
        while (ready.load() < 2) std::this_thread::yield();
        auto logged = second.log_meal(user, meal_req("pooler meal b", macros(180, 6, 20, 5)));
        if (!logged.ok()) err_b = logged.error().message();
    });
    a.join();
    b.join();
    CHECK(err_a.empty());
    CHECK(err_b.empty());

    auto reader = Engine::postgres(clock, pool_url);
    auto today = reader.get_meals_today(user);
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 2u);
}

TEST(postgres_kolkata_session_keeps_utc_meal_instant_on_read) {
    if (!postgres_configured()) return;
    FrozenClock clock{kNoonIstMs};
    const std::string user = "pg-tz-user";
    psql_query("ALTER ROLE CURRENT_USER SET timezone TO 'Asia/Kolkata'");
    try {
        auto engine = open_postgres(clock);
        engine.delete_account(user);
        REQUIRE_OK(engine.ensure_profile(user));
        REQUIRE_OK(engine.set_timezone(user, "Asia/Kolkata"));
        LogMealRequest req = meal_req("late snack", macros(400, 12, 50, 10));
        req.logged_at = "2026-03-15T01:30:00+05:30";  // 2026-03-14T20:00:00Z
        auto logged = engine.log_meal(user, req);
        REQUIRE_OK(logged);
        CHECK_EQ(logged.value().logged_at, "2026-03-14T20:00:00Z");

        std::string stored_before =
            psql_query("SELECT to_char(logged_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') "
                       "FROM app.meals WHERE user_id = 'pg-tz-user'");
        CHECK_EQ(stored_before, "2026-03-14T20:00:00Z");

        auto today = engine.get_meals_today(user);
        REQUIRE_OK(today);
        CHECK_EQ(today.value().size(), 1u);
        CHECK_EQ(today.value()[0].logged_at, "2026-03-14T20:00:00Z");

        std::string stored_after =
            psql_query("SELECT to_char(logged_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') "
                       "FROM app.meals WHERE user_id = 'pg-tz-user'");
        CHECK_EQ(stored_after, stored_before);

        auto previous_day = engine.get_meals_by_date(user, "2026-03-14");
        REQUIRE_OK(previous_day);
        CHECK_EQ(previous_day.value().size(), 0u);
    } catch (...) {
        psql_query("ALTER ROLE CURRENT_USER RESET timezone");
        throw;
    }
    psql_query("ALTER ROLE CURRENT_USER RESET timezone");
}
