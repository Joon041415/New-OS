#ifndef PMM_H
#define PMM_H
#include <stdint.h>

#define FRAME_SIZE 4096

void     pmm_init(void);                         /* 메모리 지도로 비트맵 구성 */
uint32_t pmm_alloc_frame(void);                  /* 4KB 1개, 실패 시 0 */
uint32_t pmm_alloc_contiguous(uint32_t count);   /* 연속 count개, 실패 시 0 */
void     pmm_free_frame(uint32_t addr);
uint32_t pmm_total_frames(void);
uint32_t pmm_top(void);                          /* 관리하는 메모리의 끝 주소 */
uint32_t pmm_free_frames(void);
#endif
