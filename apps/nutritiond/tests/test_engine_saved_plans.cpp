#include "harness.hpp"
#include "support.hpp"

using namespace swasthyam;

TEST(saved_meal_name_is_unique_ignoring_case) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("poha", macros(300, 8, 50, 6));
    REQUIRE_OK(engine.save_meal("user-a", "Poha", req));
    REQUIRE_ERR(engine.save_meal("user-a", "poha", req), ErrorCode::conflict);
}

TEST(saved_meal_id_wins_over_a_later_name_that_copies_it) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto first = engine.save_meal("user-a", "Poha", meal_req("poha", macros(300, 8, 50, 6)));
    REQUIRE_OK(first);
    REQUIRE_ERR(engine.save_meal("user-a", first.value().id, meal_req("upma", macros(220, 6, 40, 4))),
                ErrorCode::conflict);
    auto second = engine.save_meal("user-a", "Upma", meal_req("upma", macros(220, 6, 40, 4)));
    REQUIRE_OK(second);
    auto logged = engine.log_saved_meal("user-a", first.value().id, 1, {}, {}, std::nullopt);
    REQUIRE_OK(logged);
    CHECK_EQ(logged.value().saved_meal_id.value_or(""), first.value().id);
    CHECK_NEAR(*logged.value().nutrients.calories, 300, 0.5);
}

TEST(log_saved_meal_copies_and_later_edits_do_not_rewrite_history) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("poha", macros(300, 8, 50, 6));
    auto saved = engine.save_meal("user-a", "Poha", req);
    REQUIRE_OK(saved);
    auto logged = engine.log_saved_meal("user-a", "Poha", 1, {}, {}, std::nullopt);
    REQUIRE_OK(logged);
    CHECK_NEAR(*logged.value().nutrients.calories, 300, 0.5);

    auto changed = meal_req("poha", macros(100, 2, 10, 1));
    REQUIRE_OK(engine.update_saved_meal("user-a", saved.value().id, "Poha", changed));
    auto still = engine.get_meal("user-a", logged.value().id);
    REQUIRE_OK(still);
    CHECK_NEAR(*still.value().nutrients.calories, 300, 0.5);
}

TEST(totals_only_saved_meal_refuses_servings_outside_the_limit) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_OK(engine.save_meal("user-a", "Poha", meal_req("poha", macros(300, 8, 50, 6))));

    REQUIRE_ERR(engine.log_saved_meal("user-a", "Poha", 0, {}, {}, std::nullopt),
                ErrorCode::invalid_argument);
    REQUIRE_ERR(engine.log_saved_meal("user-a", "Poha", 21, {}, {}, std::nullopt),
                ErrorCode::invalid_argument);

    auto logged = engine.log_saved_meal("user-a", "Poha", 20, {}, {}, std::nullopt);
    REQUIRE_OK(logged);
    CHECK_NEAR(*logged.value().nutrients.calories, 6000, 0.5);

    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
}

TEST(planned_meal_does_not_count_until_confirmed) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto plan = engine.plan_meal("user-a", "2026-03-16T13:00", meal_req("rajma", macros(500, 20, 70, 8)));
    REQUIRE_OK(plan);

    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 0u);

    auto summary = engine.get_nutrition_summary("user-a", "2026-03-15", "2026-03-16");
    REQUIRE_OK(summary);
    CHECK_EQ(summary.value().meal_count, 0);

    auto confirmed = engine.confirm_planned_meal("user-a", plan.value().id, std::nullopt);
    REQUIRE_OK(confirmed);
    auto after = engine.get_nutrition_summary("user-a", "2026-03-15", "2026-03-16");
    REQUIRE_OK(after);
    CHECK_EQ(after.value().meal_count, 1);
}

TEST(confirming_a_plan_twice_does_not_double_log) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto plan = engine.plan_meal("user-a", "2026-03-15T13:00", meal_req("rajma", macros(500, 20, 70, 8)));
    REQUIRE_OK(plan);
    REQUIRE_OK(engine.confirm_planned_meal("user-a", plan.value().id, std::nullopt));
    REQUIRE_ERR(engine.confirm_planned_meal("user-a", plan.value().id, std::nullopt),
                ErrorCode::not_found);
    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
}

TEST(plan_window_and_update_are_limited) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_ERR(engine.plan_meal("user-a", "2026-03-14", meal_req("old", macros(100, 1, 1, 1))),
                ErrorCode::invalid_argument);
    REQUIRE_ERR(engine.plan_meal("user-a", "2026-07-01", meal_req("far", macros(100, 1, 1, 1))),
                ErrorCode::invalid_argument);
    auto plan = engine.plan_meal("user-a", "2026-03-16", meal_req("idli", macros(200, 6, 40, 1)));
    REQUIRE_OK(plan);
    auto updated = engine.update_planned_meal("user-a", plan.value().id, std::nullopt, MealType::breakfast,
                                              std::string("idli sambar"), std::nullopt);
    REQUIRE_OK(updated);
    CHECK_EQ(updated.value().description, "idli sambar");
}
