/* 커널이 직접 만드는 GDT.
 *   0x08 커널 코드   0x10 커널 데이터      (ring 0)
 *   0x18 사용자 코드 0x20 사용자 데이터    (ring 3)
 *   0x28 TSS : ring 3 -> ring 0 으로 들어올 때 CPU 가 읽는 "커널 스택 위치" 표 */
#include "gdt.h"
#include "string.h"

struct gdt_entry {
    uint16_t limit_lo;
    uint16_t base_lo;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  gran;
    uint8_t  base_hi;
} __attribute__((packed));

struct gdt_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

struct tss {
    uint32_t prev;
    uint32_t esp0;                /* ring 0 스택 포인터 */
    uint32_t ss0;                 /* ring 0 스택 세그먼트 */
    uint32_t unused[22];
    uint16_t trap;
    uint16_t iomap;               /* I/O 비트맵 시작. TSS 크기와 같으면 "비트맵 없음" = 포트 접근 전부 금지 */
} __attribute__((packed));

_Static_assert(sizeof(struct tss) == 104, "TSS must be 104 bytes");

static struct gdt_entry gdt[6];
static struct tss tss;

static void set(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    gdt[i].limit_lo = (uint16_t)(limit & 0xFFFF);
    gdt[i].base_lo  = (uint16_t)(base & 0xFFFF);
    gdt[i].base_mid = (uint8_t)((base >> 16) & 0xFF);
    gdt[i].access   = access;
    gdt[i].gran     = (uint8_t)(((limit >> 16) & 0x0F) | (gran & 0xF0));
    gdt[i].base_hi  = (uint8_t)((base >> 24) & 0xFF);
}

void gdt_init(void) {
    set(0, 0, 0, 0, 0);
    set(1, 0, 0xFFFFF, 0x9A, 0xC0);          /* 커널 코드: present, ring0, 실행/읽기 */
    set(2, 0, 0xFFFFF, 0x92, 0xC0);          /* 커널 데이터 */
    set(3, 0, 0xFFFFF, 0xFA, 0xC0);          /* 사용자 코드: ring3 */
    set(4, 0, 0xFFFFF, 0xF2, 0xC0);          /* 사용자 데이터: ring3 */

    memset(&tss, 0, sizeof(tss));
    tss.ss0 = SEL_KDATA;
    tss.esp0 = 0x90000;
    tss.iomap = sizeof(tss);
    set(5, (uint32_t)&tss, sizeof(tss) - 1, 0x89, 0x00);   /* 사용 가능한 32비트 TSS */

    struct gdt_ptr p = { sizeof(gdt) - 1, (uint32_t)gdt };
    __asm__ volatile (
        "lgdt %0\n\t"
        "mov $0x10, %%ax\n\t"
        "mov %%ax, %%ds\n\t"
        "mov %%ax, %%es\n\t"
        "mov %%ax, %%fs\n\t"
        "mov %%ax, %%gs\n\t"
        "mov %%ax, %%ss\n\t"
        "ljmp $0x08, $1f\n\t"                /* CS 를 새 GDT 기준으로 다시 로드 */
        "1:\n\t"
        "mov $0x28, %%ax\n\t"
        "ltr %%ax\n\t"
        : : "m"(p) : "eax", "memory");
}

void tss_set_kstack(uint32_t esp0) {
    tss.esp0 = esp0;
}
