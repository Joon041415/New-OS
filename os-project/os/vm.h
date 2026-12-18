#ifndef VM_H
#define VM_H
#include <stdint.h>

#define PAGE_SIZE 4096
#define PTE_P 0x1       /* present */
#define PTE_W 0x2       /* writable */
#define PTE_U 0x4       /* 사용자(ring 3)도 접근 가능 */

void     vm_init(void);                         /* 커널 주소 공간을 만들고 페이징을 켠다 */
int      vm_enabled(void);
void     vm_switch(uint32_t pd);                /* 0 이면 커널 전용 주소 공간 */
uint32_t vm_create_space(void);                 /* 새 프로세스용 페이지 디렉터리 (물리 주소) */
void     vm_destroy_space(uint32_t pd);         /* 사용자 페이지 전부 반납 */
uint32_t vm_alloc_user_page(uint32_t pd, uint32_t va);   /* 새 프레임을 va 에 연결, 물리 주소 */
uint32_t vm_virt_to_phys(uint32_t pd, uint32_t va);      /* 사용자 영역만. 없으면 0 */
uint32_t vm_count_user_pages(uint32_t pd);

/* 커널이 사용자 메모리를 안전하게 다루는 함수들 (0=성공, -1=잘못된 주소) */
int vm_copy_to_user(uint32_t pd, uint32_t va, const void *src, uint32_t n);
int vm_copy_from_user(uint32_t pd, void *dst, uint32_t va, uint32_t n);
int vm_strncpy_from_user(uint32_t pd, char *dst, uint32_t va, uint32_t max);   /* 길이 또는 -1 */
#endif
