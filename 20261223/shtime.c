#include <stdint.h>
#include "shtime.h"
#include "clock.h"
#include "timeutil.h"
#include "task.h"
#include "string.h"
#include "vga.h"

static void err(const char *msg) {
    vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
    vga_puts(msg);
    vga_putc('\n');
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

static int parse_num(const char **p, int *v) {
    if (**p < '0' || **p > '9')
        return -1;
    int x = 0;
    while (**p >= '0' && **p <= '9')
        x = x * 10 + (*(*p)++ - '0');
    *v = x;
    return 0;
}

/* "YYYY-MM-DD", "YYYY-MM-DD HH:MM", "YYYY-MM-DD HH:MM:SS" */
static int parse_datetime(const char *s, uint32_t *epoch_local) {
    int y, mo, d, h = 0, mi = 0, se = 0;
    if (parse_num(&s, &y) || *s++ != '-' || parse_num(&s, &mo) || *s++ != '-' || parse_num(&s, &d))
        return -1;
    while (*s == ' ')
        s++;
    if (*s) {
        if (parse_num(&s, &h) || *s++ != ':' || parse_num(&s, &mi))
            return -1;
        if (*s == ':') {
            s++;
            if (parse_num(&s, &se))
                return -1;
        }
    }
    if (*s || y < 1970 || y > 2105 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 59)
        return -1;
    struct tm tm = { se, mi, h, d, mo - 1, y, 0, 0 }, back;
    uint32_t t = tm_to_time(&tm);
    time_to_tm(t, &back);
    if (back.mday != d || back.mon != mo - 1)            /* 2월 30일 같은 없는 날짜 */
        return -1;
    *epoch_local = t;
    return 0;
}

/* date [-u] [+형식]   date -s "YYYY-MM-DD HH:MM:SS" */
void cmd_date(int argc, char **argv) {
    int utc_mode = 0;
    char fmt[64] = "%a %b %e %H:%M:%S %Z %Y";
    char setstr[48];
    int do_set = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0) {
            utc_mode = 1;
        } else if (strcmp(argv[i], "-s") == 0) {
            do_set = 1;
            setstr[0] = '\0';
            for (int k = i + 1; k < argc; k++) {              /* 따옴표가 없으니 나머지 인자를 공백으로 이어 붙인다 */
                if (strlen(setstr) + strlen(argv[k]) + 2 >= sizeof(setstr))
                    break;
                if (setstr[0])
                    strcat_s(setstr, " ");
                strcat_s(setstr, argv[k]);
            }
            break;
        } else if (argv[i][0] == '+') {
            fmt[0] = '\0';
            for (int k = i; k < argc; k++) {
                const char *part = argv[k] + (k == i ? 1 : 0);
                if (strlen(fmt) + strlen(part) + 2 >= sizeof(fmt))
                    break;
                if (k > i)
                    strcat_s(fmt, " ");
                strcat_s(fmt, part);
            }
            break;
        } else {
            vga_puts("usage: date [-u] [+FORMAT]   |   date -s \"YYYY-MM-DD HH:MM:SS\"\n");
            return;
        }
    }
    int tz = utc_mode ? 0 : clock_tz();

    if (do_set) {
        uint32_t local;
        if (parse_datetime(setstr, &local) < 0) {
            err("date: invalid date (use YYYY-MM-DD HH:MM:SS)");
            return;
        }
        clock_set((uint32_t)((int32_t)local - tz * 60));       /* 입력은 현재 시간대의 시각으로 해석 */
    }
    char buf[128];
    time_strftime(buf, sizeof(buf), fmt, clock_now(), tz);
    vga_puts(buf);
    vga_putc('\n');
}

void cmd_tz(int argc, char **argv) {
    char label[16];
    if (argc < 2) {
        time_tz_label(label, clock_tz());
        vga_puts("Timezone: ");
        vga_puts(label);
        vga_puts("   (change: tz +9 | tz -5 | tz +5:30 | tz KST | tz UTC)\n");
        return;
    }
    int m;
    if (time_tz_parse(argv[1], &m) < 0) {
        err("tz: invalid timezone (examples: +9, -5, +5:30, KST, UTC)");
        return;
    }
    clock_set_tz(m);
    time_tz_label(label, m);
    vga_puts("Timezone set to ");
    vga_puts(label);
    if (clock_save_tz() == 0)
        vga_puts(" (saved to /etc/timezone)\n");
    else
        vga_puts(" (could not save to /etc/timezone)\n");
}

void cmd_sleep(int argc, char **argv) {
    if (argc < 2) {
        vga_puts("usage: sleep <seconds>\n");
        return;
    }
    uint32_t sec = 0;
    for (const char *p = argv[1]; *p; p++) {
        if (*p < '0' || *p > '9' || sec > 3600) {
            err("sleep: invalid number of seconds (0-3600)");
            return;
        }
        sec = sec * 10 + (uint32_t)(*p - '0');
    }
    if (sec > 3600) {
        err("sleep: at most 3600 seconds");
        return;
    }
    task_sleep(sec * 1000);
}
