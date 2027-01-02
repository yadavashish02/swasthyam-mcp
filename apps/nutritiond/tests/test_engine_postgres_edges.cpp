#include "harness.hpp"
#include "support.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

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
