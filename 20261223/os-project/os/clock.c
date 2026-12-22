#include "clock.h"
#include "rtc.h"
#include "timer.h"
#include "timeutil.h"
#include "fs.h"
#include "string.h"

#define TZ_FILE "/etc/timezone"

static uint32_t base_epoch;                /* 기준 시각(UTC 초) */
static uint32_t base_tick;                 /* 그때의 타이머 틱 */
static int tz_minutes;

void clock_init(void) {
    base_epoch = rtc_read_epoch();
    base_tick = timer_ticks();
}

uint32_t clock_now(void) {
    return base_epoch + (timer_ticks() - base_tick) / TIMER_HZ;
}

void clock_set(uint32_t utc) {
    base_epoch = utc;
    base_tick = timer_ticks();
}

int  clock_tz(void) { return tz_minutes; }
void clock_set_tz(int minutes) { tz_minutes = minutes; }

int clock_load_tz(void) {
    char buf[32];
    int n = fs_read(TZ_FILE, buf, sizeof(buf) - 1);
    if (n <= 0)
        return -1;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' '))
        n--;
    buf[n] = '\0';
    int m;
    if (time_tz_parse(buf, &m) != 0)
        return -1;
    tz_minutes = m;
    return 0;
}

int clock_save_tz(void) {
    char buf[16];
    time_tz_label(buf, tz_minutes);
    size_t n = strlen(buf);
    buf[n++] = '\n';
    return fs_write(TZ_FILE, buf, (uint32_t)n) < 0 ? -1 : 0;
}
