#include "isr.h"
#include "pic.h"
#include "vga.h"

static irq_handler_t irq_handlers[16];

static const char *exception_names[32] = {
    "Divide Error", "Debug", "NMI", "Breakpoint", "Overflow", "Bound Range",
    "Invalid Opcode", "Device Not Available", "Double Fault", "Coprocessor Overrun",
    "Invalid TSS", "Segment Not Present", "Stack Fault", "General Protection",
    "Page Fault", "Reserved", "x87 FPU Error", "Alignment Check", "Machine Check",
    "SIMD FP Exception", "Virtualization", "Control Protection", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved", "Reserved", "Hypervisor Injection",
    "VMM Communication", "Security Exception", "Reserved"
};

void irq_register(int irq, irq_handler_t handler) {
    irq_handlers[irq] = handler;
    pic_unmask(irq);
}

void isr_handler(struct regs *r) {
    if (r->int_no < 32) {
        /* CPU 예외: 지금은 정보만 찍고 멈춘다 */
        vga_set_color(VGA_WHITE, VGA_RED);
        vga_puts("\nEXCEPTION ");
        vga_put_dec(r->int_no);
        vga_puts(": ");
        vga_puts(exception_names[r->int_no]);
        vga_puts("  eip=");
        vga_put_hex(r->eip);
        vga_puts("  err=");
        vga_put_hex(r->err_code);
        for (;;)
            __asm__ volatile ("cli; hlt");
    }

    int irq = (int)r->int_no - 32;
    /* EOI 를 먼저 보낸다. 핸들러(타이머) 안에서 다른 태스크로 전환될 수 있는데,
     * 그때까지 EOI 가 늦어지면 PIC 가 이후 인터럽트를 계속 막기 때문이다.
     * 핸들러 실행 중에는 IF=0 이라 중첩 인터럽트는 걸리지 않는다. */
    pic_eoi(irq);
    if (irq_handlers[irq])
        irq_handlers[irq](r);
}
