#ifndef HEAP_H
#define HEAP_H
#include <stddef.h>
#include <stdint.h>

struct heap_stats {
    uint32_t total;      /* 힙 전체 크기(바이트) */
    uint32_t used;       /* 사용 중인 데이터 바이트 */
    uint32_t free;       /* 비어 있는 데이터 바이트 */
    uint32_t blocks;     /* 블록 개수(사용+빈) */
};

int   heap_init(void);                    /* 0=성공, -1=실패 */
void *kmalloc(size_t size);               /* 16바이트 정렬, 실패 시 NULL */
void  kfree(void *ptr);
void  heap_get_stats(struct heap_stats *s);
#endif
