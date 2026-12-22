#ifndef VGA_H
#define VGA_H
#include <stdint.h>

enum vga_color {
    VGA_BLACK, VGA_BLUE, VGA_GREEN, VGA_CYAN, VGA_RED, VGA_MAGENTA,
    VGA_BROWN, VGA_LIGHT_GREY, VGA_DARK_GREY, VGA_LIGHT_BLUE,
    VGA_LIGHT_GREEN, VGA_LIGHT_CYAN, VGA_LIGHT_RED, VGA_LIGHT_MAGENTA,
    VGA_YELLOW, VGA_WHITE
};

void vga_init(void);
void vga_clear(void);
void vga_set_color(enum vga_color fg, enum vga_color bg);
void vga_status(const char *s);   /* 맨 윗줄 상태 표시줄 */
void vga_gotoxy(int x, int y);    /* 커서 이동 (y 는 1~24) */
void vga_putat(int x, int y, const char *s, int len, uint8_t attr);   /* 스크롤/커서 없이 직접 그리기 */
void vga_putc(char c);
void vga_puts(const char *s);
void vga_put_dec(uint32_t v);
void vga_put_hex(uint32_t v);   /* 0x 접두사 포함 8자리 */
void vga_put_hex64(uint64_t v); /* 0x 접두사 포함 16자리 */
#endif
