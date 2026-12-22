/* CMOS 실시간 시계(RTC). 포트 0x70 에 레지스터 번호를 쓰고 0x71 에서 값을 읽는다.
 * 값은 BCD(십진수를 4비트씩) 또는 이진수, 시간은 12/24시간제일 수 있어서 상태 레지스터 B 로 형식을 확인한다. */
#include "rtc.h"
#include "io.h"
#include "string.h"
#include "timeutil.h"

#define CMOS_ADDR 0x70
#define CMOS_DATA 0x71

static uint8_t cmos(uint8_t reg) {
    outb(CMOS_ADDR, reg);
    return inb(CMOS_DATA);
}

struct raw {
    uint8_t sec, min, hour, day, mon, year, century;
};

static void read_raw(struct raw *r) {
    for (int i = 0; i < 100000 && (cmos(0x0A) & 0x80); i++)
        ;                                          /* 상태 A 의 UIP: 시계가 갱신되는 중이면 기다린다 */
    r->sec = cmos(0x00);
    r->min = cmos(0x02);
    r->hour = cmos(0x04);
    r->day = cmos(0x07);
    r->mon = cmos(0x08);
    r->year = cmos(0x09);
    r->century = cmos(0x32);
}

static int bcd(int v) {
    return (v & 0x0F) + (v >> 4) * 10;
}

uint32_t rtc_read_epoch(void) {
    struct raw a, b;
    read_raw(&a);
    for (int i = 0; i < 5; i++) {                  /* 두 번 연속 같은 값이 나올 때까지 (갱신 도중 읽기 방지) */
        read_raw(&b);
        if (memcmp(&a, &b, sizeof(a)) == 0)
            break;
        a = b;
    }
    uint8_t sb = cmos(0x0B);
    int binary = sb & 0x04, h24 = sb & 0x02;

    int pm = a.hour & 0x80;                        /* 12시간제에서는 최상위 비트가 오후 표시 */
    a.hour &= 0x7F;
    int sec = binary ? a.sec : bcd(a.sec);
    int min = binary ? a.min : bcd(a.min);
    int hour = binary ? a.hour : bcd(a.hour);
    int day = binary ? a.day : bcd(a.day);
    int mon = binary ? a.mon : bcd(a.mon);
    int yy = binary ? a.year : bcd(a.year);
    int cent = binary ? a.century : bcd(a.century);
    if (!h24)
        hour = hour % 12 + (pm ? 12 : 0);

    struct tm tm;
    tm.sec = sec; tm.min = min; tm.hour = hour;
    tm.mday = day; tm.mon = mon - 1;
    tm.year = (cent >= 19 && cent <= 21) ? cent * 100 + yy : 2000 + yy;
    tm.wday = tm.yday = 0;
    return tm_to_time(&tm);
}
