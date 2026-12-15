#include "vga.h"
#include "idt.h"
#include "pic.h"
#include "keyboard.h"
#include "pmm.h"
#include "heap.h"
#include "shell.h"

void kmain(void) {
    vga_init();

    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_puts("Kernel started (C, 32-bit protected mode)\n");

    idt_init();
    pic_init();
    keyboard_init();

    pmm_init();
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    if (heap_init() == 0) {
        vga_puts("Memory: ");
        vga_put_dec(pmm_free_frames() / 256);       /* 256프레임 = 1MB */
        vga_puts(" MB free, heap 1 MB ready\n");
    } else {
        vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
        vga_puts("Memory: heap init failed (not enough RAM)\n");
        vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    }

    __asm__ volatile ("sti");               /* 이제부터 인터럽트 수신 */

    vga_puts("IDT, PIC, keyboard ready. Type 'help' for commands.\n\n");
    shell_run();
}
