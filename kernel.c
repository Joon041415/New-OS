#include "vga.h"
#include "idt.h"
#include "pic.h"
#include "keyboard.h"

void kmain(void) {
    vga_init();

    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_puts("Kernel started (C, 32-bit protected mode)\n");

    idt_init();
    pic_init();
    keyboard_init();
    __asm__ volatile ("sti");               /* 이제부터 인터럽트 수신 */

    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    vga_puts("IDT, PIC, keyboard ready. Type something:\n> ");

    for (;;)
        vga_putc(keyboard_getc());          /* 입력한 글자를 화면에 에코 */
}
