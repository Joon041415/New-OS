#include <stdint.h>
#include "shell.h"
#include "keyboard.h"
#include "vga.h"
#include "string.h"
#include "io.h"
#include "memmap.h"
#include "pmm.h"
#include "heap.h"

#define LINE_MAX 128
#define ARGV_MAX 8

struct command {
    const char *name;
    const char *help;
    void (*fn)(int argc, char **argv);
};

static const struct command commands[];     /* 아래에서 정의 */

/* ---------------- 명령어들 ---------------- */

static void cmd_help(int argc, char **argv) {
    (void)argc; (void)argv;
    for (const struct command *c = commands; c->name; c++) {
        vga_puts("  ");
        vga_puts(c->name);
        for (size_t n = strlen(c->name); n < 8; n++)
            vga_putc(' ');
        vga_puts(c->help);
        vga_putc('\n');
    }
}

static void cmd_clear(int argc, char **argv) {
    (void)argc; (void)argv;
    vga_clear();
}

static void cmd_echo(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        vga_puts(argv[i]);
        if (i < argc - 1)
            vga_putc(' ');
    }
    vga_putc('\n');
}

static void cmd_halt(int argc, char **argv) {
    (void)argc; (void)argv;
    vga_puts("System halted. You can power off now.\n");
    for (;;)
        __asm__ volatile ("cli; hlt");
}

static void cmd_reboot(int argc, char **argv) {
    (void)argc; (void)argv;
    vga_puts("Rebooting...\n");

    /* 1) 8042 키보드 컨트롤러에 CPU 리셋 명령(0xFE) */
    while (inb(0x64) & 0x02)                /* 입력 버퍼가 빌 때까지 대기 */
        ;
    outb(0x64, 0xFE);

    /* 2) 안 먹히면 트리플 폴트: 빈 IDT를 올리고 예외를 일으킨다 */
    struct { uint16_t limit; uint32_t base; } __attribute__((packed)) empty = { 0, 0 };
    __asm__ volatile ("lidt %0; int3" : : "m"(empty));
    for (;;)
        __asm__ volatile ("hlt");
}

/* ---- 메모리 관련 명령 ---- */

static const char *e820_type(uint32_t t) {
    switch (t) {
    case 1:  return "usable";
    case 2:  return "reserved";
    case 3:  return "ACPI reclaimable";
    case 4:  return "ACPI NVS";
    case 5:  return "bad";
    default: return "unknown";
    }
}

static void put_dec_pad(uint32_t v, int width) {
    int digits = 1;
    for (uint32_t t = v; t >= 10; t /= 10)
        digits++;
    for (; digits < width; digits++)
        vga_putc(' ');
    vga_put_dec(v);
}

static void cmd_mem(int argc, char **argv) {
    (void)argc; (void)argv;

    vga_puts("BIOS memory map (E820):\n");
    vga_puts("  base                  size(KB)  type\n");
    for (int i = 0; i < memmap_count(); i++) {
        const struct e820_entry *e = memmap_entry(i);
        vga_puts("  ");
        vga_put_hex64(e->base);
        vga_puts("  ");
        put_dec_pad((uint32_t)(e->length >> 10), 10);
        vga_puts("  ");
        vga_puts(e820_type(e->type));
        vga_putc('\n');
    }

    vga_puts("Frames (4KB): total ");
    vga_put_dec(pmm_total_frames());
    vga_puts(", free ");
    vga_put_dec(pmm_free_frames());
    vga_puts(" (");
    vga_put_dec(pmm_free_frames() * 4);
    vga_puts(" KB)\n");

    struct heap_stats h;
    heap_get_stats(&h);
    vga_puts("Heap: total ");
    vga_put_dec(h.total);
    vga_puts(", used ");
    vga_put_dec(h.used);
    vga_puts(", free ");
    vga_put_dec(h.free);
    vga_puts(" bytes, ");
    vga_put_dec(h.blocks);
    vga_puts(" block(s)\n");
}

static int test_fails;

static void check(const char *name, int ok) {
    vga_puts("  ");
    vga_set_color(ok ? VGA_LIGHT_GREEN : VGA_LIGHT_RED, VGA_BLACK);
    vga_puts(ok ? "[ok]   " : "[FAIL] ");
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    vga_puts(name);
    vga_putc('\n');
    if (!ok)
        test_fails++;
}

static int filled(const uint8_t *p, uint8_t v, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (p[i] != v)
            return 0;
    return 1;
}

static void cmd_memtest(int argc, char **argv) {
    (void)argc; (void)argv;
    test_fails = 0;

    struct heap_stats before, after;
    heap_get_stats(&before);

    uint8_t *a = kmalloc(100);
    uint8_t *b = kmalloc(2000);
    uint8_t *c = kmalloc(5000);
    check("kmalloc: non-NULL and distinct", a && b && c && a != b && b != c && a != c);
    check("kmalloc: 16-byte aligned", (((uint32_t)a | (uint32_t)b | (uint32_t)c) & 15) == 0);
    if (a && b && c) {
        memset(a, 0xAA, 100);
        memset(b, 0xBB, 2000);
        memset(c, 0xCC, 5000);
        check("blocks do not overlap", filled(a, 0xAA, 100) && filled(b, 0xBB, 2000) &&
                                       filled(c, 0xCC, 5000));
        kfree(b);
        uint8_t *d = kmalloc(1500);
        check("freed block is reused", d == b);
        kfree(a);
        kfree(c);
        kfree(d);
    }
    check("kmalloc(too big) returns NULL", kmalloc(0x7FFFFFFF) == 0);

    heap_get_stats(&after);
    check("all freed -> heap merged back", after.free == before.free &&
                                           after.blocks == before.blocks);

    uint32_t free0 = pmm_free_frames();
    uint32_t f1 = pmm_alloc_frame();
    uint32_t f2 = pmm_alloc_frame();
    check("frames: valid, distinct, 4KB aligned, >= 1MB",
          f1 && f2 && f1 != f2 && !((f1 | f2) & 0xFFF) && f1 >= 0x100000 && f2 >= 0x100000);
    check("frames: free count dropped by 2", pmm_free_frames() == free0 - 2);
    pmm_free_frame(f1);
    pmm_free_frame(f2);
    check("frames: free count restored", pmm_free_frames() == free0);
    uint32_t f3 = pmm_alloc_frame();
    check("frames: lowest free frame reused", f3 == f1);
    pmm_free_frame(f3);

    vga_puts(test_fails ? "memtest: FAILED\n" : "memtest: all tests passed\n");
}

static const struct command commands[] = {
    { "help",   "show this list",           cmd_help   },
    { "clear",  "clear the screen",         cmd_clear  },
    { "echo",   "print the arguments",      cmd_echo   },
    { "reboot", "restart the machine",      cmd_reboot },
    { "mem",    "memory map and usage",     cmd_mem    },
    { "memtest","test the allocators",      cmd_memtest},
    { "halt",   "stop the CPU",             cmd_halt   },
    { 0, 0, 0 }
};

/* ---------------- 파싱 / 실행 ---------------- */

/* 공백 기준으로 line을 제자리에서 잘라 argv에 담는다. */
static int parse(char *line, char **argv) {
    int argc = 0;
    while (*line) {
        while (*line == ' ')
            *line++ = '\0';
        if (!*line)
            break;
        if (argc < ARGV_MAX)
            argv[argc++] = line;
        while (*line && *line != ' ')
            line++;
    }
    return argc;
}

static void execute(char *line) {
    char *argv[ARGV_MAX];
    int argc = parse(line, argv);
    if (argc == 0)
        return;

    for (const struct command *c = commands; c->name; c++) {
        if (strcmp(argv[0], c->name) == 0) {
            c->fn(argc, argv);
            return;
        }
    }
    vga_puts("Unknown command: ");
    vga_puts(argv[0]);
    vga_puts("  (try 'help')\n");
}

static void prompt(void) {
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_puts("os> ");
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

/* ---------------- 입력 루프 ---------------- */

void shell_run(void) {
    char line[LINE_MAX];
    int len = 0;

    prompt();
    for (;;) {
        char c = keyboard_getc();

        if (c == '\n') {
            vga_putc('\n');
            line[len] = '\0';
            execute(line);
            len = 0;
            prompt();
        } else if (c == '\b') {
            if (len > 0) {
                len--;
                vga_putc('\b');
            }
        } else if (c >= 32 && c < 127) {
            if (len < LINE_MAX - 1) {
                line[len++] = c;
                vga_putc(c);
            }
        }
    }
}
