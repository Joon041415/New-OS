/* 프로그램 로더.
 *  1) 파일을 커널 메모리로 읽고 헤더(매직, 시작 주소, 메모리 크기)를 검사한다.
 *  2) 새 주소 공간을 만들고, 0x40000000 부터 필요한 만큼 프레임을 연결해 파일 내용을 복사한다.
 *     (파일 뒤쪽 .bss 영역은 0으로 채워진 새 프레임 그대로)
 *  3) 스택 페이지를 연결하고 argc/argv 를 스택에 만들어 둔다.
 *  4) 그 주소 공간으로 ring 3 에서 시작하는 태스크를 만든다. */
#include "exec.h"
#include "abi.h"
#include "fs.h"
#include "heap.h"
#include "string.h"
#include "task.h"
#include "vm.h"

static int build_stack(uint32_t pd, int argc, char **argv, uint32_t *esp_out) {
    uint32_t base = USER_STACK_TOP - USER_STACK_PAGES * PAGE_SIZE;
    uint32_t ptrs[16];
    uint32_t sp = USER_STACK_TOP;

    if (argc > 15)
        return PROC_ENOMEM;
    for (int i = argc - 1; i >= 0; i--) {              /* 문자열들을 스택 맨 위쪽에 */
        uint32_t len = (uint32_t)strlen(argv[i]) + 1;
        if (sp - len < base + 256)
            return PROC_ENOMEM;
        sp -= len;
        if (vm_copy_to_user(pd, sp, argv[i], len) < 0)
            return PROC_ENOMEM;
        ptrs[i] = sp;
    }
    sp &= ~3u;
    ptrs[argc] = 0;                                    /* argv 배열 끝 */
    sp -= (uint32_t)(argc + 1) * 4;
    if (vm_copy_to_user(pd, sp, ptrs, (uint32_t)(argc + 1) * 4) < 0)
        return PROC_ENOMEM;
    sp -= 4;                                           /* [esp]=argc, [esp+4..]=argv[] */
    uint32_t ac = (uint32_t)argc;
    if (vm_copy_to_user(pd, sp, &ac, 4) < 0)
        return PROC_ENOMEM;
    *esp_out = sp;
    return 0;
}

int proc_spawn(const char *name, int argc, char **argv, struct file *in, struct file *out) {
    if (!vm_enabled())
        return PROC_ENOMEM;

    int size = fs_size(name);
    if (size < 0)
        return size;
    if ((uint32_t)size < sizeof(struct uprog_header))
        return PROC_ENOEXEC;

    uint8_t *img = kmalloc((size_t)size);
    if (!img)
        return PROC_ENOMEM;
    int n = fs_read(name, img, (uint32_t)size);
    if (n != size) {
        kfree(img);
        return n < 0 ? n : PROC_ENOEXEC;
    }

    const struct uprog_header *h = (const struct uprog_header *)img;
    if (h->magic != UPROG_MAGIC || h->entry < USER_BASE || h->entry >= USER_BASE + (uint32_t)size ||
        h->mem_end < USER_BASE + (uint32_t)size || h->mem_end - USER_BASE > USER_MAX_IMAGE) {
        kfree(img);
        return PROC_ENOEXEC;
    }

    uint32_t pd = vm_create_space();
    if (!pd) {
        kfree(img);
        return PROC_ENOMEM;
    }

    int rc = 0;
    uint32_t pages = (h->mem_end - USER_BASE + PAGE_SIZE - 1) / PAGE_SIZE;
    for (uint32_t i = 0; i < pages && rc == 0; i++) {
        uint32_t pa = vm_alloc_user_page(pd, USER_BASE + i * PAGE_SIZE);
        if (!pa) {
            rc = PROC_ENOMEM;
            break;
        }
        uint32_t off = i * PAGE_SIZE;
        if (off < (uint32_t)size) {
            uint32_t chunk = (uint32_t)size - off;
            if (chunk > PAGE_SIZE)
                chunk = PAGE_SIZE;
            memcpy((void *)pa, img + off, chunk);
        }
    }
    for (uint32_t i = 0; i < USER_STACK_PAGES && rc == 0; i++)
        if (!vm_alloc_user_page(pd, USER_STACK_TOP - (i + 1) * PAGE_SIZE))
            rc = PROC_ENOMEM;

    uint32_t esp = 0;
    if (rc == 0)
        rc = build_stack(pd, argc, argv, &esp);

    uint32_t entry = h->entry;
    kfree(img);
    if (rc == 0) {
        const char *base = name;                           /* "/bin/hello" -> "hello" */
        for (const char *p = name; *p; p++)
            if (*p == '/')
                base = p + 1;
        int pid = task_create_user(base, pd, entry, esp, in, out);
        if (pid >= 0)
            return pid;
        rc = PROC_ENOMEM;
    }
    vm_destroy_space(pd);
    return rc;
}

const char *proc_strerror(int err) {
    switch (err) {
    case PROC_ENOEXEC: return "not an executable program";
    case PROC_ENOMEM:  return "out of memory";
    default:           return fs_strerror(err);
    }
}
