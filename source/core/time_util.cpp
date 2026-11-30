#include "core/time_util.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>

#ifdef __3DS__
#include <3ds.h>
#endif

namespace moonsky {

namespace {

// Civil-from-date / days-from-civil (Howard Hinnant algorithm, portable without timegm)
int64_t daysFromCivil(int64_t y, unsigned m, unsigned d) {
    y -= (m <= 2) ? 1 : 0;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

} // namespace

int64_t parseIso8601(const std::string& iso) {
    if (iso.size() < 19) return 0;
    int year = 0, mon = 0, day = 0, hour = 0, min = 0, sec = 0;
    if (std::sscanf(iso.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d",
                    &year, &mon, &day, &hour, &min, &sec) != 6) {
        return 0;
    }
    if (mon < 1 || mon > 12 || day < 1 || day > 31) return 0;
    int64_t days = daysFromCivil(year, static_cast<unsigned>(mon), static_cast<unsigned>(day));
    int64_t epoch = days * 86400 + hour * 3600 + min * 60 + sec;

    // Optional timezone offset (+HH:MM or -HH:MM) after fractional seconds
    size_t tzPos = iso.find_first_of("+-Z", 19);
    if (tzPos != std::string::npos && iso[tzPos] != 'Z') {
        int tzH = 0, tzM = 0;
        if (std::sscanf(iso.c_str() + tzPos + 1, "%2d:%2d", &tzH, &tzM) >= 1) {
            int64_t off = tzH * 3600 + tzM * 60;
            if (iso[tzPos] == '+') epoch -= off;
            else epoch += off;
        }
    }
    return epoch;
}

std::string nowIso8601() {
    std::time_t now = std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now, &utc);
    char buf[80];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.000Z",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec);
    return buf;
}

std::string formatRelativeTime(const std::string& iso, int64_t nowEpoch) {
    int64_t ts = parseIso8601(iso);
    if (ts <= 0) return "";
    if (nowEpoch <= 0) {
        nowEpoch = static_cast<int64_t>(std::time(nullptr));
    }
    int64_t diff = nowEpoch - ts;
    if (diff < 10) return "now";
    if (diff < 60) return std::to_string(diff) + "s";
    if (diff < 3600) return std::to_string(diff / 60) + "m";
    if (diff < 86400) return std::to_string(diff / 3600) + "h";
    if (diff < 86400 * 30) return std::to_string(diff / 86400) + "d";

    static const char* kMonths[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    int year = 0, mon = 0, day = 0;
    if (std::sscanf(iso.c_str(), "%4d-%2d-%2d", &year, &mon, &day) == 3 &&
        mon >= 1 && mon <= 12) {
        char buf[24];
        if (diff < 86400LL * 365) {
            std::snprintf(buf, sizeof(buf), "%s %d", kMonths[mon - 1], day);
        } else {
            std::snprintf(buf, sizeof(buf), "%s %d, %d", kMonths[mon - 1], day, year);
        }
        return buf;
    }
    return iso.substr(0, 10);
}

std::string formatClockTime() {
    std::time_t now = std::time(nullptr);
    std::tm loc{};
    localtime_r(&now, &loc);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", loc.tm_hour, loc.tm_min);
    return buf;
}

std::string formatCompactCount(int64_t count) {
    if (count < 0) count = 0;
    if (count < 1000) return std::to_string(count);
    char buf[24];
    if (count < 1000000) {
        double v = static_cast<double>(count) / 1000.0;
        if (v < 10.0) std::snprintf(buf, sizeof(buf), "%.1fK", v);
        else std::snprintf(buf, sizeof(buf), "%dK", static_cast<int>(v));
        return buf;
    }
    double v = static_cast<double>(count) / 1000000.0;
    if (v < 10.0) std::snprintf(buf, sizeof(buf), "%.1fM", v);
    else std::snprintf(buf, sizeof(buf), "%dM", static_cast<int>(v));
    return buf;
}

uint64_t monotonicMs() {
#ifdef __3DS__
    return osGetTime();
#else
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
#endif
}

} // namespace moonsky
