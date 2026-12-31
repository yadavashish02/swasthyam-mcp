#include "harness.hpp"
#include "support.hpp"
#include "swasthyam/auth.hpp"

using namespace swasthyam;

TEST(internal_auth_requires_secret_and_user) {
    CHECK(authorize_internal("s3cret", "s3cret", "user-a"));
    CHECK(!authorize_internal("nope", "s3cret", "user-a"));
    CHECK(!authorize_internal("s3cret", "s3cret", ""));
    CHECK(!authorize_internal("", "s3cret", "user-a"));
}

TEST(new_profile_defaults_to_kolkata) {
    FrozenClock clock{kNoonIstMs};
    Engine engine = Engine::in_memory(clock);
    auto profile = engine.ensure_profile("user-a");
    REQUIRE_OK(profile);
    CHECK_EQ(profile.value().timezone, "Asia/Kolkata");
    CHECK(!profile.value().alcohol_tracking);
}

TEST(set_timezone_rejects_unknown_zone) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_ERR(engine.set_timezone("user-a", "Mars/Base"), ErrorCode::invalid_argument);
    auto ok = engine.set_timezone("user-a", "America/Los_Angeles");
    REQUIRE_OK(ok);
    CHECK_EQ(ok.value().timezone, "America/Los_Angeles");
    CHECK(ok.value().timezone_saved);
}

TEST(current_time_uses_profile_zone_and_injected_clock) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto now = engine.current_time("user-a");
    REQUIRE_OK(now);
    CHECK_EQ(now.value().timezone, "Asia/Kolkata");
    CHECK_EQ(now.value().local_date, "2026-03-15");
    CHECK_EQ(now.value().local_datetime, "2026-03-15 12:00:00");
}

TEST(weight_and_length_units_are_independent) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_OK(engine.set_weight_unit("user-a", WeightUnit::lb));
    REQUIRE_ERR(engine.log_body_measurement("user-a", BodyKind::waist, 80, std::nullopt, std::nullopt),
                ErrorCode::invalid_argument);
    REQUIRE_OK(engine.set_length_unit("user-a", LengthUnit::cm));
    auto row = engine.log_body_measurement("user-a", BodyKind::waist, 80, std::nullopt, std::nullopt);
    REQUIRE_OK(row);
    CHECK_EQ(row.value().value_mm, 800);
}
