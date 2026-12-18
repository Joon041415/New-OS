#ifndef GDT_H
#define GDT_H
#include <stdint.h>

#define SEL_KCODE 0x08
#define SEL_KDATA 0x10
#define SEL_UCODE 0x1B            /* 0x18 | RPL 3 */
#define SEL_UDATA 0x23            /* 0x20 | RPL 3 */
#define SEL_TSS   0x28

void gdt_init(void);
void tss_set_kstack(uint32_t esp0);   /* 사용자 모드에서 인터럽트가 올 때 쓸 커널 스택 */
#endif
