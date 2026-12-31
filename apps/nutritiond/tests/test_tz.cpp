#include "harness.hpp"
#include "swasthyam/tz.hpp"

#include <atomic>
#include <string>
#include <thread>
#include <vector>

using namespace swasthyam;

TEST(tz_accepts_iana_and_rejects_junk) {
    CHECK(validate_tz("Asia/Kolkata"));
    CHECK(validate_tz("America/Los_Angeles"));
    CHECK(validate_tz("UTC"));
    CHECK(!validate_tz("Not/AZone"));
    CHECK(!validate_tz(""));
}

TEST(date_in_tz_uses_the_local_calendar_day) {
    // 07:00Z = 23:00 the previous day in LA, same day in UTC and Tokyo.
    CHECK_EQ(date_in_tz("2024-03-01T07:00:00Z", "America/Los_Angeles"), "2024-02-29");
    CHECK_EQ(date_in_tz("2024-03-01T07:00:00Z", "UTC"), "2024-03-01");
    CHECK_EQ(date_in_tz("2024-03-01T07:00:00Z", "Asia/Tokyo"), "2024-03-01");
    // 18:30Z is already the next calendar day in Kolkata.
    CHECK_EQ(date_in_tz("2024-02-29T18:30:00Z", "Asia/Kolkata"), "2024-03-01");
}

TEST(format_local_datetime_and_hour) {
    CHECK_EQ(format_local_datetime("2024-03-01T07:00:00Z", "America/Los_Angeles"),
             "2024-02-29 23:00:00");
    CHECK_EQ(format_local_datetime("2024-03-01T08:00:00Z", "America/Los_Angeles"),
             "2024-03-01 00:00:00");
    CHECK_EQ(hour_in_tz("2024-03-01T07:00:00Z", "America/Los_Angeles"), 23);
    CHECK_EQ(hour_in_tz("2024-03-01T08:00:00Z", "America/Los_Angeles"), 0);
}

TEST(weekday_is_the_users_weekday) {
    CHECK_EQ(weekday_in_tz("2024-03-01T23:30:00Z", "UTC"), "Friday");
    CHECK_EQ(weekday_in_tz("2024-03-01T23:30:00Z", "Asia/Tokyo"), "Saturday");
    CHECK_EQ(dow_in_tz("2024-03-01T12:00:00Z", "UTC"), 5);
}

TEST(zoned_day_start_handles_fractional_offset_and_dst) {
    CHECK_EQ(zoned_day_start_utc("2024-03-01", "Asia/Kolkata"), "2024-02-29T18:30:00Z");
    CHECK_EQ(zoned_day_start_utc("2024-03-01", "America/Los_Angeles"), "2024-03-01T08:00:00Z");
    CHECK_EQ(zoned_day_start_utc("2024-03-10", "America/Los_Angeles"), "2024-03-10T08:00:00Z");
    CHECK_EQ(zoned_day_start_utc("2024-03-11", "America/Los_Angeles"), "2024-03-11T07:00:00Z");
    CHECK_EQ(zoned_next_day_start_utc("2024-03-10", "America/Los_Angeles"), "2024-03-11T07:00:00Z");
}

TEST(zoned_day_start_handles_midnight_dst) {
    CHECK_EQ(zoned_day_start_utc("2025-10-05", "Australia/Lord_Howe"), "2025-10-04T13:30:00Z");
    CHECK_EQ(zoned_day_start_utc("2025-04-12", "Asia/Gaza"), "2025-04-11T22:00:00Z");
    auto cairo = zoned_wall_clock_to_utc(2023, 4, 28, 0, 0, 0, "Africa/Cairo");
    CHECK(cairo.gap);
    CHECK_EQ(cairo.instant_utc, "2023-04-27T22:00:00Z");
}

TEST(shift_local_date_crosses_month_and_leap_day) {
    CHECK_EQ(shift_local_date("2024-02-28", 1), "2024-02-29");
    CHECK_EQ(shift_local_date("2024-03-01", -1), "2024-02-29");
    CHECK_EQ(shift_local_date("2026-01-31", 1), "2026-02-01");
}

TEST(parse_logged_at_bare_date_is_local_noon) {
    auto parsed = parse_logged_at("2026-01-05", "Asia/Kolkata");
    CHECK(parsed.ok);
    CHECK(parsed.value.from_bare_date);
    CHECK(parsed.value.used_profile_timezone);
    CHECK_EQ(*parsed.value.local_date, "2026-01-05");
    CHECK_EQ(date_in_tz(parsed.value.instant_utc, "Asia/Kolkata"), "2026-01-05");
    CHECK_EQ(hour_in_tz(parsed.value.instant_utc, "Asia/Kolkata"), 12);
}

TEST(parse_logged_at_offsetless_local_time_uses_profile_zone) {
    auto parsed = parse_logged_at("2026-01-05T21:00", "Asia/Kolkata");
    CHECK(parsed.ok);
    CHECK(!parsed.value.from_bare_date);
    CHECK(parsed.value.used_profile_timezone);
    CHECK_EQ(format_local_datetime(parsed.value.instant_utc, "Asia/Kolkata"), "2026-01-05 21:00:00");
}

TEST(parse_logged_at_offset_is_absolute) {
    auto parsed = parse_logged_at("2026-01-05T21:00:00+05:30", "America/Los_Angeles");
    CHECK(parsed.ok);
    CHECK(!parsed.value.used_profile_timezone);
    CHECK(!parsed.value.local_date.has_value());
    CHECK_EQ(date_in_tz(parsed.value.instant_utc, "Asia/Kolkata"), "2026-01-05");
}

TEST(parse_logged_at_rejects_impossible_dates_and_junk) {
    CHECK(!parse_logged_at("2026-02-30", "UTC").ok);
    auto impossible_local = parse_logged_at("2026-02-30T12:00", "UTC");
    CHECK(!impossible_local.ok);
    CHECK_EQ(impossible_local.reason, LoggedAtFailure::bare_date_not_a_calendar_date);
    CHECK(!parse_logged_at("2026-13-01", "UTC").ok);
    CHECK(!parse_logged_at("yesterday", "UTC").ok);
    CHECK(!parse_logged_at(std::nullopt, "UTC").ok);
}

TEST(fall_back_hour_keeps_both_offsets) {
    auto wall = zoned_wall_clock_to_utc(2024, 11, 3, 1, 30, 0, "America/Los_Angeles");
    CHECK(!wall.gap);
    CHECK(wall.ambiguous);
    CHECK_EQ(wall.instant_utc, "2024-11-03T08:30:00Z");
    CHECK_EQ(format_local_datetime("2024-11-03T08:30:00Z", "America/Los_Angeles"),
             "2024-11-03 01:30:00");
    CHECK_EQ(format_local_datetime("2024-11-03T09:30:00Z", "America/Los_Angeles"),
             "2024-11-03 01:30:00");
}

TEST(parse_logged_at_rejects_a_local_time_in_a_dst_gap) {
    auto wall = zoned_wall_clock_to_utc(2024, 3, 10, 2, 30, 0, "America/Los_Angeles");
    CHECK(wall.gap);

    auto parsed = parse_logged_at("2024-03-10T02:30", "America/Los_Angeles");
    CHECK(!parsed.ok);
    CHECK_EQ(parsed.reason, LoggedAtFailure::local_time_does_not_exist);

    auto after_gap = parse_logged_at("2024-03-10T03:30", "America/Los_Angeles");
    CHECK(after_gap.ok);
    CHECK_EQ(format_local_datetime(after_gap.value.instant_utc, "America/Los_Angeles"),
             "2024-03-10 03:30:00");
}

TEST(concurrent_zone_lookups_return_the_same_local_day) {
    const char* zones[] = {"Asia/Kolkata",     "America/Los_Angeles", "UTC",
                           "Asia/Tokyo",       "Europe/London",       "Australia/Lord_Howe",
                           "Africa/Cairo",     "America/New_York"};
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < 100; ++i) {
                const char* tz = zones[(t + i) % 8];
                std::string day = date_in_tz("2024-03-01T07:00:00Z", tz);
                if (std::string(tz) == "America/Los_Angeles" && day != "2024-02-29") ++failures;
                if (std::string(tz) == "Asia/Kolkata" && day != "2024-03-01") ++failures;
                if (std::string(tz) == "UTC" && day != "2024-03-01") ++failures;
                if (std::string(tz) == "Asia/Tokyo" && day != "2024-03-01") ++failures;
            }
        });
    }
    for (auto& thread : threads) thread.join();
    CHECK_EQ(failures.load(), 0);
}

TEST(resolve_write_logged_at_future_rules) {
    // 2026-03-15 12:00 IST
    const InstantMs now = 1773556200000LL;
    auto ok = resolve_write_logged_at("2026-03-15T11:00", "Asia/Kolkata", now);
    CHECK_EQ(*ok.local_date, "2026-03-15");

    // Today's bare date is allowed in the morning because noon is only an anchor.
    auto morning_today = resolve_write_logged_at("2026-03-15", "Asia/Kolkata", now - 6 * 3600 * 1000);
    CHECK(morning_today.from_bare_date);

    CHECK_THROWS(resolve_write_logged_at("2026-03-16", "Asia/Kolkata", now));
    CHECK_THROWS(resolve_write_logged_at("2026-03-15T12:10", "Asia/Kolkata", now));
    CHECK_THROWS(resolve_write_logged_at("2026-03-15", "Asia/Kolkata", now, WriteTimeField::bed_time));
}

TEST(resolve_import_logged_at_allows_near_future_and_history) {
    const InstantMs now = 1773556200000LL;
    auto soon = resolve_import_logged_at("2026-03-16T12:00", "Asia/Kolkata", now);
    CHECK_EQ(*soon.local_date, "2026-03-16");
    CHECK_THROWS(resolve_import_logged_at("2026-03-18T12:00", "Asia/Kolkata", now));
}
