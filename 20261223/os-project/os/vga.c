#include "vga.h"
#include "io.h"
#include "irq.h"

#define VGA_MEM ((volatile uint16_t *)0xB8000)
#define COLS 80
#define ROWS 25
#define TOP_ROW 1                    /* 0번 줄은 상태 표시줄 전용, 스크롤/clear 에서 제외 */

static int cur_x;
static int cur_y = TOP_ROW;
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

static void fill_from(int row) {
    for (int i = row * COLS; i < ROWS * COLS; i++)
        VGA_MEM[i] = cell(' ');
}

static void scroll(void) {
    for (int i = TOP_ROW * COLS; i < (ROWS - 1) * COLS; i++)
        VGA_MEM[i] = VGA_MEM[i + COLS];
    for (int i = (ROWS - 1) * COLS; i < ROWS * COLS; i++)
        VGA_MEM[i] = cell(' ');
    cur_y = ROWS - 1;
}

void vga_clear(void) {
    uint32_t f = irq_save();
    fill_from(TOP_ROW);
    cur_x = 0;
    cur_y = TOP_ROW;
    update_cursor();
    irq_restore(f);
}

void vga_init(void) {
    color = 0x07;
    fill_from(0);
    vga_clear();
}

void vga_set_color(enum vga_color fg, enum vga_color bg) {
    color = (uint8_t)(fg | (bg << 4));
}

/* 맨 윗줄에 검정 글씨/회색 배경으로 한 줄을 쓴다. 커서와 스크롤에는 영향 없음. */
void vga_status(const char *s) {
    uint16_t attr = (uint16_t)(0x70 << 8);
    int i = 0;
    for (; i < COLS && s[i]; i++)
        VGA_MEM[i] = attr | (uint8_t)s[i];
    for (; i < COLS; i++)
        VGA_MEM[i] = attr | ' ';
}

void vga_gotoxy(int x, int y) {
    if (x < 0) x = 0;
    if (x >= COLS) x = COLS - 1;
    if (y < TOP_ROW) y = TOP_ROW;
    if (y >= ROWS) y = ROWS - 1;
    uint32_t f = irq_save();
    cur_x = x;
    cur_y = y;
    update_cursor();
    irq_restore(f);
}

/* 편집기처럼 화면을 통째로 다시 그리는 프로그램용: 커서와 스크롤에 영향 없이 한 줄의 일부를 쓴다 */
void vga_putat(int x, int y, const char *s, int len, uint8_t attr) {
    if (y < TOP_ROW || y >= ROWS || x < 0 || x >= COLS || len <= 0)
        return;
    if (x + len > COLS)
        len = COLS - x;
    for (int i = 0; i < len; i++)
        VGA_MEM[y * COLS + x + i] = (uint16_t)(attr << 8) | (uint8_t)s[i];
}

static void putc_locked(char c) {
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

/* 여러 태스크가 동시에 출력해도 커서/화면이 꼬이지 않도록 한 글자(문자열)씩 보호 */
void vga_putc(char c) {
    uint32_t f = irq_save();
    putc_locked(c);
    irq_restore(f);
}

void vga_puts(const char *s) {
    uint32_t f = irq_save();
    while (*s)
        putc_locked(*s++);
    irq_restore(f);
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
    uint32_t f = irq_save();
    while (i > 0)
        putc_locked(buf[--i]);
    irq_restore(f);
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
