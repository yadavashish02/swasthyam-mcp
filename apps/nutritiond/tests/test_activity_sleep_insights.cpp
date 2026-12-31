#include "harness.hpp"
#include "support.hpp"
#include "swasthyam/activity.hpp"
#include "swasthyam/insights.hpp"
#include "swasthyam/sleep.hpp"
#include "swasthyam/weight_trend.hpp"

using namespace swasthyam;

TEST(activity_credit_defaults_and_snapshots) {
    CHECK_EQ(activity_credit_pct(std::nullopt), 100);
    CHECK_EQ(activity_credit_pct(50), 50);
    CHECK_EQ(credited_kcal(400, 50), 200);
}

TEST(activity_credit_is_rounded_once) {
    ActivityEntry a;
    a.kcal = 333;
    a.credit_pct = 50;
    ActivityEntry b = a;
    auto totals = sum_activity({a, b});
    CHECK_EQ(totals.burned_kcal, 666);
    CHECK_EQ(totals.credited_kcal, 333);  // 333, not 166+166
}

TEST(activity_does_not_change_the_goal) {
    CHECK_EQ(net_intake_kcal(2200, 300), 1900);
    CHECK_EQ(deficit_vs_goal(2000, 1900), 100);
}

TEST(sleep_date_resolution) {
    CHECK_EQ(resolve_sleep_date("2026-03-15", std::nullopt, "Asia/Kolkata", "2026-03-16"),
             "2026-03-15");
    CHECK_EQ(resolve_sleep_date(std::nullopt, "2026-03-15T01:30:00Z", "Asia/Kolkata", "2026-03-16"),
             "2026-03-15");
    CHECK_EQ(resolve_sleep_date(std::nullopt, std::nullopt, "Asia/Kolkata", "2026-03-16"),
             "2026-03-16");
}

TEST(sleep_rejects_future_wake_and_impossible_span) {
    SleepInput in;
    in.asleep_minutes = 480;
    in.bed_time = "2026-03-14T18:30:00Z";
    in.wake_time = "2026-03-15T02:30:00Z";
    CHECK(!sleep_entry_error(in, "2026-03-15", "Asia/Kolkata", kNoonIstMs).has_value());

    in.wake_time = "2026-03-16T02:30:00Z";
    CHECK(sleep_entry_error(in, "2026-03-15", "Asia/Kolkata", kNoonIstMs).has_value());

    in.wake_time = "2026-03-14T18:00:00Z";
    CHECK(sleep_entry_error(in, "2026-03-15", "Asia/Kolkata", kNoonIstMs).has_value());
}

TEST(implied_wake_at_local_midnight_leaves_the_wake_date) {
    SleepInput in;
    in.asleep_minutes = 450;
    in.bed_time = "2026-03-15T11:00:00Z";  // 16:30 IST, wake lands at 00:00 IST next day
    const InstantMs after_midnight = kNoonIstMs + 12 * 3600 * 1000;
    CHECK(sleep_entry_error(in, "2026-03-15", "Asia/Kolkata", after_midnight).has_value());

    in.wake_time = "2026-03-15T18:30:00Z";
    CHECK(sleep_entry_error(in, "2026-03-15", "Asia/Kolkata", after_midnight).has_value());
}

TEST(sleep_rejects_an_impossible_calendar_date) {
    SleepInput in;
    in.asleep_minutes = 450;
    CHECK(sleep_entry_error(in, "2026-02-30", "Asia/Kolkata", kNoonIstMs).has_value());
    CHECK(sleep_entry_error(in, "2026-02-29", "Asia/Kolkata", kNoonIstMs).has_value());
    CHECK(!sleep_entry_error(in, "2026-03-15", "Asia/Kolkata", kNoonIstMs).has_value());
}

TEST(daily_buckets_follow_local_day_and_keep_empty_days) {
    Meal late;
    late.logged_at = "2026-03-14T20:00:00Z";  // 01:30 IST on the 15th
    late.nutrients = macros(500, 20, 40, 10);
    WaterEntry water;
    water.logged_at = "2026-03-15T04:00:00Z";
    water.amount_ml = 250;
    auto buckets =
        build_daily_buckets({late}, {water}, "2026-03-14", "2026-03-15", "Asia/Kolkata");
    CHECK_EQ(buckets.size(), 2u);
    CHECK_EQ(buckets[0].date, "2026-03-14");
    CHECK_EQ(buckets[0].meals.size(), 0u);
    CHECK_EQ(buckets[1].meals.size(), 1u);
    CHECK_EQ(buckets[1].water_ml, 250);
}

TEST(partial_nutrient_day_is_not_a_zero) {
    Meal m;
    m.nutrients = macros(500, 20, 40, 10);
    CHECK(!day_carries({m}, "fiber_g"));
    m.nutrients.fiber_g = 0;
    CHECK(day_carries({m}, "fiber_g"));
}

TEST(summary_averages_fiber_only_over_carrying_days) {
    DailyBucket a;
    a.date = "2026-03-14";
    a.meals.resize(1);
    a.totals = macros(2000, 80, 200, 50);
    a.totals.fiber_g = 30;
    a.carries_fiber = true;
    DailyBucket b;
    b.date = "2026-03-15";
    b.meals.resize(1);
    b.totals = macros(1800, 70, 180, 40);
    b.carries_fiber = false;
    auto summary = summarize({a, b});
    CHECK_EQ(summary.logged_days, 2);
    CHECK(summary.averages.fiber_g.has_value());
    CHECK_NEAR(*summary.averages.fiber_g, 30, 0.001);
}

TEST(activity_alone_does_not_make_a_logged_day) {
    DailyBucket empty;
    empty.date = "2026-03-15";
    auto summary = summarize({empty});
    CHECK_EQ(summary.logged_days, 0);
}

TEST(meal_patterns_always_list_the_base_four) {
    DailyBucket day;
    day.date = "2026-03-15";
    Meal m;
    m.meal_type = MealType::lunch;
    m.nutrients = macros(500, 20, 40, 10);
    day.meals.push_back(m);
    auto patterns = compute_meal_patterns({day});
    CHECK_EQ(patterns.size(), 4u);
    bool saw_lunch = false;
    for (const auto& p : patterns) {
        if (p.type == MealType::lunch) {
            saw_lunch = true;
            CHECK_EQ(p.days_present, 1);
        }
        if (p.type == MealType::breakfast) CHECK_EQ(p.days_present, 0);
    }
    CHECK(saw_lunch);
}

TEST(weight_trend_ewma_and_thin_rate) {
    std::vector<DailyWeight> days{{"2026-03-01", 80000}, {"2026-03-02", 79800}};
    auto series = trend_series(days);
    CHECK_EQ(series.size(), 2u);
    CHECK_NEAR(series[0].trend_g, 80000, 0.001);
    CHECK(series[1].trend_g < 80000);
    CHECK(series[1].trend_g > 79800);
    CHECK(!weekly_rate(series, "2026-03-02").has_value());
}
