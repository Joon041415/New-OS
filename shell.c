#include <stdint.h>
#include "shell.h"
#include "keyboard.h"
#include "vga.h"
#include "string.h"
#include "io.h"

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

static const struct command commands[] = {
    { "help",   "show this list",           cmd_help   },
    { "clear",  "clear the screen",         cmd_clear  },
    { "echo",   "print the arguments",      cmd_echo   },
    { "reboot", "restart the machine",      cmd_reboot },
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
