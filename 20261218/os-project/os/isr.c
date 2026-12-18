#include "isr.h"
#include "pic.h"
#include "vga.h"
#include "task.h"
#include "syscall.h"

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

static uint32_t read_cr2(void) {
    uint32_t v;
    __asm__ volatile ("mov %%cr2, %0" : "=r"(v));    /* 페이지 폴트를 일으킨 주소 */
    return v;
}

/* CPU 예외. 사용자 프로그램이 낸 것이면 그 프로세스만 죽이고, 커널이 낸 것이면 시스템을 멈춘다. */
static void handle_exception(struct regs *r) {
    int user = (r->cs & 3) == 3;

    vga_set_color(VGA_WHITE, VGA_RED);
    if (user) {
        struct task *t = task_current();
        vga_puts("\nProcess ");
        vga_put_dec((uint32_t)t->id);
        vga_puts(" (");
        vga_puts(t->name);
        vga_puts(") killed: ");
    } else {
        vga_puts("\nEXCEPTION ");
        vga_put_dec(r->int_no);
        vga_puts(": ");
    }
    vga_puts(exception_names[r->int_no]);
    vga_puts("  eip=");
    vga_put_hex(r->eip);
    if (r->int_no == 14) {
        vga_puts("  addr=");
        vga_put_hex(read_cr2());
    } else {
        vga_puts("  err=");
        vga_put_hex(r->err_code);
    }

    if (!user) {
        for (;;)
            __asm__ volatile ("cli; hlt");
    }
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    vga_putc('\n');
    task_exit_code(128 + (int)r->int_no);
}

void isr_handler(struct regs *r) {
    if (r->int_no == 0x80) {
        syscall_handler(r);
    } else if (r->int_no < 32) {
        handle_exception(r);
    } else if (r->int_no < 48) {
        int irq = (int)r->int_no - 32;
        /* EOI 를 먼저 보낸다. 핸들러(타이머) 안에서 다른 태스크로 전환될 수 있는데,
         * 그때까지 EOI 가 늦어지면 PIC 가 이후 인터럽트를 계속 막기 때문이다. */
        pic_eoi(irq);
        if (irq_handlers[irq])
            irq_handlers[irq](r);
    }

    /* 사용자 모드로 돌아가기 직전: 종료 요청(Ctrl+C, kill)이 와 있으면 여기서 끝낸다.
     * 이 시점의 프로세스는 커널 락을 쥐고 있지 않으므로 안전하다. */
    if ((r->cs & 3) == 3 && task_killed())
        task_exit_code(130);
}
