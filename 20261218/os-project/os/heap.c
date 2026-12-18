/* 커널 힙: 블록마다 16바이트 헤더를 앞에 붙인 연결 리스트 (first-fit).
 *   [헤더|데이터][헤더|데이터][헤더|데이터] ...  (주소 순서대로 연결)
 * - kmalloc: 맞는 빈 블록을 찾아 필요하면 둘로 쪼갠다.
 * - kfree  : 빈 블록으로 표시하고, 인접한 빈 블록들을 하나로 합친다. */
#include "heap.h"
#include "pmm.h"
#include "vga.h"
#include "irq.h"

#define HEAP_FRAMES 256              /* 1MB */
#define ALIGN       16
#define MAGIC       0xB10C4EADu

struct block {
    uint32_t magic;                  /* 손상/잘못된 포인터 감지용 */
    uint32_t size;                   /* 데이터 영역 크기 */
    struct block *next;
    uint32_t free;
};
_Static_assert(sizeof(struct block) == 16, "block header must be 16 bytes");

#define HDR sizeof(struct block)

static struct block *head;
static uint32_t heap_total;

int heap_init(void) {
    uint32_t base = pmm_alloc_contiguous(HEAP_FRAMES);
    if (!base)
        return -1;

    heap_total = HEAP_FRAMES * FRAME_SIZE;
    head = (struct block *)base;               /* 지금은 물리주소 = 사용 주소 */
    head->magic = MAGIC;
    head->size  = heap_total - HDR;
    head->next  = 0;
    head->free  = 1;
    return 0;
}

static void *kmalloc_locked(size_t size) {
    if (!head || size == 0 || size > heap_total)
        return 0;
    size = (size + ALIGN - 1) & ~(size_t)(ALIGN - 1);

    for (struct block *b = head; b; b = b->next) {
        if (!b->free || b->size < size)
            continue;

        if (b->size >= size + HDR + ALIGN) {   /* 남는 게 충분하면 쪼갠다 */
            struct block *n = (struct block *)((uint8_t *)(b + 1) + size);
            n->magic = MAGIC;
            n->size  = b->size - size - (uint32_t)HDR;
            n->next  = b->next;
            n->free  = 1;
            b->size  = (uint32_t)size;
            b->next  = n;
        }
        b->free = 0;
        return b + 1;
    }
    return 0;
}

static void kfree_locked(void *ptr) {
    if (!ptr)
        return;
    struct block *b = (struct block *)ptr - 1;

    if ((uint8_t *)b < (uint8_t *)head || (uint8_t *)b >= (uint8_t *)head + heap_total ||
        b->magic != MAGIC) {
        vga_puts("kfree: invalid pointer ignored\n");
        return;
    }
    if (b->free) {
        vga_puts("kfree: double free ignored\n");
        return;
    }
    b->free = 1;

    /* 이웃한 빈 블록 합치기 */
    for (struct block *c = head; c && c->next; ) {
        if (c->free && c->next->free) {
            c->size += (uint32_t)HDR + c->next->size;
            c->next->magic = 0;
            c->next = c->next->next;
        } else {
            c = c->next;
        }
    }
}

static void stats_locked(struct heap_stats *s) {
    s->total = heap_total;
    s->used = s->free = s->blocks = 0;
    for (struct block *b = head; b; b = b->next) {
        s->blocks++;
        if (b->free) s->free += b->size;
        else         s->used += b->size;
    }
}

/* 선점형 스케줄러에서는 태스크가 힙 조작 도중 끊기면 리스트가 깨진다.
 * 그래서 공개 함수는 인터럽트를 끈 채로 실제 작업을 수행한다. */
void *kmalloc(size_t size) {
    uint32_t f = irq_save();
    void *p = kmalloc_locked(size);
    irq_restore(f);
    return p;
}

void kfree(void *ptr) {
    uint32_t f = irq_save();
    kfree_locked(ptr);
    irq_restore(f);
}

void heap_get_stats(struct heap_stats *s) {
    uint32_t f = irq_save();
    stats_locked(s);
    irq_restore(f);
}
