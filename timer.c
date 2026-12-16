/* PIT(8253/8254) 채널 0을 주기 인터럽트(IRQ0)로 설정한다. */
#include "timer.h"
#include "isr.h"
#include "io.h"
#include "task.h"

#define PIT_BASE_HZ 1193182u

static volatile uint32_t ticks;

static void on_timer(struct regs *r) {
    (void)r;
    ticks++;
    task_tick();                     /* 매 틱마다 스케줄러 호출 = 선점 */
}

void timer_init(uint32_t hz) {
    uint32_t divisor = PIT_BASE_HZ / hz;
    outb(0x43, 0x36);                /* 채널 0, 하위/상위 바이트 순서, 모드 3 */
    outb(0x40, (uint8_t)(divisor & 0xFF));
    outb(0x40, (uint8_t)(divisor >> 8));
    irq_register(0, on_timer);
}

uint32_t timer_ticks(void) {
    return ticks;
}
