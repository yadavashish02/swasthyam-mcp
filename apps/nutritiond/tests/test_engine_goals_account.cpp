#include "harness.hpp"
#include "support.hpp"

using namespace swasthyam;

TEST(goals_progress_and_history_for_a_past_day) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    Goals g;
    g.daily_calories = 2000;
    g.daily_protein_g = 80;
    REQUIRE_OK(engine.set_nutrition_goals("user-a", g));

    auto req = meal_req("lunch", macros(500, 20, 40, 10));
    req.logged_at = "2026-03-14T08:00";
    REQUIRE_OK(engine.log_meal("user-a", req));

    Goals later = g;
    later.daily_calories = 1800;
    REQUIRE_OK(engine.set_nutrition_goals("user-a", later));

    auto past = engine.get_goal_progress("user-a", std::string("2026-03-14"));
    REQUIRE_OK(past);
    CHECK(past.value().goals.daily_calories.has_value());
    CHECK_NEAR(*past.value().goals.daily_calories, 2000, 0.001);

    auto today = engine.get_goal_progress("user-a", std::nullopt);
    REQUIRE_OK(today);
    CHECK_NEAR(*today.value().goals.daily_calories, 1800, 0.001);

    REQUIRE_OK(engine.set_timezone("user-a", "America/Los_Angeles"));
    auto past_after_zone = engine.get_goal_progress("user-a", std::string("2026-03-14"));
    REQUIRE_OK(past_after_zone);
    CHECK_NEAR(*past_after_zone.value().goals.daily_calories, 2000, 0.001);

    Goals rolled = g;
    rolled.daily_calories = 1600;
    REQUIRE_OK(engine.set_nutrition_goals("user-a", rolled));
    auto still_fifteenth = engine.get_goal_progress("user-a", std::string("2026-03-15"));
    REQUIRE_OK(still_fifteenth);
    CHECK_NEAR(*still_fifteenth.value().goals.daily_calories, 1800, 0.001);
    auto fourteenth = engine.get_goal_progress("user-a", std::string("2026-03-14"));
    REQUIRE_OK(fourteenth);
    CHECK_NEAR(*fourteenth.value().goals.daily_calories, 1600, 0.001);
}

TEST(activity_credit_is_reported_beside_the_unchanged_goal) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    Goals g;
    g.daily_calories = 2000;
    REQUIRE_OK(engine.set_nutrition_goals("user-a", g));
    REQUIRE_OK(engine.log_meal("user-a", meal_req("lunch", macros(2200, 80, 200, 70))));
    REQUIRE_OK(engine.log_active_calories("user-a", 400, std::nullopt, std::nullopt));
    auto progress = engine.get_goal_progress("user-a", std::nullopt);
    REQUIRE_OK(progress);
    CHECK_NEAR(*progress.value().goals.daily_calories, 2000, 0.001);
    CHECK(progress.value().credited_activity_kcal.has_value());
    CHECK_EQ(*progress.value().credited_activity_kcal, 400);
    CHECK_EQ(*progress.value().net_intake_kcal, 1800);
}

TEST(summary_and_trends_and_digest_and_patterns) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("lunch", macros(500, 20, 40, 10));
    req.meal_type = MealType::lunch;
    REQUIRE_OK(engine.log_meal("user-a", req));
    REQUIRE_OK(engine.log_water("user-a", 500, std::nullopt));

    auto summary = engine.get_nutrition_summary("user-a", "2026-03-15", "2026-03-15");
    REQUIRE_OK(summary);
    CHECK_EQ(summary.value().logged_days, 1);
    CHECK_NEAR(*summary.value().totals.calories, 500, 0.5);
    CHECK(!summary.value().totals.fiber_g.has_value());

    auto trends = engine.get_trends("user-a", 7);
    REQUIRE_OK(trends);
    CHECK(!trends.value().days.empty());

    auto digest = engine.get_digest("user-a", "today");
    REQUIRE_OK(digest);
    CHECK_EQ(digest.value().current.logged_days, 1);

    auto patterns = engine.get_meal_patterns("user-a", 7);
    REQUIRE_OK(patterns);
    CHECK(patterns.value().size() >= 4u);
}

TEST(import_keeps_identical_rows_and_replay_is_a_noop) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    ImportRow row;
    row.logged_at = "2026-03-10";
    row.description = "imported poha";
    row.nutrients = macros(300, 8, 50, 6);
    auto first = engine.bulk_import_meals("user-a", {row, row});
    REQUIRE_OK(first);
    CHECK_EQ(first.value().rows.size(), 2u);
    CHECK_EQ(first.value().rows[0].status, "inserted");
    CHECK_EQ(first.value().rows[1].status, "inserted");

    auto replay = engine.bulk_import_meals("user-a", {row, row});
    REQUIRE_OK(replay);
    CHECK_EQ(replay.value().rows[0].status, "deduplicated");
    CHECK_EQ(replay.value().rows[1].status, "deduplicated");

    auto day = engine.get_meals_by_date("user-a", "2026-03-10");
    REQUIRE_OK(day);
    CHECK_EQ(day.value().size(), 2u);
}

TEST(import_fingerprint_includes_meal_type_every_nutrient_and_full_precision) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    ImportRow row;
    row.logged_at = "2026-03-10";
    row.description = "imported poha";
    row.meal_type = MealType::lunch;
    row.nutrients = macros(300, 8, 50, 6);
    auto first = engine.bulk_import_meals("user-a", {row});
    REQUIRE_OK(first);
    CHECK_EQ(first.value().rows[0].status, "inserted");

    ImportRow with_fiber = row;
    with_fiber.nutrients.fiber_g = 4;
    auto fiber = engine.bulk_import_meals("user-a", {with_fiber});
    REQUIRE_OK(fiber);
    CHECK_EQ(fiber.value().rows[0].status, "inserted");

    ImportRow dinner = row;
    dinner.meal_type = MealType::dinner;
    auto typed = engine.bulk_import_meals("user-a", {dinner});
    REQUIRE_OK(typed);
    CHECK_EQ(typed.value().rows[0].status, "inserted");

    ImportRow precise = row;
    precise.nutrients.calories = 1234.56;
    auto first_precise = engine.bulk_import_meals("user-a", {precise});
    REQUIRE_OK(first_precise);
    CHECK_EQ(first_precise.value().rows[0].status, "inserted");

    precise.nutrients.calories = 1234.564;
    auto second_precise = engine.bulk_import_meals("user-a", {precise});
    REQUIRE_OK(second_precise);
    CHECK_EQ(second_precise.value().rows[0].status, "inserted");

    auto replay = engine.bulk_import_meals("user-a", {row});
    REQUIRE_OK(replay);
    CHECK_EQ(replay.value().rows[0].status, "deduplicated");

    auto day = engine.get_meals_by_date("user-a", "2026-03-10");
    REQUIRE_OK(day);
    CHECK_EQ(day.value().size(), 5u);
}

TEST(import_null_nutrient_is_not_zero_and_skips_added_sugar_gate) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    ImportRow row;
    row.logged_at = "2026-03-10T08:00";
    row.description = "sweet";
    row.nutrients = macros(200, 2, 40, 1);
    row.nutrients.sugar_g = 30;
    auto result = engine.bulk_import_meals("user-a", {row});
    REQUIRE_OK(result);
    CHECK_EQ(result.value().rows[0].status, "inserted");
    auto meal = engine.get_meal("user-a", *result.value().rows[0].meal_id);
    REQUIRE_OK(meal);
    CHECK(!meal.value().nutrients.added_sugar_g.has_value());
    CHECK(!meal.value().nutrients.fiber_g.has_value());
}

TEST(export_includes_alcohol_even_when_tracking_is_off) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("beer", macros(150, 1, 10, 0));
    req.totals.alcohol_g = 14;
    REQUIRE_OK(engine.log_meal("user-a", req));
    auto exported = engine.export_all_data("user-a");
    REQUIRE_OK(exported);
    CHECK_EQ(exported.value().meals.size(), 1u);
    CHECK(exported.value().meals[0].nutrients.alcohol_g.has_value());
    CHECK_NEAR(*exported.value().meals[0].nutrients.alcohol_g, 14, 0.001);
}

TEST(delete_account_removes_only_that_user) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto logged_a = engine.log_meal("user-a", meal_req("a", macros(100, 1, 1, 1)));
    REQUIRE_OK(logged_a);
    REQUIRE_OK(engine.log_meal("user-b", meal_req("b", macros(100, 1, 1, 1))));
    REQUIRE_OK(engine.delete_account("user-a"));
    REQUIRE_ERR(engine.get_profile("user-a"), ErrorCode::not_found);
    REQUIRE_ERR(engine.get_meal("user-a", logged_a.value().id), ErrorCode::not_found);
    auto remaining = engine.get_meals_today("user-a");
    CHECK(!remaining.ok() || remaining.value().empty());
    auto exported = engine.export_all_data("user-a");
    CHECK(!exported.ok() || exported.value().meals.empty());
    auto other = engine.get_meals_today("user-b");
    REQUIRE_OK(other);
    CHECK_EQ(other.value().size(), 1u);
}

TEST(import_row_cap) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    std::vector<ImportRow> rows(kMaxImportRows + 1);
    for (auto& row : rows) {
        row.description = "x";
        row.nutrients = macros(1, 0, 0, 0);
        row.logged_at = "2026-03-10";
    }
    REQUIRE_ERR(engine.bulk_import_meals("user-a", rows), ErrorCode::invalid_argument);
}
