#ifndef IRQ_H
#define IRQ_H
#include <stdint.h>

/* 인터럽트를 끄고 이전 플래그를 돌려준다. 선점형 스케줄러에서는 태스크가 아무 때나
 * 끊길 수 있으므로, 공유 자료구조(힙, 화면, 태스크 목록)를 만지는 동안 사용한다. */
static inline uint32_t irq_save(void) {
    uint32_t flags;
    __asm__ volatile ("pushf; pop %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void irq_restore(uint32_t flags) {
    __asm__ volatile ("push %0; popf" : : "r"(flags) : "memory", "cc");
}
#endif
