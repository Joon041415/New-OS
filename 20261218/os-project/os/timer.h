#ifndef TIMER_H
#define TIMER_H
#include <stdint.h>

#define TIMER_HZ 100                 /* 1틱 = 10ms */

void     timer_init(uint32_t hz);
uint32_t timer_ticks(void);          /* 부팅 후 지난 틱 수 */
#endif
