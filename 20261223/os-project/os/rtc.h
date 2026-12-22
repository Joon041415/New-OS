#ifndef RTC_H
#define RTC_H
#include <stdint.h>
uint32_t rtc_read_epoch(void);      /* 메인보드의 시계(CMOS RTC)를 읽어 UTC 유닉스 시간으로 */
#endif
