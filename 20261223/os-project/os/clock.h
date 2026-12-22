#ifndef CLOCK_H
#define CLOCK_H
#include <stdint.h>

/* 시스템 시계: 부팅할 때 RTC 를 한 번 읽고, 그 뒤로는 타이머 틱으로 흘러간다.
 * 내부 시각은 항상 UTC. 화면에 보여줄 때만 시간대(tz) 오프셋을 더한다. */
void     clock_init(void);
uint32_t clock_now(void);                  /* UTC 유닉스 시간(초) */
void     clock_set(uint32_t utc);          /* 시스템 시계 맞추기 (RTC 는 건드리지 않는다) */
int      clock_tz(void);                   /* 시간대(분) */
void     clock_set_tz(int minutes);
int      clock_load_tz(void);              /* /etc/timezone 읽기. 0=성공 */
int      clock_save_tz(void);              /* /etc/timezone 쓰기. 0=성공 */
#endif
