/* 물리 메모리 관리자: 4KB 프레임 하나를 비트 하나(1=사용 중, 0=비어 있음)로 관리.
 * 32비트 커널이므로 4GB(= 2^20 프레임)까지만 다룬다. 비트맵 크기는 128KB. */
#include "pmm.h"
#include "memmap.h"
#include "string.h"
#include "irq.h"

#define MAX_FRAMES  (1u << 20)
#define LOW_LIMIT   0x100000u        /* 1MB 아래는 BIOS/VGA/커널/스택이 있어 통째로 예약 */

static uint32_t bitmap[MAX_FRAMES / 32];
static uint32_t total_frames;
static uint32_t top_addr;           /* 관리하는 메모리의 끝 주소 */
static uint32_t free_frames;

static inline int  is_used(uint32_t f)  { return (bitmap[f >> 5] >> (f & 31)) & 1; }
static inline void set_used(uint32_t f) { bitmap[f >> 5] |=  (1u << (f & 31)); }
static inline void set_free(uint32_t f) { bitmap[f >> 5] &= ~(1u << (f & 31)); }

void pmm_init(void) {
    memset(bitmap, 0xFF, sizeof(bitmap));        /* 처음엔 전부 사용 중으로 시작 */
    total_frames = 0;
    free_frames = 0;
    top_addr = 0;

    for (int i = 0; i < memmap_count(); i++) {
        const struct e820_entry *e = memmap_entry(i);
        if (e->type != E820_USABLE)
            continue;

        uint64_t start = (e->base + 0xFFF) & ~0xFFFULL;       /* 시작은 올림 */
        uint64_t end   = (e->base + e->length) & ~0xFFFULL;   /* 끝은 내림 */
        if (start < LOW_LIMIT)          start = LOW_LIMIT;
        if (end > 0x40000000ULL)        end = 0x40000000ULL;   /* 1GB 위는 무시 (커널 1:1 영역 한계) */
        if (start >= end)
            continue;
        if ((uint32_t)end > top_addr)
            top_addr = (uint32_t)end;

        uint32_t f0 = (uint32_t)(start >> 12);
        uint32_t f1 = (uint32_t)(end >> 12);
        for (uint32_t f = f0; f < f1; f++) {
            if (is_used(f)) {                    /* 구간이 겹쳐도 한 번만 센다 */
                set_free(f);
                total_frames++;
                free_frames++;
            }
        }
    }
}

static uint32_t alloc_frame_locked(void) {
    for (uint32_t w = 0; w < MAX_FRAMES / 32; w++) {
        if (bitmap[w] == 0xFFFFFFFFu)
            continue;
        uint32_t f = w * 32 + (uint32_t)__builtin_ctz(~bitmap[w]);   /* 가장 낮은 빈 비트 */
        set_used(f);
        free_frames--;
        return f * FRAME_SIZE;
    }
    return 0;                                    /* 프레임 0은 항상 예약이라 0 = 실패 */
}

static uint32_t alloc_contiguous_locked(uint32_t count) {
    uint32_t run = 0, start = 0;
    if (count == 0)
        return 0;
    for (uint32_t f = 0; f < MAX_FRAMES; f++) {
        if (is_used(f)) {
            run = 0;
            continue;
        }
        if (run == 0)
            start = f;
        if (++run == count) {
            for (uint32_t i = start; i < start + count; i++)
                set_used(i);
            free_frames -= count;
            return start * FRAME_SIZE;
        }
    }
    return 0;
}

static void free_frame_locked(uint32_t addr) {
    uint32_t f = addr / FRAME_SIZE;
    if (addr % FRAME_SIZE || addr < LOW_LIMIT || !is_used(f))
        return;                                  /* 정렬 안 됨 / 예약 영역 / 이중 해제 */
    set_free(f);
    free_frames++;
}

uint32_t pmm_total_frames(void) { return total_frames; }
uint32_t pmm_top(void)          { return top_addr; }
uint32_t pmm_free_frames(void)  { return free_frames; }

/* 힙과 같은 이유로, 비트맵을 만지는 동안은 인터럽트를 끈다. */
uint32_t pmm_alloc_frame(void) {
    uint32_t f = irq_save();
    uint32_t r = alloc_frame_locked();
    irq_restore(f);
    return r;
}

uint32_t pmm_alloc_contiguous(uint32_t count) {
    uint32_t f = irq_save();
    uint32_t r = alloc_contiguous_locked(count);
    irq_restore(f);
    return r;
}

void pmm_free_frame(uint32_t addr) {
    uint32_t f = irq_save();
    free_frame_locked(addr);
    irq_restore(f);
}
