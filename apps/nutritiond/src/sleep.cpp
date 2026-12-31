#include "swasthyam/sleep.hpp"

#include "internal.hpp"
#include "swasthyam/tz.hpp"

namespace swasthyam {
namespace {

constexpr int kSpanMaxMinutes = 24 * 60;

std::optional<InstantMs> parse_time(std::string_view raw, std::string_view tz) {
    InstantMs ms = 0;
    if (try_parse_utc_iso(raw, ms)) return ms;
    auto parsed = parse_logged_at(raw, tz);
    if (!parsed.ok || parsed.value.from_bare_date) return std::nullopt;
    if (!try_parse_utc_iso(parsed.value.instant_utc, ms)) return std::nullopt;
    return ms;
}

}  // namespace

std::string resolve_sleep_date(std::optional<std::string_view> date, std::optional<std::string_view> wake_utc,
                               std::string_view tz, std::string_view today) {
    if (date.has_value()) return std::string(*date);
    if (wake_utc.has_value()) return date_in_tz(*wake_utc, tz);
    return std::string(today);
}

std::optional<std::string> sleep_entry_error(const SleepInput& input, std::string_view sleep_date,
                                             std::string_view tz, InstantMs now_ms) {
    if (input.asleep_minutes < kAsleepMinutesMin || input.asleep_minutes > kAsleepMinutesMax) {
        return "asleep_minutes is out of range";
    }
    auto parsed_date = parse_logged_at(std::string(sleep_date), tz);
    if (!parsed_date.ok || !parsed_date.value.from_bare_date) return "sleep date is invalid";
    std::string today = date_in_tz(format_utc_iso(now_ms), tz);
    if (sleep_date > today) return "sleep date is in the future";

    InstantMs latest = now_ms + kWriteFutureToleranceMs;
    std::optional<InstantMs> wake;
    std::optional<InstantMs> bed;
    if (input.wake_time) {
        wake = parse_time(*input.wake_time, tz);
        if (!wake) return "wake_time is invalid";
        if (date_in_tz(format_utc_iso(*wake), tz) != sleep_date) {
            return "wake_time does not fall on the wake-up date";
        }
        if (*wake > latest) return "wake_time is in the future";
    }
    if (input.bed_time) {
        bed = parse_time(*input.bed_time, tz);
        if (!bed) return "bed_time is invalid";
    }
    if (!bed) return std::nullopt;

    if (!wake) {
        std::string bed_date = date_in_tz(format_utc_iso(*bed), tz);
        if (bed_date > sleep_date || bed_date < shift_local_date(std::string(sleep_date), -1)) {
            return "bed_time is not on the wake-up date or the day before";
        }
        InstantMs earliest_wake = *bed + static_cast<InstantMs>(input.asleep_minutes) * 60 * 1000;
        if (earliest_wake > latest) return "time asleep has not passed since bed_time";
        InstantMs day_end = parse_utc_iso(zoned_next_day_start_utc(sleep_date, tz));
        if (earliest_wake >= day_end) return "time asleep runs past the wake-up date";
        return std::nullopt;
    }

    double span = (*wake - *bed) / 60000.0;
    if (span <= 0) return "wake_time is not after bed_time";
    if (span > kSpanMaxMinutes) return "bed-to-wake span is longer than 24 h";
    if (input.asleep_minutes > span + 1) return "asleep minutes exceed the bed-to-wake span";
    return std::nullopt;
}

}  // namespace swasthyam
