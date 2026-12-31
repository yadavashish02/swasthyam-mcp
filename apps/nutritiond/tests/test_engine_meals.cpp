#include "harness.hpp"
#include "support.hpp"

using namespace swasthyam;

TEST(log_meal_stores_totals_and_reads_them_back_on_the_local_day) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto logged = engine.log_meal("user-a", meal_req("dal chawal", macros(650, 22, 90, 12)));
    REQUIRE_OK(logged);
    CHECK_EQ(logged.value().user_id, "user-a");
    CHECK_NEAR(*logged.value().nutrients.calories, 650, 0.5);

    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
    CHECK_EQ(today.value()[0].description, "dal chawal");
}

TEST(late_utc_meal_belongs_to_the_kolkata_day) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("late snack", macros(200, 5, 20, 8));
    req.logged_at = "2026-03-14T20:00:00Z";  // 01:30 IST on the 15th
    REQUIRE_OK(engine.log_meal("user-a", req));
    auto day14 = engine.get_meals_by_date("user-a", "2026-03-14");
    auto day15 = engine.get_meals_by_date("user-a", "2026-03-15");
    REQUIRE_OK(day14);
    REQUIRE_OK(day15);
    CHECK_EQ(day14.value().size(), 0u);
    CHECK_EQ(day15.value().size(), 1u);
}

TEST(items_sum_into_canonical_totals_and_refuse_caller_totals) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("thali", macros(1, 1, 1, 1));
    req.items = {item("roti", 120, 4, 22, 2), item("dal", 180, 10, 20, 4)};
    REQUIRE_ERR(engine.log_meal("user-a", req), ErrorCode::invalid_argument);

    req.totals = {};
    auto logged = engine.log_meal("user-a", req);
    REQUIRE_OK(logged);
    CHECK_EQ(logged.value().items.size(), 2u);
    CHECK_NEAR(*logged.value().nutrients.calories, 300, 0.5);
}

TEST(missing_optional_nutrient_stays_missing) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto logged = engine.log_meal("user-a", meal_req("plain rice", macros(200, 4, 44, 0.4)));
    REQUIRE_OK(logged);
    CHECK(!logged.value().nutrients.fiber_g.has_value());
    CHECK(!logged.value().nutrients.sodium_mg.has_value());
}

TEST(users_cannot_read_or_delete_each_others_meals) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto logged = engine.log_meal("user-a", meal_req("private", macros(100, 1, 1, 1)));
    REQUIRE_OK(logged);
    REQUIRE_ERR(engine.get_meal("user-b", logged.value().id), ErrorCode::not_found);
    REQUIRE_ERR(engine.delete_meal("user-b", logged.value().id), ErrorCode::not_found);
    auto still = engine.get_meal("user-a", logged.value().id);
    REQUIRE_OK(still);
}

TEST(idempotent_retry_does_not_double_log) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("poha", macros(300, 8, 50, 6));
    req.logged_at = "2026-03-15T09:00";
    req.idempotency_key = "client-1";
    auto first = engine.log_meal("user-a", req);
    auto second = engine.log_meal("user-a", req);
    REQUIRE_OK(first);
    REQUIRE_OK(second);
    CHECK_EQ(first.value().id, second.value().id);
    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 1u);
}

TEST(update_and_delete_meal) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto logged = engine.log_meal("user-a", meal_req("old", macros(100, 1, 1, 1)));
    REQUIRE_OK(logged);
    UpdateMealRequest upd;
    upd.meal_id = logged.value().id;
    upd.description = "new";
    auto updated = engine.update_meal("user-a", upd);
    REQUIRE_OK(updated);
    CHECK_EQ(updated.value().description, "new");
    REQUIRE_OK(engine.delete_meal("user-a", logged.value().id));
    REQUIRE_ERR(engine.get_meal("user-a", logged.value().id), ErrorCode::not_found);
}

TEST(totals_only_update_is_refused_when_meal_has_items) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("thali", {});
    req.items = {item("roti", 120, 4, 22, 2)};
    auto logged = engine.log_meal("user-a", req);
    REQUIRE_OK(logged);
    UpdateMealRequest upd;
    upd.meal_id = logged.value().id;
    upd.totals = macros(999, 1, 1, 1);
    REQUIRE_ERR(engine.update_meal("user-a", upd), ErrorCode::invalid_argument);
}

TEST(refused_update_leaves_the_stored_meal_unchanged) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("thali", {});
    req.items = {item("roti", 120, 4, 22, 2)};
    req.logged_at = "2026-03-15T12:00";
    auto logged = engine.log_meal("user-a", req);
    REQUIRE_OK(logged);

    UpdateMealRequest totals_refusal;
    totals_refusal.meal_id = logged.value().id;
    totals_refusal.description = "changed";
    totals_refusal.logged_at = "2026-03-15T09:00";
    totals_refusal.notes = "moved";
    totals_refusal.totals = macros(999, 1, 1, 1);
    REQUIRE_ERR(engine.update_meal("user-a", totals_refusal), ErrorCode::invalid_argument);

    auto after_totals = engine.get_meal("user-a", logged.value().id);
    REQUIRE_OK(after_totals);
    CHECK_EQ(after_totals.value().description, "thali");
    CHECK_EQ(after_totals.value().logged_at, logged.value().logged_at);
    CHECK(!after_totals.value().notes.has_value());

    auto bad_item = item("dal", 180, 10, 20, 4);
    bad_item.nutrients.fat_g.reset();
    UpdateMealRequest items_refusal;
    items_refusal.meal_id = logged.value().id;
    items_refusal.description = "also changed";
    items_refusal.items = std::vector<MealItemInput>{bad_item};
    REQUIRE_ERR(engine.update_meal("user-a", items_refusal), ErrorCode::invalid_argument);

    auto after_items = engine.get_meal("user-a", logged.value().id);
    REQUIRE_OK(after_items);
    CHECK_EQ(after_items.value().description, "thali");
    CHECK_EQ(after_items.value().items.size(), 1u);
    CHECK_EQ(after_items.value().items[0].name, "roti");
}

TEST(empty_idempotency_key_does_not_replay_an_unkeyed_meal) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto first = engine.log_meal("user-a", meal_req("poha", macros(300, 8, 50, 6)));
    REQUIRE_OK(first);

    auto second_req = meal_req("upma", macros(280, 7, 45, 5));
    second_req.idempotency_key = "";
    auto second = engine.log_meal("user-a", second_req);
    REQUIRE_OK(second);
    CHECK(first.value().id != second.value().id);
    CHECK_EQ(second.value().description, "upma");

    auto today = engine.get_meals_today("user-a");
    REQUIRE_OK(today);
    CHECK_EQ(today.value().size(), 2u);
}

TEST(search_meals_matches_description_and_item_names) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("dinner", {});
    req.items = {item("palak paneer", 250, 12, 10, 16)};
    REQUIRE_OK(engine.log_meal("user-a", req));
    auto hits = engine.search_meals("user-a", "palak");
    REQUIRE_OK(hits);
    CHECK_EQ(hits.value().size(), 1u);
    auto other = engine.search_meals("user-b", "palak");
    REQUIRE_OK(other);
    CHECK_EQ(other.value().size(), 0u);
}

TEST(meal_range_cap) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_ERR(engine.get_meals_by_date_range("user-a", "2026-01-01", "2026-02-15"),
                ErrorCode::invalid_argument);
    REQUIRE_OK(engine.get_meals_by_date_range("user-a", "2026-03-01", "2026-03-15"));
}

TEST(future_manual_meal_is_refused) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    auto req = meal_req("tomorrow", macros(100, 1, 1, 1));
    req.logged_at = "2026-03-16";
    REQUIRE_ERR(engine.log_meal("user-a", req), ErrorCode::invalid_argument);
}

TEST(dst_gap_manual_meal_is_refused) {
    FrozenClock clock{kNoonIstMs};
    auto engine = make_engine(clock);
    REQUIRE_OK(engine.set_timezone("user-a", "America/Los_Angeles"));
    auto req = meal_req("gap snack", macros(100, 1, 1, 1));
    req.logged_at = "2024-03-10T02:30";
    REQUIRE_ERR(engine.log_meal("user-a", req), ErrorCode::invalid_argument);
    auto day = engine.get_meals_by_date("user-a", "2024-03-10");
    REQUIRE_OK(day);
    CHECK_EQ(day.value().size(), 0u);
}
