#include "swasthyam/activity.hpp"

#include <cmath>

namespace swasthyam {

int activity_credit_pct(std::optional<int> stored) {
    if (stored && *stored >= 0 && *stored <= 100) return *stored;
    return kActivityCreditDefaultPct;
}

int credited_kcal(int kcal, int credit_pct) {
    return static_cast<int>(std::lround((kcal * credit_pct) / 100.0));
}

ActivityTotals sum_activity(const std::vector<ActivityEntry>& entries) {
    ActivityTotals totals;
    double credited = 0;
    for (const auto& e : entries) {
        totals.burned_kcal += e.kcal;
        credited += (e.kcal * e.credit_pct) / 100.0;
    }
    totals.credited_kcal = static_cast<int>(std::lround(credited));
    return totals;
}

int net_intake_kcal(int intake_kcal, int credited_kcal) { return intake_kcal - credited_kcal; }

int deficit_vs_goal(int goal_kcal, int net_kcal) { return goal_kcal - net_kcal; }

}  // namespace swasthyam
