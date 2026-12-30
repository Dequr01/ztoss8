// rule.hpp: the POSIX rule of a time zone, "NZST-12NZDT,M9.5.0,M4.1.0/3", read for a moment. Only the M form of a day.
#pragma once
struct Rule {
    static long long days(long long y, int m, int d) {  // since 1970-01-01
        y -= m <= 2; long long era = (y >= 0 ? y : y - 399) / 400; int of = (int)(y - era * 400), day = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        return era * 146097 + of * 365 + of / 4 - of / 100 + day - 719468;
    }
    static long long year_of(long long seconds) {
        long long d = seconds / 86400 - (seconds % 86400 < 0), y = 1970 + d / 366; while (days(y + 1, 1, 1) <= d) ++y;
        return y;
    }
    static void name(const char*& s) { if (*s == '<') { while (*s != '>') ++s; ++s; } else while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) ++s; }
    static int number(const char*& s) { int n = 0; while (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0'; return n; }
    static int time(const char*& s) {  // [+-]h[:mm[:ss]], in seconds
        bool minus = *s == '-'; if (*s == '-' || *s == '+') ++s;
        int t = number(s) * 3600; if (*s == ':') t += number(++s) * 60; if (*s == ':') t += number(++s);
        return minus ? -t : t;
    }
    static long long moment(const char*& s, long long year) {  // ,Mm.w.d[/time]: the local time of the change
        s += 2; int m = number(s), w = number(++s), d = number(++s), at = 7200; if (*s == '/') at = time(++s);
        long long first = days(year, m, 1); int day = (int)((d - (first + 4) % 7 + 7) % 7) + 7 * (w - 1), length = (int)(days(m == 12 ? year + 1 : year, m == 12 ? 1 : m + 1, 1) - first);
        while (day >= length) day -= 7;
        return (first + day) * 86400 + at;
    }
    // How many seconds the place is ahead of UTC at the moment t (seconds since 1970).
    static int ahead(const char* s, long long t) {
        name(s); int normal = -time(s); if (!*s) return normal;
        name(s); int summer = *s && *s != ',' ? -time(s) : normal + 3600; if (*s != ',') return normal;
        long long year = year_of(t + normal), from = moment(s, year) - normal, to = moment(s, year) - summer;
        return (from < to ? t >= from && t < to : t >= from || t < to) ? summer : normal;
    }
};
