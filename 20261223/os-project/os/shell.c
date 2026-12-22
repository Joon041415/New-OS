#include <stdint.h>
#include "shell.h"
#include "keyboard.h"
#include "vga.h"
#include "string.h"
#include "io.h"
#include "memmap.h"
#include "pmm.h"
#include "heap.h"
#include "task.h"
#include "timer.h"
#include "fs.h"
#include "blk.h"
#include "exec.h"
#include "file.h"
#include "abi.h"
#include "shfs.h"
#include "shtime.h"
#include "clock.h"
#include "timeutil.h"

#define LINE_MAX 128
#define ARGV_MAX 16

struct command {
    const char *name;
    const char *help;
    void (*fn)(int argc, char **argv);
};

static const struct command commands[];     /* 아래에서 정의 */

/* ---------------- 명령어들 ---------------- */

static void cmd_help(int argc, char **argv) {
    if (argc > 1) {                                  /* help <명령>: 그 명령의 설명 */
        for (const struct command *c = commands; c->name; c++) {
            if (strcmp(c->name, argv[1]) == 0) {
                vga_puts(c->name);
                vga_puts(" - ");
                vga_puts(c->help);
                vga_putc('\n');
                return;
            }
        }
        vga_puts("no such command\n");
        return;
    }
    vga_puts("Built-in commands (help <name> for details):\n");
    int col = 0;
    for (const struct command *c = commands; c->name; c++) {
        vga_puts("  ");
        vga_puts(c->name);
        for (size_t n = strlen(c->name); n < 8; n++)
            vga_putc(' ');
        if (++col % 6 == 0)
            vga_putc('\n');
    }
    if (col % 6)
        vga_putc('\n');
    vga_puts("Programs live in /bin (type a name to run it). Use | < > >> & with programs.\n");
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

/* ---- 태스크 / 시간 관련 명령 ---- */

static int parse_uint(const char *s, uint32_t *out) {
    uint32_t v = 0;
    if (!*s)
        return 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return 0;
        v = v * 10 + (uint32_t)(*s - '0');
    }
    *out = v;
    return 1;
}

static void put_str_pad(const char *s, int width) {
    vga_puts(s);
    for (int n = (int)strlen(s); n < width; n++)
        vga_putc(' ');
}

/* 데모 태스크 1: 끝나지 않는 바쁜 루프. 선점되지 않으면 쉘이 멈췄을 것이다. */
static void spin_task(void *arg) {
    (void)arg;
    struct task *me = task_current();
    for (;;)
        me->work++;
}

/* 데모 태스크 2: 3초 동안만 일하고 함수가 return 하면 스스로 종료된다. */
static void short_task(void *arg) {
    (void)arg;
    struct task *me = task_current();
    uint32_t end = timer_ticks() + 3 * TIMER_HZ;
    while ((int32_t)(timer_ticks() - end) < 0)
        me->work++;
}

static void cmd_spawn(int argc, char **argv) {
    void (*fn)(void *) = spin_task;
    const char *name = "spin";
    if (argc > 1) {
        if (strcmp(argv[1], "short") == 0) {
            fn = short_task;
            name = "short";
        } else if (strcmp(argv[1], "spin") != 0) {
            vga_puts("usage: spawn [spin|short]\n");
            return;
        }
    }
    int id = task_create(name, fn, 0);
    if (id < 0) {
        vga_puts("spawn failed (out of memory)\n");
        return;
    }
    vga_puts("started task ");
    vga_put_dec((uint32_t)id);
    vga_puts(" (");
    vga_puts(name);
    vga_puts(")\n");
}

static void cmd_kill(int argc, char **argv) {
    uint32_t id;
    if (argc < 2 || !parse_uint(argv[1], &id)) {
        vga_puts("usage: kill <id>\n");
        return;
    }
    if (task_kill((int)id) == 0) {
        vga_puts("task ");
        vga_put_dec(id);
        vga_puts(" killed\n");
    } else {
        vga_puts("cannot kill task ");
        vga_put_dec(id);
        vga_puts(" (not found, or it is the shell)\n");
    }
}

static void cmd_ps(int argc, char **argv) {
    (void)argc; (void)argv;
    static const char *state_names[] = { "ready", "sleeping", "zombie", "blocked" };
    struct task_info info[16];

    task_reap();
    int n = task_list(info, 16);
    vga_puts("  ID  NAME      STATE     MEM(KB)  WORK(M loops)\n");
    for (int i = 0; i < n; i++) {
        vga_puts("  ");
        put_dec_pad((uint32_t)info[i].id, 2);
        vga_puts("  ");
        put_str_pad(info[i].name, 8);
        vga_puts("  ");
        put_str_pad(info[i].running ? "running" : state_names[info[i].state], 8);
        vga_puts("  ");
        if (info[i].user)
            put_dec_pad(info[i].mem_kb, 7);
        else
            vga_puts("      -");
        vga_puts("  ");
        if (info[i].work)
            vga_put_dec((uint32_t)(info[i].work >> 20));
        else
            vga_putc('-');
        vga_putc('\n');
    }
}

static void put2(uint32_t v) {
    vga_putc((char)('0' + v / 10 % 10));
    vga_putc((char)('0' + v % 10));
}

static void cmd_uptime(int argc, char **argv) {
    (void)argc; (void)argv;
    char now[16];
    time_strftime(now, sizeof(now), "%T", clock_now(), clock_tz());
    uint32_t s = timer_ticks() / TIMER_HZ;
    vga_puts(now);
    vga_puts(" up ");
    vga_put_dec(s / 3600);
    vga_putc(':');
    put2(s / 60 % 60);
    vga_putc(':');
    put2(s % 60);
    vga_puts("   (");
    vga_put_dec(timer_ticks());
    vga_puts(" ticks @ ");
    vga_put_dec(TIMER_HZ);
    vga_puts(" Hz)\n");
}

/* ---- 사용자 프로그램 실행 ---- */

static void put_signed(int v) {
    if (v < 0) {
        vga_putc('-');
        v = -v;
    }
    vga_put_dec((uint32_t)v);
}

static int has_slash(const char *s) {
    for (; *s; s++)
        if (*s == '/')
            return 1;
    return 0;
}

static int is_program(const char *path) {
    struct fs_stat st;
    return fs_stat(path, &st) == FS_OK && !FS_ISDIR(st.mode);
}

/* 프로그램 파일 찾기. 이름에 '/' 가 있으면 그 경로 그대로, 없으면 /bin/<이름>, 그다음 현재 디렉터리.
 * 찾으면 0 (path 에 경로), 못 찾으면 FS_ENOENT */
static int find_program(const char *name, char *path) {
    if (strlen(name) + 6 > FS_PATH_MAX)
        return FS_ENOENT;
    if (has_slash(name)) {
        memcpy(path, name, strlen(name) + 1);
        return is_program(path) ? 0 : FS_ENOENT;
    }
    memcpy(path, "/bin/", 5);
    memcpy(path + 5, name, strlen(name) + 1);
    if (is_program(path))
        return 0;
    memcpy(path, name, strlen(name) + 1);
    return is_program(path) ? 0 : FS_ENOENT;
}

/* argv[0] 이 프로그램 이름. 끝에 "&" 가 있으면 기다리지 않고 백그라운드로 실행.
 * 시작에 실패하면 음수 에러를, 시작했으면 0 을 돌려준다. */
static int run_program(int argc, char **argv) {
    int bg = 0;
    if (argc > 1 && strcmp(argv[argc - 1], "&") == 0) {
        bg = 1;
        argc--;
    }
    char path[FS_PATH_MAX];
    if (find_program(argv[0], path) < 0)
        return FS_ENOENT;
    int pid = proc_spawn(path, argc, argv, 0, 0);
    if (pid < 0)
        return pid;

    if (bg) {
        vga_puts("[started pid ");
        vga_put_dec((uint32_t)pid);
        vga_puts("]\n");
        return 0;
    }
    task_set_foreground(&pid, 1);            /* Ctrl+C 가 이 프로세스를 향하게 */
    int code = 0;
    task_wait(pid, &code);
    task_set_foreground(0, 0);
    keyboard_flush();                        /* 실행 중에 쌓인 키 입력은 버린다 */
    if (code != 0) {
        vga_puts("[exit ");
        put_signed(code);
        vga_puts("]\n");
    }
    return 0;
}

static void cmd_run(int argc, char **argv) {
    if (argc < 2) {
        vga_puts("usage: run <program> [args...] [&]\n");
        return;
    }
    int rc = run_program(argc - 1, argv + 1);
    if (rc < 0) {
        vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
        vga_puts("error: ");
        vga_puts(proc_strerror(rc));
        vga_putc('\n');
        vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    }
}

/* ---- 파이프와 리다이렉션 ----
 *   cmd1 | cmd2 | cmd3     앞 프로그램의 출력이 뒤 프로그램의 입력으로 흐른다
 *   cmd > file, >> file    출력을 화면 대신 파일에 (덮어쓰기 / 이어쓰기)
 *   cmd < file             입력을 키보드 대신 파일에서
 * 쉘이 파이프를 만들고, 각 프로세스를 시작할 때 0번(입력)/1번(출력) 디스크립터를 연결해 준다.
 * 파이프와 리다이렉션에는 "프로그램"만 쓸 수 있다(쉘 내장 명령은 프로세스가 아니라서). */

#define MAX_STAGES 4

struct stage {
    int argc;
    char *argv[ARGV_MAX];
    char *in;                      /* < 파일 */
    char *out;                     /* > 또는 >> 파일 */
    int append;
    char path[FS_PATH_MAX];        /* 찾은 프로그램 파일 경로 */
};

static int is_builtin(const char *name) {
    for (const struct command *c = commands; c->name; c++)
        if (strcmp(name, c->name) == 0)
            return 1;
    return 0;
}

static void err2(const char *a, const char *b) {
    vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
    vga_puts("error: ");
    vga_puts(a);
    vga_puts(b);
    vga_putc('\n');
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

static int has_ops(int argc, char **argv) {
    for (int i = 0; i < argc; i++)
        if (argv[i][0] == '|' || argv[i][0] == '<' || argv[i][0] == '>')
            return 1;
    return 0;
}

static void stage_init(struct stage *s) {
    s->argc = 0;
    s->in = s->out = 0;
    s->append = 0;
}

/* 토큰들을 "|" 로 나눠 단계 목록으로 만든다. 0=성공 */
static int split_stages(int argc, char **argv, struct stage *st, int *nstages, int *bg) {
    int n = 0;
    *bg = 0;
    if (argc > 1 && strcmp(argv[argc - 1], "&") == 0) {
        *bg = 1;
        argc--;
    }
    stage_init(&st[0]);
    for (int i = 0; i < argc; i++) {
        char *t = argv[i];
        if (strcmp(t, "|") == 0) {
            if (st[n].argc == 0 || ++n >= MAX_STAGES)
                return -1;
            stage_init(&st[n]);
        } else if (t[0] == '<' || t[0] == '>') {
            int app = (t[0] == '>' && t[1] == '>');
            char *name = t + (app ? 2 : 1);
            if (!*name) {                          /* "> file" 처럼 떨어져 있으면 다음 토큰이 파일 이름 */
                if (++i >= argc)
                    return -1;
                name = argv[i];
            }
            if (t[0] == '<')
                st[n].in = name;
            else {
                st[n].out = name;
                st[n].append = app;
            }
        } else {
            if (st[n].argc >= ARGV_MAX - 1)
                return -1;
            st[n].argv[st[n].argc++] = t;
        }
    }
    if (st[n].argc == 0)
        return -1;
    *nstages = n + 1;
    return 0;
}

static void run_pipeline(int argc, char **argv) {
    struct stage st[MAX_STAGES];
    int ns = 0, bg = 0;

    if (split_stages(argc, argv, st, &ns, &bg) < 0) {
        err2("syntax error (put spaces around | < >)", "");
        return;
    }
    for (int i = 0; i < ns; i++) {
        if (st[i].in && i > 0) {
            err2("ambiguous input redirect: < only on the first command", "");
            return;
        }
        if (st[i].out && i < ns - 1) {
            err2("ambiguous output redirect: > only on the last command", "");
            return;
        }
        if (find_program(st[i].argv[0], st[i].path) < 0) {
            if (is_builtin(st[i].argv[0]))
                err2(st[i].argv[0], " is a shell builtin; only programs work with | and redirection");
            else
                err2(st[i].argv[0], ": no such program");
            return;
        }
    }

    int pids[MAX_STAGES];
    int started = 0, failed = 0;
    struct file *prev = 0;                         /* 앞 단계에서 이어진 파이프의 읽기 끝 */

    for (int i = 0; i < ns && !failed; i++) {
        struct file *in = prev, *out = 0, *next = 0;
        int err = 0;
        prev = 0;

        if (st[i].in) {
            in = file_open(st[i].in, O_RDONLY, &err);
            if (!in) {
                err2(st[i].in, ": cannot open for reading");
                failed = 1;
                break;
            }
        }
        if (i < ns - 1) {
            if (file_pipe(&next, &out) < 0) {
                err2("cannot create pipe", "");
                file_put(in);
                failed = 1;
                break;
            }
        } else if (st[i].out) {
            out = file_open(st[i].out, st[i].append ? O_APPEND : O_WRONLY, &err);
            if (!out) {
                err2(st[i].out, ": cannot open for writing");
                file_put(in);
                failed = 1;
                break;
            }
        }

        int pid = proc_spawn(st[i].path, st[i].argc, st[i].argv, in, out);
        file_put(in);                              /* 쉘이 쥔 참조는 놓는다: 이제 자식만 들고 있다 */
        file_put(out);                             /* (이래야 자식이 끝날 때 파이프가 "끝"을 알린다) */
        if (pid < 0) {
            err2(st[i].argv[0], ": cannot start");
            file_put(next);
            failed = 1;
            break;
        }
        pids[started++] = pid;
        prev = next;
    }
    file_put(prev);

    if (failed) {                                  /* 이미 시작된 단계는 정리 */
        int code;
        for (int k = 0; k < started; k++)
            task_kill(pids[k]);
        for (int k = 0; k < started; k++)
            task_wait(pids[k], &code);
        return;
    }

    if (bg) {
        vga_puts("[started pid");
        for (int k = 0; k < started; k++) {
            vga_putc(' ');
            vga_put_dec((uint32_t)pids[k]);
        }
        vga_puts("]\n");
        return;
    }

    task_set_foreground(pids, started);            /* Ctrl+C 가 파이프라인 전체를 향하게 */
    int code = 0;
    for (int k = 0; k < started; k++)
        task_wait(pids[k], &code);                 /* 마지막 단계의 종료 코드를 남긴다 */
    task_set_foreground(0, 0);
    keyboard_flush();
    if (code != 0) {
        vga_puts("[exit ");
        put_signed(code);
        vga_puts("]\n");
    }
}

static const struct command commands[] = {
    { "help",   "help [command]: list commands",              cmd_help   },
    { "clear",  "clear the screen",                           cmd_clear  },
    { "echo",   "print the arguments",                        cmd_echo   },
    { "pwd",    "print the working directory",                cmd_pwd    },
    { "cd",     "cd [dir]: change directory (default /home)", cmd_cd     },
    { "ls",     "ls [-l] [path...]: list files",              cmd_ls     },
    { "tree",   "tree [dir]: show the directory tree",        cmd_tree   },
    { "cat",    "cat <file>...: show files",                  cmd_cat    },
    { "mkdir",  "mkdir [-p] <dir>...: make directories",      cmd_mkdir  },
    { "rmdir",  "rmdir <dir>...: remove empty directories",   cmd_rmdir  },
    { "rm",     "rm [-r] [-f] <path>...: delete",             cmd_rm     },
    { "mv",     "mv <from> <to>: move or rename",             cmd_mv     },
    { "cp",     "cp <from> <to>: copy a file",                cmd_cp     },
    { "touch",  "touch <file>...: create / update the time",  cmd_touch  },
    { "stat",   "stat <path>...: details of a file",          cmd_stat   },
    { "date",   "date [-u] [+FORMAT] | date -s \"Y-M-D h:m:s\"", cmd_date    },
    { "tz",     "tz [+9|-5|KST|UTC]: show/set the timezone",  cmd_tz     },
    { "sleep",  "sleep <seconds>",                            cmd_sleep  },
    { "write",  "write <file> <text>: overwrite a file",      cmd_write  },
    { "append", "append <file> <text>: add a line",           cmd_append },
    { "df",     "disk usage",                                 cmd_df     },
    { "format", "format yes: erase the disk",                 cmd_format },
    { "run",    "run <prog> [args] [&]: start a program",     cmd_run    },
    { "ps",     "list tasks and processes",                   cmd_ps     },
    { "kill",   "kill <id>: stop a process",                  cmd_kill   },
    { "spawn",  "spawn [spin|short]: start a kernel task",    cmd_spawn  },
    { "uptime", "time since boot",                            cmd_uptime },
    { "mem",    "memory map and usage",                       cmd_mem    },
    { "memtest","test the memory allocators",                 cmd_memtest},
    { "fstest", "test the filesystem",                        cmd_fstest },
    { "reboot", "restart the machine",                        cmd_reboot },
    { "halt",   "stop the CPU",                               cmd_halt   },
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
    task_reap();                            /* 끝난 태스크 메모리 회수 */
    int argc = parse(line, argv);
    if (argc == 0)
        return;

    if (has_ops(argc, argv)) {              /* | < > 가 있으면 프로그램들을 연결해 실행 */
        run_pipeline(argc, argv);
        return;
    }
    for (const struct command *c = commands; c->name; c++) {
        if (strcmp(argv[0], c->name) == 0) {
            c->fn(argc, argv);
            return;
        }
    }
    int rc = run_program(argc, argv);        /* 명령이 아니면 프로그램 파일 이름으로 간주 */
    if (rc == FS_ENOENT || rc == FS_ENOFS || rc == FS_EINVAL) {
        vga_puts("Unknown command: ");
        vga_puts(argv[0]);
        vga_puts("  (try 'help')\n");
    } else if (rc < 0) {
        vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
        vga_puts("error: ");
        vga_puts(proc_strerror(rc));
        vga_putc('\n');
        vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    }
}

static void prompt(void) {
    char cwd[FS_PATH_MAX];
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_puts("os:");
    if (fs_getcwd(cwd, sizeof(cwd)) == FS_OK)
        vga_puts(cwd);
    else
        vga_putc('?');
    vga_puts("$ ");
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
