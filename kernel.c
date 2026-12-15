#include "vga.h"

void kmain(void) {
    vga_init();

    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_puts("Kernel started (C, 32-bit protected mode)\n");

    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    vga_puts("kmain address : ");
    vga_put_hex((uint32_t)kmain);
    vga_putc('\n');

    vga_set_color(VGA_YELLOW, VGA_BLACK);
    vga_puts("Next: IDT, PIC, keyboard driver\n");
}
