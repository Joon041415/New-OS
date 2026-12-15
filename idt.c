#include <stdint.h>
#include "idt.h"

#define IDT_SIZE   256
#define KERNEL_CS  0x08       /* stage2.asm의 GDT 코드 세그먼트 */
#define GATE_FLAGS 0x8E       /* present, ring 0, 32비트 인터럽트 게이트 */

struct idt_entry {
    uint16_t base_lo;
    uint16_t sel;
    uint8_t  zero;
    uint8_t  flags;
    uint16_t base_hi;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static struct idt_entry idt[IDT_SIZE];
extern uint32_t isr_stub_table[];       /* interrupt.asm */

static void set_gate(int n, uint32_t handler) {
    idt[n].base_lo = (uint16_t)(handler & 0xFFFF);
    idt[n].sel     = KERNEL_CS;
    idt[n].zero    = 0;
    idt[n].flags   = GATE_FLAGS;
    idt[n].base_hi = (uint16_t)(handler >> 16);
}

void idt_init(void) {
    for (int i = 0; i < 48; i++)
        set_gate(i, isr_stub_table[i]);

    struct idt_ptr p = { sizeof(idt) - 1, (uint32_t)idt };
    __asm__ volatile ("lidt %0" : : "m"(p));
}
