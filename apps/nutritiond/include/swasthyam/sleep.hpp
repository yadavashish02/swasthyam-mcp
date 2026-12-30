#pragma once

#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace swasthyam {

struct SleepInput {
    std::optional<std::string> date;  // wake-up date
    int asleep_minutes = 0;
    std::optional<std::string> bed_time;
    std::optional<std::string> wake_time;
    std::optional<std::string> notes;
};

struct SleepEntry {
    Id id;
    UserId user_id;
    std::string sleep_date;
    int asleep_minutes = 0;
    std::optional<std::string> bed_time;
    std::optional<std::string> wake_time;
    std::optional<std::string> notes;
};

// Explicit date, else local date of wake_time, else today.
std::string resolve_sleep_date(std::optional<std::string_view> date,
                               std::optional<std::string_view> wake_utc, std::string_view tz,
                               std::string_view today);

// Null when the night can be stored. sleep_date is the wake-up date and does
// not move if the profile timezone later changes.
std::optional<std::string> sleep_entry_error(const SleepInput& input, std::string_view sleep_date,
                                             std::string_view tz, InstantMs now_ms);

}  // namespace swasthyam
