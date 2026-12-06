#pragma once
#include <Arduino.h>
#include <time.h>

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm) — avoids timegm/TZ games.
inline int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

inline time_t utcTime(int y, int mo, int d, int h, int mi, int s) {
    return (time_t)(daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s);
}

// "2026-12-06T13:00:00.123+00:00", "2026-12-06T13:00:00Z", or date + separate time.
inline time_t parseIsoUtc(const char *date, const char *timeOfDay = nullptr) {
    if (!date) return 0;
    int y, mo, d, h = 0, mi = 0, s = 0;
    if (sscanf(date, "%d-%d-%d", &y, &mo, &d) != 3) return 0;
    const char *t = strchr(date, 'T');
    if (t) sscanf(t + 1, "%d:%d:%d", &h, &mi, &s);
    else if (timeOfDay && *timeOfDay) sscanf(timeOfDay, "%d:%d:%d", &h, &mi, &s);
    time_t out = utcTime(y, mo, d, h, mi, s);
    // honour an explicit offset such as +02:00 after the seconds
    const char *tz = t ? t + 9 : nullptr;
    if (tz) {
        while (*tz && (isdigit((unsigned char)*tz) || *tz == '.')) tz++;
        if (*tz == '+' || *tz == '-') {
            int oh = 0, om = 0;
            sscanf(tz + 1, "%d:%d", &oh, &om);
            int off = (oh * 3600 + om * 60) * (*tz == '+' ? 1 : -1);
            out -= off;
        }
    }
    return out;
}

// RFC 822 dates from RSS: "Sat, 06 Dec 2026 14:05:00 GMT" / "+0100"
inline time_t parseRfc822(const char *s) {
    static const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
    if (!s) return 0;
    const char *comma = strchr(s, ',');
    if (comma) s = comma + 1;
    int d, y, h, mi, sec = 0;
    char mon[4] = {0}, zone[8] = {0};
    int n = sscanf(s, " %d %3s %d %d:%d:%d %7s", &d, mon, &y, &h, &mi, &sec, zone);
    if (n < 5) return 0;
    const char *mp = strstr(months, mon);
    if (!mp) return 0;
    time_t t = utcTime(y < 100 ? y + 2000 : y, (int)(mp - months) / 3 + 1, d, h, mi, sec);
    if (zone[0] == '+' || zone[0] == '-') {
        int v = atoi(zone + 1);
        int off = (v / 100) * 3600 + (v % 100) * 60;
        t -= zone[0] == '+' ? off : -off;
    } else if (!strcmp(zone, "EDT")) t += 4 * 3600;
    else if (!strcmp(zone, "EST")) t += 5 * 3600;
    return t;
}

inline String isoUtc(time_t t) {
    struct tm tm;
    gmtime_r(&t, &tm);
    char buf[24];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
    return String(buf);
}

inline bool timeIsValid() { return time(nullptr) > 1700000000; }
