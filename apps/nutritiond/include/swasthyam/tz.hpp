#pragma once

#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace swasthyam {

bool validate_tz(std::string_view tz);

// instant is UTC ISO-8601, e.g. "2024-03-01T07:00:00Z".
std::string date_in_tz(std::string_view instant_utc, std::string_view tz);
std::string format_local_datetime(std::string_view instant_utc, std::string_view tz);
std::string weekday_in_tz(std::string_view instant_utc, std::string_view tz);
int hour_in_tz(std::string_view instant_utc, std::string_view tz);
int dow_in_tz(std::string_view instant_utc, std::string_view tz);  // 0=Sun .. 6=Sat

// Returns UTC ISO-8601 for local midnight / next midnight / a local hour.
std::string zoned_day_start_utc(std::string_view date, std::string_view tz);
std::string zoned_next_day_start_utc(std::string_view date, std::string_view tz);
std::string zoned_hour_utc(std::string_view date, std::string_view tz, int hour);

struct WallClock {
    std::string instant_utc;
    bool gap = false;
    bool ambiguous = false;
};

WallClock zoned_wall_clock_to_utc(int year, int month, int day, int hour, int minute,
                                  int second, std::string_view tz);

std::string shift_local_date(std::string_view date, int days);

enum class LoggedAtFailure {
    missing,
    bare_date_not_a_calendar_date,
    local_time_does_not_exist,
    offset_date_not_a_calendar_date,
    unrecognized_format,
    unparseable,
    local_date_absent_in_zone,
};

struct ParsedLoggedAt {
    std::string instant_utc;
    bool from_bare_date = false;
    bool used_profile_timezone = false;
    std::optional<std::string> local_date;
};

struct ParseLoggedAtResult {
    bool ok = false;
    ParsedLoggedAt value;
    LoggedAtFailure reason = LoggedAtFailure::missing;
};

// Bare date -> local noon. Offset-less local time is read in tz.
// Full ISO with Z/offset is an absolute instant.
ParseLoggedAtResult parse_logged_at(std::optional<std::string_view> raw, std::string_view tz);

enum class WriteTimeField { logged_at, bed_time, wake_time };

// Manual writes: no past bound. Future instants beyond 5 minutes fail.
// A bare date is judged by local calendar day, not by the noon anchor.
// bed_time / wake_time refuse a bare date.
ParsedLoggedAt resolve_write_logged_at(std::string_view raw, std::string_view tz, InstantMs now_ms,
                                       WriteTimeField field = WriteTimeField::logged_at);

// Import writes: 20 years back to 48 hours ahead.
ParsedLoggedAt resolve_import_logged_at(std::string_view raw, std::string_view tz, InstantMs now_ms);

}  // namespace swasthyam
