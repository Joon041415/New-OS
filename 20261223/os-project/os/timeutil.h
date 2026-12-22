#ifndef TIMEUTIL_H
#define TIMEUTIL_H
/* 커널과 사용자 프로그램이 함께 쓰는 날짜/시간 계산. 표준 라이브러리 없이 동작한다.
 * 시각은 "1970-01-01 00:00:00 UTC 부터 지난 초"(유닉스 시간)로 다룬다. (32비트: 2106년까지) */
#include <stdint.h>
#include <stddef.h>

struct tm {
    int sec, min, hour;
    int mday;          /* 1~31 */
    int mon;           /* 0~11 */
    int year;          /* 2026 처럼 전체 연도 */
    int wday;          /* 0=일요일 */
    int yday;          /* 0~365 */
};

void     time_to_tm(uint32_t t, struct tm *tm);          /* 초 -> 달력 */
uint32_t tm_to_time(const struct tm *tm);                /* 달력 -> 초 */
const char *time_wday_name(int wday, int full);          /* "Sun" / "Sunday" */
const char *time_mon_name(int mon, int full);            /* "Jan" / "January" */

/* 시간대: 분 단위 오프셋(+9시간 = 540) <-> 문자열 */
void     time_tz_label(char *out, int minutes);          /* "UTC", "UTC+9", "UTC-5", "UTC+5:30" */
int      time_tz_parse(const char *s, int *minutes);     /* "+9" "-5" "+5:30" "+0900" "UTC" "KST" 등. 0=성공 */

/* strftime 의 부분 집합: %Y %y %m %d %e %H %M %S %I %p %a %A %b %B %j %F %T %D %Z %z %s %n %t %% */
size_t   time_strftime(char *out, size_t max, const char *fmt, uint32_t utc, int tz_minutes);

/* ls -l 용 12글자 표기. 최근 6개월 이내면 "Dec 20 14:03", 아니면 "Dec  5  2026". mtime 이 0 이면 "-" */
void     time_fmt_ls(char *out13, uint32_t mtime_utc, uint32_t now_utc, int tz_minutes);
#endif
