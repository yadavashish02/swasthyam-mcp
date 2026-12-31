#include "harness.hpp"
#include "support.hpp"

using namespace swasthyam;

TEST(water_log_read_delete_and_bounds) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_ERR(engine.log_water("user-a", 0, std::nullopt), ErrorCode::invalid_argument);
    REQUIRE_ERR(engine.log_water("user-a", kMaxWaterMl + 1, std::nullopt), ErrorCode::invalid_argument);
    auto row = engine.log_water("user-a", 250, std::nullopt);
    REQUIRE_OK(row);
    auto today = engine.get_water_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    CHECK_EQ(today.value()[0].amount_ml, 250);
    REQUIRE_OK(engine.delete_water("user-a", row.value().id));
    auto empty = engine.get_water_today("user-a");
    REQUIRE_OK(empty);
    CHECK_EQ(empty.value().size(), 0u);
}

TEST(weight_requires_a_unit_and_stores_grams) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_ERR(engine.log_weight("user-a", 75.5, std::nullopt, std::nullopt),
                ErrorCode::invalid_argument);
    auto row = engine.log_weight("user-a", 75.5, WeightUnit::kg, std::nullopt);
    REQUIRE_OK(row);
    CHECK_EQ(row.value().weight_g, 75500);
    REQUIRE_ERR(engine.log_weight("user-a", 10, WeightUnit::kg, std::nullopt),
                ErrorCode::invalid_argument);
}

TEST(unrealistic_weight_and_body_length_are_refused) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);

    REQUIRE_ERR(engine.log_weight("user-a", 600, WeightUnit::kg, std::nullopt),
                ErrorCode::invalid_argument);
    REQUIRE_ERR(engine.log_weight("user-a", 536870992, WeightUnit::kg, std::nullopt),
                ErrorCode::invalid_argument);
    auto weights = engine.get_weight_today("user-a");
    REQUIRE_OK(weights);
    CHECK_EQ(weights.value().size(), 0u);

    auto stored = engine.log_weight("user-a", 75.5, WeightUnit::kg, std::nullopt);
    REQUIRE_OK(stored);
    REQUIRE_ERR(engine.update_weight("user-a", stored.value().id, 536870992, WeightUnit::kg),
                ErrorCode::invalid_argument);
    auto after = engine.get_weight_today("user-a");
    REQUIRE_OK(after);
    CHECK_EQ(after.value().size(), 1u);
    CHECK_EQ(after.value()[0].weight_g, 75500);

    REQUIRE_OK(engine.set_length_unit("user-a", LengthUnit::cm));
    REQUIRE_ERR(engine.log_body_measurement("user-a", BodyKind::waist, 400, LengthUnit::cm, std::nullopt),
                ErrorCode::invalid_argument);
    REQUIRE_ERR(engine.log_body_measurement("user-a", BodyKind::waist, 2147483728, LengthUnit::cm,
                                            std::nullopt),
                ErrorCode::invalid_argument);
    auto bodies = engine.get_body_measurements("user-a", BodyKind::waist);
    REQUIRE_OK(bodies);
    CHECK_EQ(bodies.value().size(), 0u);

    auto waist = engine.log_body_measurement("user-a", BodyKind::waist, 80, LengthUnit::cm, std::nullopt);
    REQUIRE_OK(waist);
    REQUIRE_ERR(engine.update_body_measurement("user-a", waist.value().id, 2147483728, LengthUnit::cm),
                ErrorCode::invalid_argument);
    auto kept = engine.get_body_measurements("user-a", BodyKind::waist);
    REQUIRE_OK(kept);
    CHECK_EQ(kept.value().size(), 1u);
    CHECK_EQ(kept.value()[0].value_mm, 800);
}

TEST(weight_retry_dedupes) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto a = engine.log_weight("user-a", 75.5, WeightUnit::kg, std::string("2026-03-15T08:00"));
    REQUIRE_OK(a);
    auto b = engine.log_weight("user-a", 75.5, WeightUnit::kg, std::string("2026-03-15T08:00"));
    REQUIRE_OK(b);
    CHECK_EQ(a.value().id, b.value().id);
}

TEST(sleep_one_entry_per_wake_date) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    SleepInput in;
    in.date = "2026-03-15";
    in.asleep_minutes = 450;
    auto first = engine.log_sleep("user-a", in);
    REQUIRE_OK(first);
    auto again = engine.log_sleep("user-a", in);
    REQUIRE_OK(again);
    CHECK_EQ(first.value().id, again.value().id);

    in.asleep_minutes = 400;
    REQUIRE_ERR(engine.log_sleep("user-a", in), ErrorCode::conflict);
}

TEST(log_sleep_refuses_an_impossible_calendar_date) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    SleepInput in;
    in.date = "2026-02-30";
    in.asleep_minutes = 450;
    REQUIRE_ERR(engine.log_sleep("user-a", in), ErrorCode::invalid_argument);
    auto rows = engine.get_sleep("user-a", "2026-02-01", "2026-03-15");
    REQUIRE_OK(rows);
    CHECK_EQ(rows.value().size(), 0u);
}

TEST(sleep_date_does_not_move_when_timezone_changes) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    SleepInput in;
    in.date = "2026-03-15";
    in.asleep_minutes = 450;
    auto logged = engine.log_sleep("user-a", in);
    REQUIRE_OK(logged);
    REQUIRE_OK(engine.set_timezone("user-a", "America/Los_Angeles"));
    auto rows = engine.get_sleep("user-a", "2026-03-15", "2026-03-15");
    REQUIRE_OK(rows);
    CHECK_EQ(rows.value().size(), 1u);
    CHECK_EQ(rows.value()[0].sleep_date, "2026-03-15");
}

TEST(activity_credit_snapshot_survives_preference_change) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_OK(engine.set_activity_credit("user-a", 50));
    auto first = engine.log_active_calories("user-a", 400, std::nullopt, std::nullopt);
    REQUIRE_OK(first);
    CHECK_EQ(first.value().credit_pct, 50);
    REQUIRE_OK(engine.set_activity_credit("user-a", 100));
    auto rows = engine.get_active_calories("user-a", "2026-03-15");
    REQUIRE_OK(rows);
    CHECK_EQ(rows.value()[0].credit_pct, 50);
}

TEST(activity_retry_ignores_credit_share) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto first = engine.log_active_calories("user-a", 300, std::string("run"),
                                            std::string("2026-03-15T07:00"));
    REQUIRE_OK(first);
    REQUIRE_OK(engine.set_activity_credit("user-a", 40));
    auto retry = engine.log_active_calories("user-a", 300, std::string("run"),
                                            std::string("2026-03-15T07:00"));
    REQUIRE_OK(retry);
    CHECK_EQ(first.value().id, retry.value().id);
}
