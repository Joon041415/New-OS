#ifndef MEMMAP_H
#define MEMMAP_H
#include <stdint.h>

#define E820_USABLE 1

/* stage2.asm 이 BIOS(INT 15h/E820)에서 받아 0x500 부근에 적어둔 구간 정보 */
struct e820_entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;       /* 1=사용 가능, 2=예약, 3=ACPI 회수, 4=ACPI NVS, 5=불량 */
    uint32_t acpi;
} __attribute__((packed));

int memmap_count(void);
const struct e820_entry *memmap_entry(int i);
#endif
