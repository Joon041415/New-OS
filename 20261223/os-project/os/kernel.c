#include "vga.h"
#include "idt.h"
#include "pic.h"
#include "keyboard.h"
#include "pmm.h"
#include "heap.h"
#include "task.h"
#include "timer.h"
#include "shell.h"
#include "blk.h"
#include "gdt.h"
#include "vm.h"
#include "fs.h"
#include "clock.h"
#include "timeutil.h"

/* ---- 상태 표시줄 태스크: 1초마다 맨 윗줄을 갱신 ---- */

static char *put_str(char *p, const char *s) {
    while (*s)
        *p++ = *s++;
    return p;
}

static char *put_dec(char *p, uint32_t v) {
    char t[11];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *p++ = t[--n];
    return p;
}

static char *put_2d(char *p, uint32_t v) {
    *p++ = (char)('0' + v / 10 % 10);
    *p++ = (char)('0' + v % 10);
    return p;
}

static void clock_task(void *arg) {
    (void)arg;
    char buf[81];
    for (;;) {
        uint32_t up = timer_ticks() / TIMER_HZ;
        char *p = buf;
        *p++ = ' ';
        p += time_strftime(p, 30, "%F %T %Z", clock_now(), clock_tz());   /* 날짜 시각 시간대 */
        p = put_str(p, "  |  up ");
        p = put_dec(p, up / 3600);
        *p++ = ':';
        p = put_2d(p, up / 60 % 60);
        *p++ = ':';
        p = put_2d(p, up % 60);
        p = put_str(p, "  |  tasks ");
        p = put_dec(p, (uint32_t)task_count());
        p = put_str(p, "  |  free ");
        p = put_dec(p, pmm_free_frames() / 256);
        p = put_str(p, " MB");
        *p = '\0';
        vga_status(buf);
        task_sleep(1000);               /* 자는 동안 CPU는 다른 태스크가 쓴다 */
    }
}

void kmain(void) {
    vga_init();
    gdt_init();                             /* 사용자 세그먼트 + TSS 가 있는 GDT */

    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_puts("Kernel started (C, 32-bit protected mode)\n");

    idt_init();
    pic_init();

    pmm_init();
    vm_init();
    clock_init();                           /* RTC 를 읽어 시스템 시계 시작 (파일 시간 기록에 필요) */                              /* 페이징 ON: 커널은 1:1, 사용자는 프로세스별 */
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    if (heap_init() == 0) {
        vga_puts("Memory: ");
        vga_put_dec(pmm_free_frames() / 256);       /* 256프레임 = 1MB */
        vga_puts(" MB free, heap 1 MB ready\n");
    } else {
        vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
        vga_puts("Memory: heap init failed (not enough RAM)\n");
        vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    }

    fs_init();                              /* 디스크 선택 + 마운트 */
    vga_puts("Storage: ");
    vga_puts(blk_name());
    if (fs_mounted()) {
        struct fs_info fi;
        fs_info(&fi);
        vga_puts(", ");
        vga_put_dec(fi.files);
        vga_puts(" file(s)\n");
    } else if (blk_type() == BLK_ATA) {
        vga_puts(fs_mount_error() == FS_EOLD ? " - old format: python3 sfs.py data.img convert\n"
                                             : " - not formatted, run 'format yes'\n");
    } else {
        vga_puts(" - unavailable\n");
    }

    clock_load_tz();                        /* /etc/timezone 이 있으면 시간대 적용 */
    {
        char tb[48];
        time_strftime(tb, sizeof(tb), "%F %T %Z", clock_now(), clock_tz());
        vga_puts("Clock: ");
        vga_puts(tb);
        vga_putc('\n');
    }

    task_init();                            /* 지금 흐름이 태스크 0(shell) */
    keyboard_init();
    timer_init(TIMER_HZ);                   /* 이 시점부터 선점형 스케줄링 */
    task_create("clock", clock_task, 0);
    __asm__ volatile ("sti");               /* 이제부터 인터럽트 수신 */

    vga_puts(vm_enabled() ? "Paging on, user mode ready. " : "Paging unavailable. ");
    vga_puts("Scheduler on (");
    vga_put_dec(TIMER_HZ);
    vga_puts(" Hz). Type 'help' for commands.\n\n");
    shell_run();
}
