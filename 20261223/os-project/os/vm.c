/* 페이징.
 *  - 커널 영역: 물리 메모리 전체를 "가상 주소 = 물리 주소"로 1:1 연결 (supervisor 전용).
 *    모든 프로세스가 같은 페이지 테이블을 공유하므로 어느 주소 공간에서든 커널이 보인다.
 *  - 사용자 영역: 0x40000000 ~ 0xC0000000. 프로세스마다 자기 페이지 테이블을 가진다.
 *    같은 가상 주소라도 프로세스마다 다른 물리 프레임에 연결된다. (= 메모리 분리)
 *  사용자(ring 3)는 U 비트가 켜진 페이지만 접근할 수 있고, 커널 페이지에는 U 비트가 없다. */
#include "vm.h"
#include "pmm.h"
#include "string.h"
#include "abi.h"

#define USER_PDE_FIRST (USER_BASE >> 22)         /* 256 */

static uint32_t kernel_pd;
static uint32_t active_pd;
static int enabled;

static uint32_t alloc_zeroed_frame(void) {
    uint32_t pa = pmm_alloc_frame();
    if (pa)
        memset((void *)pa, 0, PAGE_SIZE);
    return pa;
}

void vm_init(void) {
    uint32_t limit = (pmm_top() + 0x3FFFFF) & ~0x3FFFFFu;     /* RAM 끝을 4MB 단위로 올림 */
    if (limit < 0x400000)
        limit = 0x400000;
    if (limit > USER_BASE)
        limit = USER_BASE;                                    /* 커널 영역은 최대 1GB */

    kernel_pd = alloc_zeroed_frame();
    if (!kernel_pd)
        return;
    uint32_t *pd = (uint32_t *)kernel_pd;
    for (uint32_t pdi = 0; pdi < (limit >> 22); pdi++) {
        uint32_t pt = alloc_zeroed_frame();
        if (!pt)
            return;                                           /* 메모리 부족: 페이징 안 켬 */
        uint32_t *p = (uint32_t *)pt;
        for (uint32_t i = 0; i < 1024; i++)
            p[i] = ((pdi << 22) | (i << 12)) | PTE_P | PTE_W; /* 1:1, supervisor */
        pd[pdi] = pt | PTE_P | PTE_W;
    }

    uint32_t cr0;
    __asm__ volatile ("mov %0, %%cr3" : : "r"(kernel_pd) : "memory");
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80000000u;                                       /* PG 비트: 페이징 ON */
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0) : "memory");
    active_pd = kernel_pd;
    enabled = 1;
}

int vm_enabled(void) {
    return enabled;
}

void vm_switch(uint32_t pd) {
    uint32_t want = pd ? pd : kernel_pd;
    if (!enabled || want == active_pd)
        return;
    active_pd = want;
    __asm__ volatile ("mov %0, %%cr3" : : "r"(want) : "memory");   /* TLB 도 비워진다 */
}

uint32_t vm_create_space(void) {
    uint32_t pd = alloc_zeroed_frame();
    if (!pd)
        return 0;
    memcpy((void *)pd, (void *)kernel_pd, USER_PDE_FIRST * 4);     /* 커널 영역 공유 */
    return pd;
}

void vm_destroy_space(uint32_t pd) {
    uint32_t *dir = (uint32_t *)pd;
    for (uint32_t i = USER_PDE_FIRST; i < 1024; i++) {
        if (!(dir[i] & PTE_P))
            continue;
        uint32_t *pt = (uint32_t *)(dir[i] & ~0xFFFu);
        for (uint32_t j = 0; j < 1024; j++)
            if (pt[j] & PTE_P)
                pmm_free_frame(pt[j] & ~0xFFFu);
        pmm_free_frame((uint32_t)pt);
    }
    pmm_free_frame(pd);
}

static int map_user(uint32_t pd, uint32_t va, uint32_t pa) {
    if (va < USER_BASE || va >= USER_STACK_TOP)
        return -1;
    uint32_t *dir = (uint32_t *)pd;
    uint32_t pdi = va >> 22;
    if (!(dir[pdi] & PTE_P)) {
        uint32_t pt = alloc_zeroed_frame();
        if (!pt)
            return -1;
        dir[pdi] = pt | PTE_P | PTE_W | PTE_U;
    }
    uint32_t *pt = (uint32_t *)(dir[pdi] & ~0xFFFu);
    pt[(va >> 12) & 1023] = pa | PTE_P | PTE_W | PTE_U;
    return 0;
}

uint32_t vm_alloc_user_page(uint32_t pd, uint32_t va) {
    uint32_t pa = alloc_zeroed_frame();
    if (!pa)
        return 0;
    if (map_user(pd, va, pa) < 0) {
        pmm_free_frame(pa);
        return 0;
    }
    return pa;
}

static uint32_t *user_pte(uint32_t pd, uint32_t va) {
    if (va < USER_BASE || va >= USER_STACK_TOP)
        return 0;
    uint32_t pde = ((uint32_t *)pd)[va >> 22];
    if (!(pde & PTE_P))
        return 0;
    uint32_t *e = &((uint32_t *)(pde & ~0xFFFu))[(va >> 12) & 1023];
    return ((*e & PTE_P) && (*e & PTE_U)) ? e : 0;
}

uint32_t vm_virt_to_phys(uint32_t pd, uint32_t va) {
    uint32_t *e = user_pte(pd, va);
    return e ? (*e & ~0xFFFu) | (va & 0xFFF) : 0;
}

uint32_t vm_count_user_pages(uint32_t pd) {
    uint32_t n = 0;
    uint32_t *dir = (uint32_t *)pd;
    for (uint32_t i = USER_PDE_FIRST; i < 1024; i++) {
        if (!(dir[i] & PTE_P))
            continue;
        uint32_t *pt = (uint32_t *)(dir[i] & ~0xFFFu);
        for (uint32_t j = 0; j < 1024; j++)
            if (pt[j] & PTE_P)
                n++;
    }
    return n;
}

int vm_copy_to_user(uint32_t pd, uint32_t va, const void *src, uint32_t n) {
    const uint8_t *s = src;
    while (n) {
        uint32_t pa = vm_virt_to_phys(pd, va);
        if (!pa)
            return -1;
        uint32_t chunk = PAGE_SIZE - (va & 0xFFF);
        if (chunk > n)
            chunk = n;
        memcpy((void *)pa, s, chunk);
        va += chunk; s += chunk; n -= chunk;
    }
    return 0;
}

int vm_copy_from_user(uint32_t pd, void *dst, uint32_t va, uint32_t n) {
    uint8_t *d = dst;
    while (n) {
        uint32_t pa = vm_virt_to_phys(pd, va);
        if (!pa)
            return -1;
        uint32_t chunk = PAGE_SIZE - (va & 0xFFF);
        if (chunk > n)
            chunk = n;
        memcpy(d, (void *)pa, chunk);
        va += chunk; d += chunk; n -= chunk;
    }
    return 0;
}

int vm_strncpy_from_user(uint32_t pd, char *dst, uint32_t va, uint32_t max) {
    uint32_t len = 0;
    while (len < max) {
        uint32_t pa = vm_virt_to_phys(pd, va);
        if (!pa)
            return -1;
        const char *p = (const char *)pa;
        uint32_t room = PAGE_SIZE - (va & 0xFFF);
        for (uint32_t i = 0; i < room && len < max; i++) {
            dst[len] = p[i];
            if (!p[i])
                return (int)len;
            len++;
        }
        va += room;
    }
    return -1;                                    /* 끝(NUL)을 못 찾음 */
}
