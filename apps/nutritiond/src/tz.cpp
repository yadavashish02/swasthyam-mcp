#include "swasthyam/tz.hpp"

#include "internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace swasthyam {
namespace {

struct Civil {
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

std::int64_t days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<std::int64_t>(era) * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void civil_from_days(std::int64_t z, int& y, unsigned& m, unsigned& d) {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2);
}

bool is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0); }

int days_in_month(int y, int m) {
    static constexpr int kDays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 0;
    if (m == 2 && is_leap(y)) return 29;
    return kDays[m];
}

bool real_date(int y, int m, int d) {
    return m >= 1 && m <= 12 && d >= 1 && d <= days_in_month(y, m);
}

int weekday_sun0(int y, int m, int d) {
    // 1970-01-01 was Thursday = 4.
    std::int64_t days = days_from_civil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
    int w = static_cast<int>((days + 4) % 7);
    if (w < 0) w += 7;
    return w;
}

std::uint32_t be32(const unsigned char* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) |
           std::uint32_t(p[3]);
}

std::int32_t be32s(const unsigned char* p) { return static_cast<std::int32_t>(be32(p)); }

std::int64_t be64s(const unsigned char* p) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return static_cast<std::int64_t>(v);
}

struct TtInfo {
    std::int32_t gmtoff = 0;
    bool isdst = false;
};

enum class RuleKind { none, julian_noleap, julian, month_week_day };

struct PosixRule {
    RuleKind kind = RuleKind::none;
    int month = 0;
    int week = 0;
    int day = 0;
    int julian = 0;
    int time_sec = 2 * 3600;
};

struct PosixTz {
    bool ok = false;
    std::int32_t std_off = 0;
    bool has_dst = false;
    std::int32_t dst_off = 0;
    PosixRule start;
    PosixRule end;
};

struct Zone {
    std::vector<std::int64_t> transitions;
    std::vector<unsigned char> indices;
    std::vector<TtInfo> types;
    PosixTz posix;
};

bool parse_int(std::string_view s, std::size_t& i, int& out, int max_digits) {
    if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    int v = 0;
    int n = 0;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) && n < max_digits) {
        v = v * 10 + (s[i] - '0');
        ++i;
        ++n;
    }
    out = v;
    return n > 0;
}

bool parse_posix_offset(std::string_view s, std::size_t& i, std::int32_t& utc_off) {
    int sign = 1;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
        if (s[i] == '-') sign = -1;
        ++i;
    }
    int hh = 0;
    if (!parse_int(s, i, hh, 3)) return false;
    int mm = 0;
    int ss = 0;
    if (i < s.size() && s[i] == ':') {
        ++i;
        if (!parse_int(s, i, mm, 2)) return false;
        if (i < s.size() && s[i] == ':') {
            ++i;
            if (!parse_int(s, i, ss, 2)) return false;
        }
    }
    // POSIX offsets are west-positive; convert to UTC offset seconds.
    utc_off = -sign * (hh * 3600 + mm * 60 + ss);
    return true;
}

bool parse_posix_name(std::string_view s, std::size_t& i) {
    if (i < s.size() && s[i] == '<') {
        ++i;
        while (i < s.size() && s[i] != '>') ++i;
        if (i >= s.size()) return false;
        ++i;
        return true;
    }
    std::size_t start = i;
    while (i < s.size() && std::isalpha(static_cast<unsigned char>(s[i]))) ++i;
    return i > start;
}

bool parse_posix_rule(std::string_view s, std::size_t& i, PosixRule& rule) {
    if (i >= s.size()) return false;
    if (s[i] == 'M') {
        ++i;
        rule.kind = RuleKind::month_week_day;
        if (!parse_int(s, i, rule.month, 2) || i >= s.size() || s[i] != '.') return false;
        ++i;
        if (!parse_int(s, i, rule.week, 1) || i >= s.size() || s[i] != '.') return false;
        ++i;
        if (!parse_int(s, i, rule.day, 1)) return false;
    } else if (s[i] == 'J') {
        ++i;
        rule.kind = RuleKind::julian_noleap;
        if (!parse_int(s, i, rule.julian, 3)) return false;
    } else {
        rule.kind = RuleKind::julian;
        if (!parse_int(s, i, rule.julian, 3)) return false;
    }
    rule.time_sec = 2 * 3600;
    if (i < s.size() && s[i] == '/') {
        ++i;
        int sign = 1;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
            if (s[i] == '-') sign = -1;
            ++i;
        }
        int hh = 0;
        if (!parse_int(s, i, hh, 3)) return false;
        int mm = 0;
        int ss = 0;
        if (i < s.size() && s[i] == ':') {
            ++i;
            if (!parse_int(s, i, mm, 2)) return false;
            if (i < s.size() && s[i] == ':') {
                ++i;
                if (!parse_int(s, i, ss, 2)) return false;
            }
        }
        rule.time_sec = sign * (hh * 3600 + mm * 60 + ss);
    }
    return true;
}

PosixTz parse_posix(std::string_view s) {
    PosixTz tz;
    std::size_t i = 0;
    if (!parse_posix_name(s, i) || !parse_posix_offset(s, i, tz.std_off)) return tz;
    tz.ok = true;
    tz.dst_off = tz.std_off + 3600;
    if (i >= s.size()) return tz;
    if (s[i] == ',') return tz;
    tz.has_dst = true;
    if (!parse_posix_name(s, i)) {
        tz.ok = false;
        return tz;
    }
    if (i < s.size() && s[i] != ',') {
        if (!parse_posix_offset(s, i, tz.dst_off)) {
            tz.ok = false;
            return tz;
        }
    }
    if (i < s.size() && s[i] == ',') {
        ++i;
        if (!parse_posix_rule(s, i, tz.start) || i >= s.size() || s[i] != ',') {
            tz.ok = false;
            return tz;
        }
        ++i;
        if (!parse_posix_rule(s, i, tz.end)) {
            tz.ok = false;
            return tz;
        }
    }
    return tz;
}

int nth_weekday_of_month(int year, int month, int week, int dow) {
    int first = weekday_sun0(year, month, 1);
    int day = 1 + (dow - first + 7) % 7 + (week - 1) * 7;
    int dim = days_in_month(year, month);
    if (week == 5 || day > dim) {
        while (day - 7 >= 1) day -= 7;
        while (day + 7 <= dim) day += 7;
    }
    return day;
}

std::int64_t rule_local_seconds(int year, const PosixRule& rule) {
    int month = 1;
    int day = 1;
    if (rule.kind == RuleKind::month_week_day) {
        month = rule.month;
        day = nth_weekday_of_month(year, month, rule.week, rule.day);
    } else {
        int j = rule.julian;
        if (rule.kind == RuleKind::julian_noleap && is_leap(year) && j >= 60) j += 1;
        if (rule.kind == RuleKind::julian) j += 1;  // n is 0-based
        std::int64_t days = days_from_civil(year, 1, 1) + (j - 1);
        unsigned m = 1, d = 1;
        int y = year;
        civil_from_days(days, y, m, d);
        month = static_cast<int>(m);
        day = static_cast<int>(d);
    }
    std::int64_t local_days = days_from_civil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    return local_days * 86400 + rule.time_sec;
}

std::int32_t posix_offset_at(const PosixTz& tz, std::int64_t utc_sec) {
    if (!tz.has_dst || tz.start.kind == RuleKind::none) return tz.std_off;
    // Probe with standard offset to get a year, then refine.
    std::int64_t local_sec = utc_sec + tz.std_off;
    std::int64_t days = local_sec >= 0 ? local_sec / 86400 : (local_sec - 86399) / 86400;
    unsigned m = 1, d = 1;
    int y = 1970;
    civil_from_days(days, y, m, d);
    auto start_local = rule_local_seconds(y, tz.start);
    auto end_local = rule_local_seconds(y, tz.end);
    // Convert local transition to UTC using the offset in effect before the change.
    std::int64_t start_utc = start_local - tz.std_off;
    std::int64_t end_utc = end_local - tz.dst_off;
    bool dst = false;
    if (start_utc < end_utc) {
        dst = utc_sec >= start_utc && utc_sec < end_utc;
    } else {
        dst = utc_sec >= start_utc || utc_sec < end_utc;
    }
    return dst ? tz.dst_off : tz.std_off;
}

bool read_file(const std::string& path, std::vector<unsigned char>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    auto n = in.tellg();
    if (n <= 0) return false;
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(n));
    in.read(reinterpret_cast<char*>(out.data()), n);
    return static_cast<bool>(in) || in.eof();
}

bool parse_tzif(const std::vector<unsigned char>& data, Zone& zone) {
    if (data.size() < 44 || std::memcmp(data.data(), "TZif", 4) != 0) return false;
    char version = static_cast<char>(data[4]);
    auto read_block = [&](std::size_t off, bool v2, std::size_t& next) -> bool {
        if (off + 24 > data.size()) return false;
        std::uint32_t ttisut = be32(&data[off]);
        std::uint32_t ttisstd = be32(&data[off + 4]);
        std::uint32_t leapcnt = be32(&data[off + 8]);
        std::uint32_t timecnt = be32(&data[off + 12]);
        std::uint32_t typecnt = be32(&data[off + 16]);
        std::uint32_t charcnt = be32(&data[off + 20]);
        std::size_t time_size = v2 ? 8 : 4;
        std::size_t leap_size = v2 ? 12 : 8;
        std::size_t need = 24 + timecnt * time_size + timecnt + typecnt * 6 + charcnt +
                           leapcnt * leap_size + ttisstd + ttisut;
        if (off + need > data.size() || typecnt == 0) return false;
        std::size_t p = off + 24;
        zone.transitions.resize(timecnt);
        for (std::uint32_t i = 0; i < timecnt; ++i) {
            zone.transitions[i] = v2 ? be64s(&data[p]) : be32s(&data[p]);
            p += time_size;
        }
        zone.indices.assign(data.begin() + static_cast<std::ptrdiff_t>(p),
                            data.begin() + static_cast<std::ptrdiff_t>(p + timecnt));
        p += timecnt;
        zone.types.resize(typecnt);
        for (std::uint32_t i = 0; i < typecnt; ++i) {
            zone.types[i].gmtoff = be32s(&data[p]);
            zone.types[i].isdst = data[p + 4] != 0;
            p += 6;
        }
        next = off + need;
        return true;
    };

    std::size_t next = 0;
    if (!read_block(20, false, next)) return false;
    if (version == '2' || version == '3' || version == '4') {
        if (next + 20 > data.size() || std::memcmp(data.data() + next, "TZif", 4) != 0) return false;
        if (!read_block(next + 20, true, next)) return false;
        if (next < data.size() && data[next] == '\n') {
            std::size_t start = next + 1;
            std::size_t end = start;
            while (end < data.size() && data[end] != '\n') ++end;
            std::string footer(reinterpret_cast<const char*>(&data[start]), end - start);
            zone.posix = parse_posix(footer);
        }
    }
    return !zone.types.empty();
}

std::string zone_path(std::string_view tz) {
    static constexpr const char* kRoots[] = {
        "/usr/share/zoneinfo/",
        "/var/db/timezone/zoneinfo/",
        "/usr/share/zoneinfo.default/",
    };
    for (const char* root : kRoots) {
        std::string path = std::string(root) + std::string(tz);
        std::ifstream in(path, std::ios::binary);
        if (in) return path;
    }
    return {};
}

bool valid_tz_name(std::string_view tz) {
    if (tz.empty() || tz.size() > 64) return false;
    if (tz.front() == '/' || tz.find("..") != std::string_view::npos) return false;
    for (char c : tz) {
        unsigned char u = static_cast<unsigned char>(c);
        if (!(std::isalnum(u) || c == '_' || c == '+' || c == '-' || c == '/')) return false;
    }
    return true;
}

Zone load_zone(std::string_view tz) {
    static std::mutex mu;
    static std::unordered_map<std::string, Zone> cache;
    std::string key(tz);
    std::lock_guard<std::mutex> lock(mu);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    if (!valid_tz_name(tz)) invalid("unknown timezone");
    std::string path = zone_path(tz);
    if (path.empty()) invalid("unknown timezone");
    std::vector<unsigned char> data;
    if (!read_file(path, data)) invalid("unknown timezone");
    Zone zone;
    if (!parse_tzif(data, zone)) invalid("unknown timezone");
    auto [ins, _] = cache.emplace(std::move(key), std::move(zone));
    return ins->second;
}

std::int32_t offset_at(const Zone& zone, std::int64_t utc_sec) {
    if (!zone.transitions.empty() && utc_sec >= zone.transitions.back() && zone.posix.ok) {
        return posix_offset_at(zone.posix, utc_sec);
    }
    if (zone.transitions.empty()) {
        if (zone.posix.ok) return posix_offset_at(zone.posix, utc_sec);
        return zone.types.front().gmtoff;
    }
    if (utc_sec < zone.transitions.front()) {
        for (const auto& t : zone.types) {
            if (!t.isdst) return t.gmtoff;
        }
        return zone.types.front().gmtoff;
    }
    auto it = std::upper_bound(zone.transitions.begin(), zone.transitions.end(), utc_sec);
    std::size_t idx = static_cast<std::size_t>(it - zone.transitions.begin() - 1);
    unsigned char type = zone.indices[idx];
    if (type >= zone.types.size()) type = 0;
    return zone.types[type].gmtoff;
}

Civil utc_civil(std::int64_t utc_sec) {
    std::int64_t days = utc_sec >= 0 ? utc_sec / 86400 : (utc_sec - 86399) / 86400;
    std::int64_t rem = utc_sec - days * 86400;
    unsigned m = 1, d = 1;
    Civil c;
    civil_from_days(days, c.year, m, d);
    c.month = static_cast<int>(m);
    c.day = static_cast<int>(d);
    c.hour = static_cast<int>(rem / 3600);
    c.minute = static_cast<int>((rem % 3600) / 60);
    c.second = static_cast<int>(rem % 60);
    return c;
}

Civil local_civil_at(std::int64_t utc_sec, const Zone& zone) {
    return utc_civil(utc_sec + offset_at(zone, utc_sec));
}

std::int64_t civil_as_utc_seconds(int y, int mo, int d, int hh, int mi, int se) {
    return days_from_civil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d)) * 86400 +
           hh * 3600 + mi * 60 + se;
}

std::int64_t wall_as_utc_seconds(std::int64_t utc_sec, const Zone& zone) {
    Civil c = local_civil_at(utc_sec, zone);
    return civil_as_utc_seconds(c.year, c.month, c.day, c.hour, c.minute, c.second);
}

std::string format_date(int y, int m, int d) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
    return buf;
}

bool parse_ymd(std::string_view date, int& y, int& m, int& d) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    auto num = [](std::string_view s) {
        int v = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return -1;
            v = v * 10 + (c - '0');
        }
        return v;
    };
    y = num(date.substr(0, 4));
    m = num(date.substr(5, 2));
    d = num(date.substr(8, 2));
    return y >= 0 && real_date(y, m, d);
}

InstantMs require_instant(std::string_view iso) {
    InstantMs ms = 0;
    if (!try_parse_utc_iso(iso, ms)) invalid("unparseable instant");
    return ms;
}

const char* kWeekdays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

ParseLoggedAtResult fail_parse(LoggedAtFailure reason) {
    ParseLoggedAtResult r;
    r.ok = false;
    r.reason = reason;
    return r;
}

bool match_bare(std::string_view s, int& y, int& m, int& d) {
    return parse_ymd(s, y, m, d);
}

bool match_local(std::string_view s, int& y, int& m, int& d, int& hh, int& mi, int& se) {
    if (s.size() < 16) return false;
    if (!parse_ymd(s.substr(0, 10), y, m, d)) return false;
    if (s[10] != 'T' && s[10] != ' ') return false;
    if (s[13] != ':') return false;
    auto two = [&](std::size_t i) {
        if (i + 1 >= s.size() || s[i] < '0' || s[i] > '9' || s[i + 1] < '0' || s[i + 1] > '9') return -1;
        return (s[i] - '0') * 10 + (s[i + 1] - '0');
    };
    hh = two(11);
    mi = two(14);
    se = 0;
    std::size_t i = 16;
    if (hh < 0 || mi < 0) return false;
    if (i < s.size() && s[i] == ':') {
        se = two(i + 1);
        if (se < 0) return false;
        i += 3;
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
    }
    return i == s.size() && hh <= 23 && mi <= 59 && se <= 59;
}

bool match_offset(std::string_view s, InstantMs& utc_ms) {
    // YYYY-MM-DDTHH:MM[:SS][.frac](Z|±HH:MM|±HHMM)
    if (s.size() < 17 || s[10] != 'T') return false;
    int y, m, d;
    if (!parse_ymd(s.substr(0, 10), y, m, d)) return false;
    auto two = [&](std::size_t i) {
        if (i + 1 >= s.size() || s[i] < '0' || s[i] > '9' || s[i + 1] < '0' || s[i + 1] > '9') return -1;
        return (s[i] - '0') * 10 + (s[i + 1] - '0');
    };
    if (s[13] != ':') return false;
    int hh = two(11);
    int mi = two(14);
    int se = 0;
    std::size_t i = 16;
    if (hh < 0 || mi < 0 || hh > 23 || mi > 59) return false;
    if (i < s.size() && s[i] == ':') {
        se = two(i + 1);
        if (se < 0 || se > 59) return false;
        i += 3;
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
    }
    if (i >= s.size()) return false;
    int off = 0;
    if (s[i] == 'Z' && i + 1 == s.size()) {
        off = 0;
    } else if ((s[i] == '+' || s[i] == '-') && i + 3 <= s.size()) {
        int sign = s[i] == '-' ? -1 : 1;
        ++i;
        int oh = two(i);
        if (oh < 0 || oh > 23) return false;
        i += 2;
        int om = 0;
        if (i < s.size() && s[i] == ':') ++i;
        if (i + 2 != s.size()) return false;
        om = two(i);
        if (om < 0 || om > 59) return false;
        off = sign * (oh * 3600 + om * 60);
    } else {
        return false;
    }
    std::int64_t local = civil_as_utc_seconds(y, m, d, hh, mi, se);
    utc_ms = (local - off) * 1000;
    return true;
}

}  // namespace

std::string format_utc_iso(InstantMs ms) {
    std::int64_t sec = ms >= 0 ? ms / 1000 : (ms - 999) / 1000;
    Civil c = utc_civil(sec);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ", c.year, c.month, c.day, c.hour,
                  c.minute, c.second);
    return buf;
}

bool try_parse_utc_iso(std::string_view iso, InstantMs& out) {
    InstantMs ms = 0;
    if (match_offset(iso, ms)) {
        out = ms;
        return true;
    }
    // Also accept offset-less UTC-looking stamps already stored as Z-less? No.
    return false;
}

InstantMs parse_utc_iso(std::string_view iso) {
    InstantMs ms = 0;
    if (!try_parse_utc_iso(iso, ms)) invalid("unparseable instant");
    return ms;
}

bool validate_tz(std::string_view tz) {
    if (!valid_tz_name(tz)) return false;
    std::string path = zone_path(tz);
    if (path.empty()) return false;
    std::vector<unsigned char> data;
    if (!read_file(path, data)) return false;
    Zone zone;
    return parse_tzif(data, zone);
}

std::string date_in_tz(std::string_view instant_utc, std::string_view tz) {
    Zone zone = load_zone(tz);
    InstantMs ms = require_instant(instant_utc);
    Civil c = local_civil_at(ms / 1000, zone);
    return format_date(c.year, c.month, c.day);
}

std::string format_local_datetime(std::string_view instant_utc, std::string_view tz) {
    Zone zone = load_zone(tz);
    InstantMs ms = require_instant(instant_utc);
    Civil c = local_civil_at(ms / 1000, zone);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d", c.year, c.month, c.day, c.hour,
                  c.minute, c.second);
    return buf;
}

std::string weekday_in_tz(std::string_view instant_utc, std::string_view tz) {
    Zone zone = load_zone(tz);
    InstantMs ms = require_instant(instant_utc);
    Civil c = local_civil_at(ms / 1000, zone);
    return kWeekdays[weekday_sun0(c.year, c.month, c.day)];
}

int hour_in_tz(std::string_view instant_utc, std::string_view tz) {
    Zone zone = load_zone(tz);
    InstantMs ms = require_instant(instant_utc);
    return local_civil_at(ms / 1000, zone).hour;
}

int dow_in_tz(std::string_view instant_utc, std::string_view tz) {
    Zone zone = load_zone(tz);
    InstantMs ms = require_instant(instant_utc);
    Civil c = local_civil_at(ms / 1000, zone);
    return weekday_sun0(c.year, c.month, c.day);
}

WallClock zoned_wall_clock_to_utc(int year, int month, int day, int hour, int minute, int second,
                                  std::string_view tz) {
    if (!real_date(year, month, day) || hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
        second < 0 || second > 59) {
        invalid("invalid wall clock");
    }
    Zone zone = load_zone(tz);
    std::int64_t want = civil_as_utc_seconds(year, month, day, hour, minute, second);
    std::int64_t c1 = want - (wall_as_utc_seconds(want, zone) - want);
    std::int64_t c2 = want - (wall_as_utc_seconds(c1, zone) - c1);
    std::vector<std::int64_t> valid;
    auto consider = [&](std::int64_t candidate) {
        if (wall_as_utc_seconds(candidate, zone) != want) return;
        if (std::find(valid.begin(), valid.end(), candidate) == valid.end()) valid.push_back(candidate);
    };
    consider(c1);
    consider(c2);
    // A fall-back hour can share one probe result for both offsets. Check every
    // offset the zone actually uses so the second instant is not dropped.
    auto consider_offset = [&](std::int32_t offset) { consider(want - offset); };
    for (const auto& type : zone.types) consider_offset(type.gmtoff);
    if (zone.posix.ok) {
        consider_offset(zone.posix.std_off);
        if (zone.posix.has_dst) consider_offset(zone.posix.dst_off);
    }
    WallClock out;
    if (valid.empty()) {
        out.gap = true;
        out.ambiguous = false;
        out.instant_utc = format_utc_iso(std::max(c1, c2) * 1000);
        return out;
    }
    if (valid.size() > 1) {
        out.gap = false;
        out.ambiguous = true;
        out.instant_utc = format_utc_iso(*std::min_element(valid.begin(), valid.end()) * 1000);
        return out;
    }
    out.instant_utc = format_utc_iso(valid.front() * 1000);
    return out;
}

std::string zoned_day_start_utc(std::string_view date, std::string_view tz) {
    int y, m, d;
    if (!parse_ymd(date, y, m, d)) invalid("invalid date");
    return zoned_wall_clock_to_utc(y, m, d, 0, 0, 0, tz).instant_utc;
}

std::string zoned_next_day_start_utc(std::string_view date, std::string_view tz) {
    return zoned_day_start_utc(shift_local_date(date, 1), tz);
}

std::string zoned_hour_utc(std::string_view date, std::string_view tz, int hour) {
    int y, m, d;
    if (!parse_ymd(date, y, m, d)) invalid("invalid date");
    return zoned_wall_clock_to_utc(y, m, d, hour, 0, 0, tz).instant_utc;
}

std::string shift_local_date(std::string_view date, int days) {
    int y, m, d;
    if (!parse_ymd(date, y, m, d)) invalid("invalid date");
    std::int64_t next = days_from_civil(y, static_cast<unsigned>(m), static_cast<unsigned>(d)) + days;
    unsigned mm = 1, dd = 1;
    int yy = 1970;
    civil_from_days(next, yy, mm, dd);
    return format_date(yy, static_cast<int>(mm), static_cast<int>(dd));
}

ParseLoggedAtResult parse_logged_at(std::optional<std::string_view> raw, std::string_view tz) {
    if (!raw.has_value()) return fail_parse(LoggedAtFailure::missing);
    std::string text = trim_copy(*raw);
    if (text.empty()) return fail_parse(LoggedAtFailure::missing);
    if (!validate_tz(tz)) return fail_parse(LoggedAtFailure::unparseable);

    ParsedLoggedAt value;
    int y = 0, m = 0, d = 0, hh = 0, mi = 0, se = 0;
    InstantMs utc_ms = 0;

    if (text.size() == 10 && text[4] == '-' && text[7] == '-') {
        if (!match_bare(text, y, m, d)) return fail_parse(LoggedAtFailure::bare_date_not_a_calendar_date);
        value.instant_utc = zoned_hour_utc(text, tz, 12);
        value.from_bare_date = true;
        value.used_profile_timezone = true;
        value.local_date = text;
    } else if (match_offset(text, utc_ms)) {
        value.instant_utc = format_utc_iso(utc_ms);
        value.from_bare_date = false;
        value.used_profile_timezone = false;
        value.local_date.reset();
    } else if (match_local(text, y, m, d, hh, mi, se)) {
        auto wall = zoned_wall_clock_to_utc(y, m, d, hh, mi, se, tz);
        if (wall.gap) return fail_parse(LoggedAtFailure::local_time_does_not_exist);
        value.instant_utc = wall.instant_utc;
        value.from_bare_date = false;
        value.used_profile_timezone = true;
        value.local_date = format_date(y, m, d);
    } else {
        // Distinguish impossible calendar dates in otherwise shaped strings.
        if (text.size() >= 10 && text[4] == '-' && text[7] == '-') {
            int yy, mm, dd;
            auto num = [](std::string_view s) {
                int v = 0;
                for (char c : s) {
                    if (c < '0' || c > '9') return -1;
                    v = v * 10 + (c - '0');
                }
                return v;
            };
            yy = num(text.substr(0, 4));
            mm = num(text.substr(5, 2));
            dd = num(text.substr(8, 2));
            if (yy >= 0 && mm >= 0 && dd >= 0 && !real_date(yy, mm, dd)) {
                if (text.size() == 10) return fail_parse(LoggedAtFailure::bare_date_not_a_calendar_date);
                if (text.find('Z') != std::string::npos || text.find('+') != std::string::npos ||
                    (text.size() > 19 && text.find('-', 11) != std::string::npos)) {
                    return fail_parse(LoggedAtFailure::offset_date_not_a_calendar_date);
                }
                return fail_parse(LoggedAtFailure::bare_date_not_a_calendar_date);
            }
        }
        return fail_parse(LoggedAtFailure::unrecognized_format);
    }

    if (value.local_date.has_value() && date_in_tz(value.instant_utc, tz) != *value.local_date) {
        return fail_parse(LoggedAtFailure::local_date_absent_in_zone);
    }

    ParseLoggedAtResult r;
    r.ok = true;
    r.value = std::move(value);
    return r;
}

ParsedLoggedAt resolve_write_logged_at(std::string_view raw, std::string_view tz, InstantMs now_ms,
                                       WriteTimeField field) {
    auto parsed = parse_logged_at(raw, tz);
    if (!parsed.ok) invalid("logged_at is invalid");
    auto value = parsed.value;
    bool needs_clock = field != WriteTimeField::logged_at;
    if (needs_clock && value.from_bare_date) invalid("time of day is required");
    bool future = false;
    if (value.from_bare_date) {
        future = *value.local_date > date_in_tz(format_utc_iso(now_ms), tz);
    } else {
        InstantMs instant = parse_utc_iso(value.instant_utc);
        future = instant > now_ms + kWriteFutureToleranceMs;
    }
    if (future) invalid("logged_at is in the future");
    return value;
}

ParsedLoggedAt resolve_import_logged_at(std::string_view raw, std::string_view tz, InstantMs now_ms) {
    auto parsed = parse_logged_at(raw, tz);
    if (!parsed.ok) invalid("logged_at is invalid");
    InstantMs instant = parse_utc_iso(parsed.value.instant_utc);
    const InstantMs past = static_cast<InstantMs>(20.0 * 365.25 * 24.0 * 3600.0 * 1000.0);
    const InstantMs future = static_cast<InstantMs>(kImportFutureHours) * 3600 * 1000;
    if (instant < now_ms - past) invalid("logged_at is more than 20 years in the past");
    if (instant > now_ms + future) invalid("logged_at is more than 48 hours in the future");
    return parsed.value;
}

}  // namespace swasthyam
