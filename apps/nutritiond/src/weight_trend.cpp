#include "swasthyam/weight_trend.hpp"

#include "internal.hpp"
#include "swasthyam/tz.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace swasthyam {
namespace {

int days_between(std::string_view a, std::string_view b) {
    InstantMs am = 0, bm = 0;
    if (!try_parse_utc_iso(std::string(a) + "T00:00:00Z", am) ||
        !try_parse_utc_iso(std::string(b) + "T00:00:00Z", bm)) {
        invalid("invalid date");
    }
    return static_cast<int>(std::llround((bm - am) / 86400000.0));
}

}  // namespace

std::vector<DailyWeight> daily_weight_averages(const std::vector<WeightEntry>& entries, std::string_view tz) {
    std::map<std::string, std::pair<double, int>> sums;
    for (const auto& e : entries) {
        std::string date = date_in_tz(e.logged_at, tz);
        auto& slot = sums[date];
        slot.first += e.weight_g;
        slot.second += 1;
    }
    std::vector<DailyWeight> out;
    for (const auto& [date, slot] : sums) {
        out.push_back(DailyWeight{date, slot.first / slot.second});
    }
    return out;
}

std::vector<TrendPointWeight> trend_series(const std::vector<DailyWeight>& days, double alpha) {
    std::vector<TrendPointWeight> out;
    const TrendPointWeight* prev = nullptr;
    for (const auto& d : days) {
        TrendPointWeight point;
        point.date = d.date;
        point.weight_g = d.weight_g;
        if (prev == nullptr) {
            point.trend_g = d.weight_g;
        } else {
            int gap = std::max(1, days_between(prev->date, d.date));
            double a = 1.0 - std::pow(1.0 - alpha, gap);
            point.trend_g = prev->trend_g + a * (d.weight_g - prev->trend_g);
        }
        out.push_back(point);
        prev = &out.back();
    }
    return out;
}

std::optional<double> weekly_rate(const std::vector<TrendPointWeight>& series, std::string_view end_date) {
    std::vector<TrendPointWeight> up_to;
    for (const auto& p : series) {
        if (p.date <= end_date) up_to.push_back(p);
    }
    if (up_to.empty()) return std::nullopt;
    std::string density_from = shift_local_date(end_date, -(kRateDensityDays - 1));
    int recent = 0;
    for (const auto& p : up_to) {
        if (p.date >= density_from) ++recent;
    }
    if (recent < kRateMinWeighIns) return std::nullopt;
    const auto& last = up_to.back();
    std::string ref_cutoff = shift_local_date(end_date, -kRateLookbackDays);
    const TrendPointWeight* ref = nullptr;
    for (const auto& p : up_to) {
        if (p.date <= ref_cutoff) ref = &p;
        else break;
    }
    if (ref == nullptr) return std::nullopt;
    int span = days_between(ref->date, last.date);
    if (span < kRateMinSpanDays) return std::nullopt;
    return ((last.trend_g - ref->trend_g) / span) * 7.0;
}

}  // namespace swasthyam
