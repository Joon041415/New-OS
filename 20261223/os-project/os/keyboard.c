#include <stdint.h>
#include "keyboard.h"
#include "isr.h"
#include "io.h"
#include "irq.h"
#include "task.h"
#include "vga.h"
#include "abi.h"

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
static int shift, caps, extended, ctrl;

static void on_key(struct regs *r) {
    (void)r;
    uint8_t sc = inb(KB_DATA);

    if (sc == 0xE0) { extended = 1; return; }     /* 확장키(방향키 등)는 0xE0 다음에 코드가 온다 */
    if (extended) {
        extended = 0;
        if (sc & 0x80)                            /* 뗌: 무시 */
            return;
        int code = 0;
        switch (sc) {
        case 0x48: code = KEY_UP;    break;
        case 0x50: code = KEY_DOWN;  break;
        case 0x4B: code = KEY_LEFT;  break;
        case 0x4D: code = KEY_RIGHT; break;
        case 0x47: code = KEY_HOME;  break;
        case 0x4F: code = KEY_END;   break;
        case 0x53: code = KEY_DEL;   break;
        case 0x49: code = KEY_PGUP;  break;
        case 0x51: code = KEY_PGDN;  break;
        }
        if (code && (uint8_t)(head + 1) != tail) {
            buf[head] = (char)code;
            head++;
        }
        return;
    }

    if (sc & 0x80) {                              /* 키를 뗌 */
        uint8_t k = sc & 0x7F;
        if (k == 0x2A || k == 0x36) shift = 0;
        if (k == 0x1D) ctrl = 0;
        return;
    }
    if (sc == 0x2A || sc == 0x36) { shift = 1; return; }
    if (sc == 0x1D) { ctrl = 1; return; }
    if (ctrl && sc == 0x2E) {                     /* Ctrl+C: 실행 중인 사용자 프로그램 중단 */
        if (task_interrupt_foreground())
            vga_puts("^C\n");
        return;
    }
    if (sc == 0x3A) { caps ^= 1; return; }        /* Caps Lock */
    if (sc >= sizeof(map_normal)) return;

    char c = shift ? map_shift[sc] : map_normal[sc];
    if (caps && c >= 'a' && c <= 'z') c = (char)(c - 32);
    else if (caps && c >= 'A' && c <= 'Z' && shift) c = (char)(c + 32);
    if (!c) return;
    if (ctrl && c >= 'a' && c <= 'z')             /* Ctrl+글자: 1~26 (Ctrl+S=0x13, Ctrl+X=0x18) */
        c = (char)(c - 'a' + 1);

    if ((uint8_t)(head + 1) != tail) {            /* 버퍼가 안 찼으면 저장 */
        buf[head] = c;
        head++;
    }
}

void keyboard_init(void) {
    irq_register(1, on_key);                      /* IRQ1 = 키보드 */
}

/* 링 버퍼에서 한 글자 꺼내기. 비었으면 -1. 인터럽트가 꺼진 상태에서 호출한다. */
static int pop_char(void) {
    if (head == tail)
        return -1;
    char c = buf[tail];
    tail++;
    return (unsigned char)c;
}

char keyboard_getc(void) {
    for (;;) {
        __asm__ volatile ("cli");
        int c = pop_char();
        if (c >= 0) {
            __asm__ volatile ("sti");
            return (char)c;
        }
        /* sti 직후 한 명령은 인터럽트가 안 걸리므로 sti;hlt 는 안전하다 */
        __asm__ volatile ("sti; hlt");
    }
}

/* 사용자 프로그램용: 종료 요청(Ctrl+C, kill)이 오면 기다리다 말고 -1 을 돌려준다 */
int keyboard_getc_user(void) {
    for (;;) {
        __asm__ volatile ("cli");
        int c = pop_char();
        if (c >= 0) {
            __asm__ volatile ("sti");
            return c;
        }
        if (task_killed()) {
            __asm__ volatile ("sti");
            return -1;
        }
        __asm__ volatile ("sti; hlt");
    }
}

int keyboard_try_getc(void) {
    uint32_t f = irq_save();
    int c = pop_char();
    irq_restore(f);
    return c;
}

void keyboard_flush(void) {
    uint32_t f = irq_save();
    tail = head;
    irq_restore(f);
}
