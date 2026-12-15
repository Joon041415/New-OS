#include "memmap.h"

#define MEMMAP_COUNT_ADDR  0x500
#define MEMMAP_ENTRY_ADDR  0x504

/* 0x500 같은 낮은 주소는 컴파일러가 "널 포인터 근처"라고 오해해 경고/최적화를 하므로,
 * 빈 asm으로 값을 가려서 의도된 물리 주소 접근임을 알려준다. */
static const void *phys(uintptr_t addr) {
    __asm__ ("" : "+r"(addr));
    return (const void *)addr;
}

int memmap_count(void) {
    return (int)*(const volatile uint32_t *)phys(MEMMAP_COUNT_ADDR);
}

const struct e820_entry *memmap_entry(int i) {
    return (const struct e820_entry *)phys(MEMMAP_ENTRY_ADDR) + i;
}
