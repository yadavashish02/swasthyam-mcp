#pragma once

#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <vector>

namespace swasthyam {

inline constexpr int kActivityCreditDefaultPct = 100;

struct ActivityEntry {
    Id id;
    UserId user_id;
    std::string logged_at;
    int kcal = 0;
    int credit_pct = kActivityCreditDefaultPct;
    std::optional<std::string> note;
    std::string idempotency_key;
};

int activity_credit_pct(std::optional<int> stored);
int credited_kcal(int kcal, int credit_pct);

struct ActivityTotals {
    int burned_kcal = 0;
    int credited_kcal = 0;
};

// Credit is summed exactly and rounded once, not as a sum of rounded entries.
ActivityTotals sum_activity(const std::vector<ActivityEntry>& entries);

int net_intake_kcal(int intake_kcal, int credited_kcal);

// Activity never changes the calorie goal. Returns goal - net.
int deficit_vs_goal(int goal_kcal, int net_kcal);

}  // namespace swasthyam
