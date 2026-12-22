#include "timeutil.h"

static const char *const wd_short[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char *const wd_full[7]  = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const mo_short[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char *const mo_full[12] = { "January", "February", "March", "April", "May", "June", "July",
                                         "August", "September", "October", "November", "December" };

const char *time_wday_name(int wday, int full) {
    wday = ((wday % 7) + 7) % 7;
    return full ? wd_full[wday] : wd_short[wday];
}

const char *time_mon_name(int mon, int full) {
    mon = ((mon % 12) + 12) % 12;
    return full ? mo_full[mon] : mo_short[mon];
}

static int is_leap(int y) {
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

/* 날짜 <-> 일수 변환은 Howard Hinnant 의 civil 알고리즘: 3월을 연초로 삼아 윤일 계산을 단순하게 만든다 */
void time_to_tm(uint32_t t, struct tm *tm) {
    uint32_t days = t / 86400u, rem = t % 86400u;
    tm->hour = (int)(rem / 3600u);
    tm->min = (int)(rem % 3600u / 60u);
    tm->sec = (int)(rem % 60u);
    tm->wday = (int)((days + 4u) % 7u);              /* 1970-01-01 은 목요일 */

    int32_t z = (int32_t)days + 719468;
    int32_t era = z / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int32_t y = (int32_t)yoe + era * 400;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    uint32_t mp = (5u * doy + 2u) / 153u;
    uint32_t d = doy - (153u * mp + 2u) / 5u + 1u;
    uint32_t m = mp < 10u ? mp + 3u : mp - 9u;
    tm->year = (int)(y + (m <= 2u));
    tm->mon = (int)m - 1;
    tm->mday = (int)d;

    static const int cum[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    tm->yday = cum[tm->mon] + tm->mday - 1 + ((tm->mon > 1 && is_leap(tm->year)) ? 1 : 0);
}

uint32_t tm_to_time(const struct tm *tm) {
    int32_t y = tm->year;
    uint32_t m = (uint32_t)tm->mon + 1u, d = (uint32_t)tm->mday;
    y -= (m <= 2u);
    int32_t era = y / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t doy = (153u * (m > 2u ? m - 3u : m + 9u) + 2u) / 5u + d - 1u;
    uint32_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    int32_t days = era * 146097 + (int32_t)doe - 719468;
    return (uint32_t)days * 86400u + (uint32_t)tm->hour * 3600u + (uint32_t)tm->min * 60u + (uint32_t)tm->sec;
}

/* ---------------- 시간대 ---------------- */

void time_tz_label(char *out, int minutes) {
    char *p = out;
    *p++ = 'U'; *p++ = 'T'; *p++ = 'C';
    if (minutes != 0) {
        *p++ = minutes < 0 ? '-' : '+';
        int a = minutes < 0 ? -minutes : minutes;
        int h = a / 60, m = a % 60;
        if (h >= 10)
            *p++ = (char)('0' + h / 10);
        *p++ = (char)('0' + h % 10);
        if (m) {
            *p++ = ':';
            *p++ = (char)('0' + m / 10);
            *p++ = (char)('0' + m % 10);
        }
    }
    *p = '\0';
}

static int starts_with(const char *s, const char *prefix) {
    while (*prefix)
        if (*s++ != *prefix++)
            return 0;
    return 1;
}

int time_tz_parse(const char *s, int *minutes) {
    static const struct { const char *name; int min; } names[] = {
        { "UTC", 0 }, { "GMT", 0 }, { "KST", 540 }, { "JST", 540 }, { "CST", 480 }, { "IST", 330 },
        { "CET", 60 }, { "EST", -300 }, { "CDT", -300 }, { "PST", -480 }, { "PDT", -420 },
    };
    if (starts_with(s, "UTC") && (s[3] == '+' || s[3] == '-'))
        s += 3;                                          /* "UTC+9" 도 받는다 */
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (starts_with(s, names[i].name) && s[3] == '\0') {
            *minutes = names[i].min;
            return 0;
        }
    }
    int sign = 1;
    if (*s == '+')
        s++;
    else if (*s == '-') {
        sign = -1;
        s++;
    }
    if (*s < '0' || *s > '9')
        return -1;
    int digits = 0, v = 0;
    const char *p = s;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
        digits++;
    }
    int h, m = 0;
    if (*p == ':') {                                     /* +5:30 */
        h = v;
        p++;
        if (*p < '0' || *p > '9')
            return -1;
        while (*p >= '0' && *p <= '9')
            m = m * 10 + (*p++ - '0');
    } else if (digits <= 2) {                            /* +9 */
        h = v;
    } else if (digits == 4) {                            /* +0530 */
        h = v / 100;
        m = v % 100;
    } else {
        return -1;
    }
    if (*p != '\0' || h > 14 || m > 59)
        return -1;
    *minutes = sign * (h * 60 + m);
    return 0;
}

/* ---------------- 서식 ---------------- */

struct sink {
    char *out;
    size_t max, n;
};

static void put_ch(struct sink *s, char c) {
    if (s->n + 1 < s->max)
        s->out[s->n] = c;
    s->n++;
}

static void put_str(struct sink *s, const char *str) {
    while (*str)
        put_ch(s, *str++);
}

static void put_num(struct sink *s, int v, int width, char pad) {
    char t[12];
    int n = 0;
    unsigned u = (unsigned)(v < 0 ? -v : v);
    do {
        t[n++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u);
    if (v < 0)
        put_ch(s, '-');
    for (int i = n; i < width; i++)
        put_ch(s, pad);
    while (n)
        put_ch(s, t[--n]);
}

size_t time_strftime(char *out, size_t max, const char *fmt, uint32_t utc, int tz_minutes) {
    struct tm tm;
    uint32_t local = (uint32_t)((int32_t)utc + tz_minutes * 60);
    time_to_tm(local, &tm);
    char label[12];
    time_tz_label(label, tz_minutes);
    struct sink s = { out, max, 0 };

    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            put_ch(&s, *fmt);
            continue;
        }
        switch (*++fmt) {
        case 'Y': put_num(&s, tm.year, 4, '0'); break;
        case 'y': put_num(&s, tm.year % 100, 2, '0'); break;
        case 'm': put_num(&s, tm.mon + 1, 2, '0'); break;
        case 'd': put_num(&s, tm.mday, 2, '0'); break;
        case 'e': put_num(&s, tm.mday, 2, ' '); break;
        case 'H': put_num(&s, tm.hour, 2, '0'); break;
        case 'M': put_num(&s, tm.min, 2, '0'); break;
        case 'S': put_num(&s, tm.sec, 2, '0'); break;
        case 'I': put_num(&s, tm.hour % 12 == 0 ? 12 : tm.hour % 12, 2, '0'); break;
        case 'p': put_str(&s, tm.hour < 12 ? "AM" : "PM"); break;
        case 'a': put_str(&s, time_wday_name(tm.wday, 0)); break;
        case 'A': put_str(&s, time_wday_name(tm.wday, 1)); break;
        case 'b': put_str(&s, time_mon_name(tm.mon, 0)); break;
        case 'B': put_str(&s, time_mon_name(tm.mon, 1)); break;
        case 'j': put_num(&s, tm.yday + 1, 3, '0'); break;
        case 'F': put_num(&s, tm.year, 4, '0'); put_ch(&s, '-'); put_num(&s, tm.mon + 1, 2, '0');
                  put_ch(&s, '-'); put_num(&s, tm.mday, 2, '0'); break;
        case 'T': put_num(&s, tm.hour, 2, '0'); put_ch(&s, ':'); put_num(&s, tm.min, 2, '0');
                  put_ch(&s, ':'); put_num(&s, tm.sec, 2, '0'); break;
        case 'D': put_num(&s, tm.mon + 1, 2, '0'); put_ch(&s, '/'); put_num(&s, tm.mday, 2, '0');
                  put_ch(&s, '/'); put_num(&s, tm.year % 100, 2, '0'); break;
        case 'Z': put_str(&s, label); break;
        case 'z': {
            int a = tz_minutes < 0 ? -tz_minutes : tz_minutes;
            put_ch(&s, tz_minutes < 0 ? '-' : '+');
            put_num(&s, a / 60, 2, '0');
            put_num(&s, a % 60, 2, '0');
            break;
        }
        case 's': put_num(&s, (int)utc, 1, '0'); break;
        case 'n': put_ch(&s, '\n'); break;
        case 't': put_ch(&s, '\t'); break;
        case '%': put_ch(&s, '%'); break;
        case '\0': fmt--; break;
        default:  put_ch(&s, '%'); put_ch(&s, *fmt); break;
        }
    }
    if (max)
        out[s.n < max ? s.n : max - 1] = '\0';
    return s.n;
}

void time_fmt_ls(char *out, uint32_t mtime, uint32_t now, int tz_minutes) {
    if (mtime == 0) {
        for (int i = 0; i < 11; i++)
            out[i] = ' ';
        out[11] = '-';
        out[12] = '\0';
        return;
    }
    struct tm tm;
    time_to_tm((uint32_t)((int32_t)mtime + tz_minutes * 60), &tm);
    int recent = (mtime <= now + 3600u) && (now - mtime < 15778800u);      /* 약 6개월 */
    char *p = out;
    const char *mn = time_mon_name(tm.mon, 0);
    *p++ = mn[0]; *p++ = mn[1]; *p++ = mn[2];
    *p++ = ' ';
    *p++ = tm.mday >= 10 ? (char)('0' + tm.mday / 10) : ' ';
    *p++ = (char)('0' + tm.mday % 10);
    *p++ = ' ';
    if (recent) {
        *p++ = (char)('0' + tm.hour / 10); *p++ = (char)('0' + tm.hour % 10);
        *p++ = ':';
        *p++ = (char)('0' + tm.min / 10); *p++ = (char)('0' + tm.min % 10);
    } else {
        *p++ = ' ';
        *p++ = (char)('0' + tm.year / 1000 % 10); *p++ = (char)('0' + tm.year / 100 % 10);
        *p++ = (char)('0' + tm.year / 10 % 10); *p++ = (char)('0' + tm.year % 10);
    }
    *p = '\0';
}
