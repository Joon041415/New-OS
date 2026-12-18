#include "pic.h"
#include "io.h"

#define PIC1_CMD  0x20
#define PIC1_DATA 0x21
#define PIC2_CMD  0xA0
#define PIC2_DATA 0xA1

static void io_wait(void) { outb(0x80, 0); }

void pic_init(void) {
    outb(PIC1_CMD, 0x11);  io_wait();   /* 초기화 시작 (ICW1) */
    outb(PIC2_CMD, 0x11);  io_wait();
    outb(PIC1_DATA, 0x20); io_wait();   /* 마스터 벡터 오프셋 = 32 */
    outb(PIC2_DATA, 0x28); io_wait();   /* 슬레이브 벡터 오프셋 = 40 */
    outb(PIC1_DATA, 0x04); io_wait();   /* 마스터: IRQ2에 슬레이브 연결 */
    outb(PIC2_DATA, 0x02); io_wait();
    outb(PIC1_DATA, 0x01); io_wait();   /* 8086 모드 */
    outb(PIC2_DATA, 0x01); io_wait();
    outb(PIC1_DATA, 0xFF);              /* 전부 마스크(차단) */
    outb(PIC2_DATA, 0xFF);
}

void pic_unmask(int irq) {
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;
    if (irq >= 8) { irq -= 8; pic_unmask(2); }   /* 슬레이브 쓰려면 IRQ2도 열어야 함 */
    outb(port, (uint8_t)(inb(port) & ~(1 << irq)));
}

void pic_mask(int irq) {
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;
    if (irq >= 8) irq -= 8;
    outb(port, (uint8_t)(inb(port) | (1 << irq)));
}

void pic_eoi(int irq) {
    if (irq >= 8) outb(PIC2_CMD, 0x20);
    outb(PIC1_CMD, 0x20);
}
