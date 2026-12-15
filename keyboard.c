#include <stdint.h>
#include "keyboard.h"
#include "isr.h"
#include "io.h"

#define KB_DATA 0x60
#define BUF_SIZE 256

/* 스캔코드 세트 1 -> ASCII (US 배열), 0x00~0x39 */
static const char map_normal[58] = {
    0, 27, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t', 'q','w','e','r','t','y','u','i','o','p','[',']', '\n',
    0, 'a','s','d','f','g','h','j','k','l',';','\'','`',
    0, '\\', 'z','x','c','v','b','n','m',',','.','/', 0,
    '*', 0, ' '
};
static const char map_shift[58] = {
    0, 27, '!','@','#','$','%','^','&','*','(',')','_','+', '\b',
    '\t', 'Q','W','E','R','T','Y','U','I','O','P','{','}', '\n',
    0, 'A','S','D','F','G','H','J','K','L',':','"','~',
    0, '|', 'Z','X','C','V','B','N','M','<','>','?', 0,
    '*', 0, ' '
};

static volatile uint8_t head, tail;     /* 링 버퍼 (256 = uint8_t 범위라 자동 순환) */
static volatile char buf[BUF_SIZE];
static int shift, caps, extended;

static void on_key(struct regs *r) {
    (void)r;
    uint8_t sc = inb(KB_DATA);

    if (sc == 0xE0) { extended = 1; return; }     /* 방향키 등 확장키는 무시 */
    if (extended)   { extended = 0; return; }

    if (sc & 0x80) {                              /* 키를 뗌 */
        uint8_t k = sc & 0x7F;
        if (k == 0x2A || k == 0x36) shift = 0;
        return;
    }
    if (sc == 0x2A || sc == 0x36) { shift = 1; return; }
    if (sc == 0x3A) { caps ^= 1; return; }        /* Caps Lock */
    if (sc >= sizeof(map_normal)) return;

    char c = shift ? map_shift[sc] : map_normal[sc];
    if (caps && c >= 'a' && c <= 'z') c = (char)(c - 32);
    else if (caps && c >= 'A' && c <= 'Z' && shift) c = (char)(c + 32);
    if (!c) return;

    if ((uint8_t)(head + 1) != tail) {            /* 버퍼가 안 찼으면 저장 */
        buf[head] = c;
        head++;
    }
}

void keyboard_init(void) {
    irq_register(1, on_key);                      /* IRQ1 = 키보드 */
}

char keyboard_getc(void) {
    for (;;) {
        __asm__ volatile ("cli");
        if (head != tail) {
            char c = buf[tail];
            tail++;
            __asm__ volatile ("sti");
            return c;
        }
        /* sti 직후 한 명령은 인터럽트가 안 걸리므로 sti;hlt 는 안전하다 */
        __asm__ volatile ("sti; hlt");
    }
}
