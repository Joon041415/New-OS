#include "ulib.h"

/* date [-u] [+형식]: 현재 날짜와 시각. 시간대는 `tz` 명령으로 정한다.
 *   date               Sun Dec 20 23:03:22 UTC+9 2026
 *   date +%F           2026-12-20
 *   date -u +%T        14:03:22 (UTC)
 * 시계를 맞추는 것(date -s)은 쉘 내장 명령으로만 가능하다. */
int main(int argc, char **argv) {
    int utc_mode = 0;
    char fmt[64] = "%a %b %e %H:%M:%S %Z %Y";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0) {
            utc_mode = 1;
        } else if (argv[i][0] == '+') {
            size_t n = 0;
            fmt[0] = 0;
            for (int k = i; k < argc; k++) {              /* 따옴표가 없으니 나머지를 공백으로 이어 붙인다 */
                const char *part = argv[k] + (k == i ? 1 : 0);
                size_t pl = strlen(part);
                if (n + pl + 2 >= sizeof(fmt))
                    break;
                if (k > i)
                    fmt[n++] = ' ';
                memcpy(fmt + n, part, pl);
                n += pl;
                fmt[n] = 0;
            }
            break;
        } else {
            eprintf("usage: date [-u] [+FORMAT]\n");
            return 1;
        }
    }
    unsigned utc;
    int tz;
    if (get_time(&utc, &tz) < 0) {
        eprintf("date: cannot read the clock\n");
        return 1;
    }
    char buf[128];
    time_strftime(buf, sizeof(buf), fmt, utc, utc_mode ? 0 : tz);
    printf("%s\n", buf);
    return 0;
}
