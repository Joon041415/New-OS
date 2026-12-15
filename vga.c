#include "vga.h"
#include "io.h"

#define VGA_MEM ((volatile uint16_t *)0xB8000)
#define COLS 80
#define ROWS 25

static int cur_x;
static int cur_y;
static uint8_t color = 0x07;

static uint16_t cell(char c) {
    return (uint16_t)(color << 8) | (uint8_t)c;
}

/* 깜박이는 하드웨어 커서를 현재 위치로 이동 (VGA CRT 컨트롤러 포트 0x3D4/0x3D5) */
static void update_cursor(void) {
    uint16_t pos = (uint16_t)(cur_y * COLS + cur_x);
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)(pos >> 8));
}

static void scroll(void) {
    for (int i = 0; i < (ROWS - 1) * COLS; i++)
        VGA_MEM[i] = VGA_MEM[i + COLS];
    for (int i = (ROWS - 1) * COLS; i < ROWS * COLS; i++)
        VGA_MEM[i] = cell(' ');
    cur_y = ROWS - 1;
}

void vga_clear(void) {
    for (int i = 0; i < ROWS * COLS; i++)
        VGA_MEM[i] = cell(' ');
    cur_x = 0;
    cur_y = 0;
    update_cursor();
}

void vga_init(void) {
    color = 0x07;
    vga_clear();
}

void vga_set_color(enum vga_color fg, enum vga_color bg) {
    color = (uint8_t)(fg | (bg << 4));
}

void vga_putc(char c) {
    if (c == '\n') {
        cur_x = 0;
        cur_y++;
    } else if (c == '\r') {
        cur_x = 0;
    } else if (c == '\b') {
        if (cur_x > 0) {
            cur_x--;
            VGA_MEM[cur_y * COLS + cur_x] = cell(' ');
        }
    } else if (c == '\t') {
        cur_x = (cur_x + 8) & ~7;
    } else {
        VGA_MEM[cur_y * COLS + cur_x] = cell(c);
        cur_x++;
    }
    if (cur_x >= COLS) {
        cur_x = 0;
        cur_y++;
    }
    if (cur_y >= ROWS)
        scroll();
    update_cursor();
}

void vga_puts(const char *s) {
    while (*s)
        vga_putc(*s++);
}

void vga_put_dec(uint32_t v) {
    char buf[11];
    int i = 0;
    if (v == 0)
        buf[i++] = '0';
    while (v > 0) {
        buf[i++] = (char)('0' + v % 10);
        v /= 10;
    }
    while (i > 0)
        vga_putc(buf[--i]);
}

static void put_hex_digits(uint32_t v) {
    for (int shift = 28; shift >= 0; shift -= 4)
        vga_putc("0123456789ABCDEF"[(v >> shift) & 0xF]);
}

void vga_put_hex(uint32_t v) {
    vga_puts("0x");
    put_hex_digits(v);
}

void vga_put_hex64(uint64_t v) {
    vga_puts("0x");
    put_hex_digits((uint32_t)(v >> 32));
    put_hex_digits((uint32_t)v);
}
