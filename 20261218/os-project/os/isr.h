#ifndef ISR_H
#define ISR_H
#include <stdint.h>

/* isr_common 이 스택에 쌓아둔 레지스터 모양 (쌓인 순서의 역순) */
struct regs {
    uint32_t gs, fs, es, ds;
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;   /* pusha */
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags;                          /* CPU가 자동으로 push */
    uint32_t useresp, ss;                              /* ring 3 에서 온 경우에만 유효 */
};

typedef void (*irq_handler_t)(struct regs *r);

void irq_register(int irq, irq_handler_t handler);   /* 등록하면서 IRQ 마스크도 해제 */
#endif
