/* 파일과 디렉터리를 다루는 쉘 내장 명령들. 리눅스 명령과 비슷하게 동작한다. */
#include <stdint.h>
#include "shfs.h"
#include "fs.h"
#include "blk.h"
#include "heap.h"
#include "string.h"
#include "vga.h"
#include "task.h"
#include "clock.h"
#include "timeutil.h"

#define MAXARGS   16
#define LINE_MAX  128

/* ---------------- 공통 도우미 ---------------- */

static void pad_dec(uint32_t v, int width) {
    int digits = 1;
    for (uint32_t t = v; t >= 10; t /= 10)
        digits++;
    for (; digits < width; digits++)
        vga_putc(' ');
    vga_put_dec(v);
}

/* "명령: 대상: 오류 이유" 형식으로 빨갛게 출력 */
static void report(const char *cmd, const char *target, int rc) {
    vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
    vga_puts(cmd);
    vga_puts(": ");
    if (target) {
        vga_puts(target);
        vga_puts(": ");
    }
    vga_puts(fs_strerror(rc));
    vga_putc('\n');
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

static const char *base_name(const char *path) {
    const char *b = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' && p[1])
            b = p + 1;
    return b;
}

/* dir + "/" + name */
static int join_path(char *out, const char *dir, const char *name) {
    size_t dl = strlen(dir), nl = strlen(name);
    if (dl + nl + 2 > FS_PATH_MAX)
        return FS_EINVAL;
    memcpy(out, dir, dl);
    if (dl && dir[dl - 1] != '/')
        out[dl++] = '/';
    memcpy(out + dl, name, nl + 1);
    return FS_OK;
}

static int is_dir_path(const char *path) {
    struct fs_stat st;
    return fs_stat(path, &st) == FS_OK && FS_ISDIR(st.mode);
}

/* mv/cp 의 도착지: 도착지가 기존 디렉터리면 그 안에 같은 이름으로 넣는다 */
static int dest_path(char *out, const char *src, const char *dst) {
    if (is_dir_path(dst))
        return join_path(out, dst, base_name(src));
    if (strlen(dst) >= FS_PATH_MAX)
        return FS_EINVAL;
    memcpy(out, dst, strlen(dst) + 1);
    return FS_OK;
}

static void sort_entries(struct fs_entry *e, int n) {
    for (int i = 1; i < n; i++) {
        struct fs_entry key = e[i];
        int j = i - 1;
        while (j >= 0 && strcmp(e[j].name, key.name) > 0) {
            e[j + 1] = e[j];
            j--;
        }
        e[j + 1] = key;
    }
}

static void put_name(const struct fs_entry *e) {
    if (FS_ISDIR(e->mode)) {
        vga_set_color(VGA_LIGHT_BLUE, VGA_BLACK);
        vga_puts(e->name);
        vga_putc('/');
        vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    } else {
        vga_puts(e->name);
    }
}

static int name_width(const struct fs_entry *e) {
    return (int)strlen(e->name) + (FS_ISDIR(e->mode) ? 1 : 0);
}

/* ---------------- ls ---------------- */

static void put_mode(uint16_t m) {
    char s[11];
    s[0] = FS_ISDIR(m) ? 'd' : '-';
    for (int i = 0; i < 9; i++)
        s[1 + i] = (m & (0x100 >> i)) ? "rwxrwxrwx"[i] : '-';
    s[10] = '\0';
    vga_puts(s);
}

static uint32_t ls_now;
static int ls_tz;

static void ls_entries(struct fs_entry *e, int n, int longfmt) {
    if (longfmt) {
        for (int i = 0; i < n; i++) {
            put_mode(e[i].mode);
            vga_putc(' ');
            pad_dec(FS_ISDIR(e[i].mode) ? 0 : e[i].size, 6);
            vga_putc(' ');
            char tb[13];
            time_fmt_ls(tb, e[i].mtime, ls_now, ls_tz);
            vga_puts(tb);
            vga_putc(' ');
            put_name(&e[i]);
            vga_putc('\n');
        }
        return;
    }
    int w = 0;
    for (int i = 0; i < n; i++)
        if (name_width(&e[i]) > w)
            w = name_width(&e[i]);
    int colw = w + 2;
    int cols = 80 / colw;
    if (cols < 1)
        cols = 1;
    int rows = (n + cols - 1) / cols;
    for (int r = 0; r < rows; r++) {                  /* 세로 방향으로 채운다 (리눅스 ls 와 같게) */
        for (int c = 0; c < cols; c++) {
            int i = c * rows + r;
            if (i >= n)
                break;
            put_name(&e[i]);
            for (int k = name_width(&e[i]); k < colw && c < cols - 1 && (c + 1) * rows + r < n; k++)
                vga_putc(' ');
        }
        vga_putc('\n');
    }
}

static void ls_path(const char *path, int longfmt) {
    struct fs_stat st;
    int rc = fs_stat(path, &st);
    if (rc != FS_OK) {
        report("ls", path, rc);
        return;
    }
    if (!FS_ISDIR(st.mode)) {                         /* 파일 하나를 직접 지정한 경우 */
        struct fs_entry e;
        memset(&e, 0, sizeof(e));
        memcpy(e.name, base_name(path), strlen(base_name(path)) < FS_NAME_MAX ? strlen(base_name(path)) : FS_NAME_MAX);
        e.mode = st.mode;
        e.size = st.size;
        e.mtime = st.mtime;
        ls_entries(&e, 1, longfmt);
        return;
    }
    struct fs_entry *list = kmalloc(sizeof(*list) * FS_LIST_MAX);
    if (!list) {
        report("ls", 0, FS_EIO);
        return;
    }
    int n = fs_list(path, list, FS_LIST_MAX);
    if (n < 0) {
        report("ls", path, n);
    } else {
        sort_entries(list, n);
        ls_entries(list, n, longfmt);
    }
    kfree(list);
}

void cmd_ls(int argc, char **argv) {
    int longfmt = 0, np = 0;
    const char *paths[MAXARGS];
    ls_now = clock_now();
    ls_tz = clock_tz();
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            for (const char *c = argv[i] + 1; *c; c++)
                if (*c == 'l')
                    longfmt = 1;
        } else {
            paths[np++] = argv[i];
        }
    }
    if (np == 0)
        paths[np++] = ".";
    for (int i = 0; i < np; i++) {
        if (np > 1) {
            vga_puts(paths[i]);
            vga_puts(":\n");
        }
        ls_path(paths[i], longfmt);
        if (np > 1 && i < np - 1)
            vga_putc('\n');
    }
}

/* ---------------- cat / write / append / touch ---------------- */

void cmd_cat(int argc, char **argv) {
    if (argc < 2) {
        vga_puts("usage: cat <file>...\n");
        return;
    }
    for (int a = 1; a < argc; a++) {
        int size = fs_size(argv[a]);
        if (size < 0) {
            report("cat", argv[a], size);
            continue;
        }
        char *buf = kmalloc((size_t)size + 1);
        if (!buf) {
            vga_puts("cat: out of memory\n");
            return;
        }
        int n = fs_read(argv[a], buf, (uint32_t)size);
        if (n < 0) {
            report("cat", argv[a], n);
        } else {
            for (int i = 0; i < n; i++) {
                char c = buf[i];
                vga_putc((c == '\n' || c == '\t' || (c >= 32 && c < 127)) ? c : '.');
            }
            if (n > 0 && buf[n - 1] != '\n')
                vga_putc('\n');
        }
        kfree(buf);
    }
}

/* argv[first..] 를 공백으로 이어 붙이고 끝에 줄바꿈을 붙인다. 길이를 돌려준다. */
static uint32_t join_args(int argc, char **argv, int first, char *out) {
    uint32_t len = 0;
    for (int i = first; i < argc; i++) {
        if (i > first)
            out[len++] = ' ';
        for (const char *p = argv[i]; *p; p++)
            out[len++] = *p;
    }
    if (len > 0)
        out[len++] = '\n';
    return len;
}

void cmd_write(int argc, char **argv) {
    if (argc < 2) {
        vga_puts("usage: write <file> [text...]   (overwrites)\n");
        return;
    }
    char line[LINE_MAX + 2];
    uint32_t len = join_args(argc, argv, 2, line);
    int rc = fs_write(argv[1], line, len);
    if (rc < 0)
        report("write", argv[1], rc);
}

void cmd_append(int argc, char **argv) {
    if (argc < 3) {
        vga_puts("usage: append <file> <text...>\n");
        return;
    }
    char line[LINE_MAX + 2];
    uint32_t len = join_args(argc, argv, 2, line);

    int old = fs_size(argv[1]);
    if (old == FS_ENOENT)
        old = 0;
    else if (old < 0) {
        report("append", argv[1], old);
        return;
    }
    uint8_t *buf = kmalloc((size_t)old + len);
    if (!buf) {
        vga_puts("append: out of memory\n");
        return;
    }
    int rc = 0;
    if (old > 0)
        rc = fs_read(argv[1], buf, (uint32_t)old);
    if (rc >= 0) {
        memcpy(buf + old, line, len);
        rc = fs_write(argv[1], buf, (uint32_t)old + len);
    }
    if (rc < 0)
        report("append", argv[1], rc);
    kfree(buf);
}

void cmd_touch(int argc, char **argv) {
    if (argc < 2) {
        vga_puts("usage: touch <file>...\n");
        return;
    }
    for (int i = 1; i < argc; i++) {
        int rc = fs_touch(argv[i]);                   /* 있으면 수정 시간을 지금으로, 없으면 만든다 */
        if (rc < 0)
            report("touch", argv[i], rc);
    }
}

/* ---------------- 디렉터리 명령 ---------------- */

void cmd_pwd(int argc, char **argv) {
    (void)argc; (void)argv;
    char cwd[FS_PATH_MAX];
    int rc = fs_getcwd(cwd, sizeof(cwd));
    if (rc < 0) {
        report("pwd", 0, rc);
        return;
    }
    vga_puts(cwd);
    vga_putc('\n');
}

void cmd_cd(int argc, char **argv) {
    const char *target = argc > 1 ? argv[1] : "/home";   /* 인자가 없으면 홈 */
    int rc = fs_chdir(target);
    if (rc < 0)
        report("cd", target, rc);
}

void cmd_mkdir(int argc, char **argv) {
    int parents = 0, any = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            for (const char *c = argv[i] + 1; *c; c++)
                if (*c == 'p')
                    parents = 1;
            continue;
        }
        any = 1;
        char path[FS_PATH_MAX];
        if (strlen(argv[i]) >= FS_PATH_MAX) {
            report("mkdir", argv[i], FS_EINVAL);
            continue;
        }
        memcpy(path, argv[i], strlen(argv[i]) + 1);
        if (parents) {                                   /* mkdir -p: 중간 디렉터리도 차례로 만든다 */
            for (char *p = path + 1; *p; p++) {
                if (*p == '/') {
                    *p = '\0';
                    int rc = fs_mkdir(path);
                    *p = '/';
                    if (rc < 0 && rc != FS_EEXIST) {
                        report("mkdir", path, rc);
                        break;
                    }
                }
            }
        }
        int rc = fs_mkdir(path);
        if (rc < 0 && !(parents && rc == FS_EEXIST))
            report("mkdir", argv[i], rc);
    }
    if (!any)
        vga_puts("usage: mkdir [-p] <dir>...\n");
}

void cmd_rmdir(int argc, char **argv) {
    if (argc < 2) {
        vga_puts("usage: rmdir <dir>...\n");
        return;
    }
    for (int i = 1; i < argc; i++) {
        int rc = fs_rmdir(argv[i]);
        if (rc < 0)
            report("rmdir", argv[i], rc);
    }
}

/* rm -r: 안쪽부터 비운 뒤 디렉터리를 지운다 */
static int rm_tree(const char *path, int depth) {
    if (depth > 8)
        return FS_EINVAL;
    struct fs_entry *list = kmalloc(sizeof(*list) * FS_LIST_MAX);
    if (!list)
        return FS_EIO;
    int n = fs_list(path, list, FS_LIST_MAX);
    int rc = n < 0 ? n : FS_OK;
    for (int i = 0; i < n && rc == FS_OK; i++) {
        char child[FS_PATH_MAX];
        rc = join_path(child, path, list[i].name);
        if (rc == FS_OK)
            rc = FS_ISDIR(list[i].mode) ? rm_tree(child, depth + 1) : fs_delete(child);
    }
    kfree(list);
    return rc == FS_OK ? fs_rmdir(path) : rc;
}

void cmd_rm(int argc, char **argv) {
    int recursive = 0, force = 0, any = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            for (const char *c = argv[i] + 1; *c; c++) {
                if (*c == 'r' || *c == 'R')
                    recursive = 1;
                else if (*c == 'f')
                    force = 1;
            }
            continue;
        }
        any = 1;
        struct fs_stat st;
        int rc = fs_stat(argv[i], &st);
        if (rc == FS_OK)
            rc = FS_ISDIR(st.mode) ? (recursive ? rm_tree(argv[i], 0) : FS_EISDIR) : fs_delete(argv[i]);
        if (rc < 0 && !(force && rc == FS_ENOENT)) {
            if (rc == FS_EISDIR && !recursive)
                report("rm", argv[i], rc), vga_puts("      (use rm -r to remove directories)\n");
            else
                report("rm", argv[i], rc);
        }
    }
    if (!any)
        vga_puts("usage: rm [-r] [-f] <path>...\n");
}

void cmd_mv(int argc, char **argv) {
    if (argc != 3) {
        vga_puts("usage: mv <from> <to>\n");
        return;
    }
    char dst[FS_PATH_MAX];
    int rc = dest_path(dst, argv[1], argv[2]);
    if (rc == FS_OK)
        rc = fs_rename(argv[1], dst);
    if (rc < 0)
        report("mv", argv[1], rc);
}

void cmd_cp(int argc, char **argv) {
    if (argc != 3) {
        vga_puts("usage: cp <from> <to>   (files only)\n");
        return;
    }
    int size = fs_size(argv[1]);
    if (size < 0) {
        report("cp", argv[1], size);
        return;
    }
    char dst[FS_PATH_MAX];
    int rc = dest_path(dst, argv[1], argv[2]);
    uint8_t *buf = rc == FS_OK ? kmalloc((size_t)size + 1) : 0;
    if (rc == FS_OK && !buf)
        rc = FS_EIO;
    if (rc == FS_OK) {
        rc = fs_read(argv[1], buf, (uint32_t)size);
        if (rc >= 0)
            rc = fs_write(dst, buf, (uint32_t)size);
    }
    kfree(buf);
    if (rc < 0)
        report("cp", argv[2], rc);
}

/* ---------------- stat ---------------- */

static void put_octal3(unsigned v) {
    vga_putc((char)('0' + ((v >> 6) & 7)));
    vga_putc((char)('0' + ((v >> 3) & 7)));
    vga_putc((char)('0' + (v & 7)));
}

void cmd_stat(int argc, char **argv) {
    if (argc < 2) {
        vga_puts("usage: stat <path>...\n");
        return;
    }
    for (int i = 1; i < argc; i++) {
        struct fs_stat st;
        int rc = fs_stat(argv[i], &st);
        if (rc < 0) {
            report("stat", argv[i], rc);
            continue;
        }
        vga_puts("  File: ");
        vga_puts(argv[i]);
        vga_puts("\n  Size: ");
        vga_put_dec(st.size);
        vga_puts(FS_ISDIR(st.mode) ? "   (directory)\n" : "   (regular file)\n");
        vga_puts("  Mode: ");
        put_mode(st.mode);
        vga_puts(" (0");
        put_octal3(st.mode);
        vga_puts(")   Inode: ");
        vga_put_dec(st.ino);
        vga_puts("   Links: ");
        vga_put_dec(st.nlink);
        vga_puts("\nModify: ");
        if (st.mtime == 0) {
            vga_puts("-\n");
        } else {
            char tb[48];
            time_strftime(tb, sizeof(tb), "%F %T %Z", st.mtime, clock_tz());
            vga_puts(tb);
            vga_putc('\n');
        }
    }
}

/* ---------------- tree ---------------- */

static void tree_rec(const char *path, const char *prefix, int depth, int *dirs, int *files) {
    if (depth > 6)
        return;
    struct fs_entry *list = kmalloc(sizeof(*list) * FS_LIST_MAX);
    if (!list)
        return;
    int n = fs_list(path, list, FS_LIST_MAX);
    if (n > 0)
        sort_entries(list, n);
    for (int i = 0; i < n; i++) {
        int last = (i == n - 1);
        vga_puts(prefix);
        vga_puts(last ? "`-- " : "|-- ");
        put_name(&list[i]);
        vga_putc('\n');
        if (FS_ISDIR(list[i].mode)) {
            (*dirs)++;
            char child[FS_PATH_MAX], next[40];
            if (join_path(child, path, list[i].name) == FS_OK && strlen(prefix) + 4 < sizeof(next)) {
                memcpy(next, prefix, strlen(prefix) + 1);
                strcat_s(next, last ? "    " : "|   ");
                tree_rec(child, next, depth + 1, dirs, files);
            }
        } else {
            (*files)++;
        }
    }
    kfree(list);
}

void cmd_tree(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : ".";
    struct fs_stat st;
    int rc = fs_stat(path, &st);
    if (rc < 0 || !FS_ISDIR(st.mode)) {
        report("tree", path, rc < 0 ? rc : FS_ENOTDIR);
        return;
    }
    int dirs = 0, files = 0;
    vga_puts(path);
    vga_putc('\n');
    tree_rec(path, "", 0, &dirs, &files);
    vga_put_dec((uint32_t)dirs);
    vga_puts(" directories, ");
    vga_put_dec((uint32_t)files);
    vga_puts(" files\n");
}

/* ---------------- df / format ---------------- */

void cmd_df(int argc, char **argv) {
    (void)argc; (void)argv;
    vga_puts("Device: ");
    vga_puts(blk_name());
    vga_puts(", ");
    vga_put_dec(blk_sectors() / 2);
    vga_puts(" KB\n");

    struct fs_info fi;
    int rc = fs_info(&fi);
    if (rc < 0) {
        report("df", 0, rc);
        return;
    }
    vga_puts("Files: ");
    vga_put_dec(fi.files);
    vga_puts("   Dirs: ");
    vga_put_dec(fi.dirs);
    vga_puts("   Free inodes: ");
    vga_put_dec(fi.inodes_free);
    vga_puts("\nFree: ");
    vga_put_dec(fi.free_sectors / 2);
    vga_puts(" KB of ");
    vga_put_dec(fi.total_sectors / 2);
    vga_puts(" KB   Max file: ");
    vga_put_dec(FS_MAX_FILE_SIZE);
    vga_puts(" B\n");
}

void cmd_format(int argc, char **argv) {
    if (argc < 2 || strcmp(argv[1], "yes") != 0) {
        vga_puts("This ERASES all files. Type 'format yes' to confirm.\n");
        return;
    }
    int rc = fs_format();
    if (rc < 0)
        report("format", 0, rc);
    else
        vga_puts("Formatted (created /bin /home /tmp /etc).\n");
}

/* ---------------- fstest: 파일시스템 자가 점검 ----------------
 * /tmp/_fstest 안에서만 만들고 지우며, 시작할 때의 작업 디렉터리로 돌아온다. */

static int t_total, t_fails;

static void expect(const char *name, int ok) {
    t_total++;
    if (!ok) {
        t_fails++;
        vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
        vga_puts("  [FAIL] ");
        vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
        vga_puts(name);
        vga_putc('\n');
    }
}

static int read_is(const char *path, const char *want) {
    char buf[64];
    int n = fs_read(path, buf, sizeof(buf));
    return n == (int)strlen(want) && memcmp(buf, want, (size_t)n) == 0;
}

static int cwd_is(const char *want) {
    char cwd[FS_PATH_MAX];
    return fs_getcwd(cwd, sizeof(cwd)) == FS_OK && strcmp(cwd, want) == 0;
}

void cmd_fstest(int argc, char **argv) {
    (void)argc; (void)argv;
    t_total = t_fails = 0;
    struct fs_info before, after;
    if (fs_info(&before) < 0) {
        report("fstest", 0, FS_ENOFS);
        return;
    }
    char saved[FS_PATH_MAX];
    fs_getcwd(saved, sizeof(saved));
    fs_chdir("/");
    fs_chdir("/tmp");
    char name[FS_NAME_MAX + 1];

    /* 디렉터리 만들기 */
    expect("mkdir", fs_mkdir("/tmp/_t") == FS_OK);
    expect("mkdir existing -> EEXIST", fs_mkdir("/tmp/_t") == FS_EEXIST);
    expect("nested mkdir", fs_mkdir("/tmp/_t/a") == FS_OK && fs_mkdir("/tmp/_t/a/b") == FS_OK);
    expect("mkdir under missing parent -> ENOENT", fs_mkdir("/tmp/_t/x/y") == FS_ENOENT);
    expect("mkdir under a file -> ENOTDIR", fs_write("/tmp/_t/file", "x", 1) == FS_OK &&
                                            fs_mkdir("/tmp/_t/file/d") == FS_ENOTDIR);

    /* 절대/상대 경로, "." 과 ".." */
    expect("write + read (absolute path)", fs_write("/tmp/_t/a/b/f.txt", "hello", 5) == FS_OK &&
                                           read_is("/tmp/_t/a/b/f.txt", "hello"));
    expect("cd absolute + getcwd", fs_chdir("/tmp/_t/a") == FS_OK && cwd_is("/tmp/_t/a"));
    expect("relative read", read_is("b/f.txt", "hello") && read_is("./b/f.txt", "hello"));
    expect("cd .. and ../..", fs_chdir("b") == FS_OK && cwd_is("/tmp/_t/a/b") &&
                              read_is("../b/f.txt", "hello") && read_is("../../a/b/f.txt", "hello") &&
                              fs_chdir("../..") == FS_OK && cwd_is("/tmp/_t"));
    expect("cd / and .. at root stays", fs_chdir("/") == FS_OK && cwd_is("/") &&
                                        fs_chdir("..") == FS_OK && cwd_is("/") &&
                                        read_is("tmp/_t/a/b/f.txt", "hello"));
    expect("cd to a file -> ENOTDIR", fs_chdir("/tmp/_t/file") == FS_ENOTDIR);
    expect("cd to missing -> ENOENT", fs_chdir("/nope") == FS_ENOENT);

    /* stat / 목록 */
    struct fs_stat st;
    expect("stat dir and file", fs_stat("/tmp/_t/a", &st) == FS_OK && FS_ISDIR(st.mode) && st.nlink == 3 &&
                                fs_stat("/tmp/_t/a/b/f.txt", &st) == FS_OK && !FS_ISDIR(st.mode) && st.size == 5);
    struct fs_entry *list = kmalloc(sizeof(*list) * FS_LIST_MAX);
    int n = list ? fs_list("/tmp/_t", list, FS_LIST_MAX) : -1;
    expect("list shows a, file (no . or ..)", n == 2);
    kfree(list);

    /* 수정 시간 */
    uint32_t t_now = clock_now();
    expect("new file has a modification time (about now)", fs_stat("/tmp/_t/a/b/f.txt", &st) == FS_OK &&
                                                           st.mtime != 0 && st.mtime + 5 >= t_now && st.mtime <= t_now + 1);
    uint32_t m_before = st.mtime;
    task_sleep(1100);                                         /* 시계가 한 칸 넘어가게 */
    expect("touch updates the time of an existing file", fs_touch("/tmp/_t/a/b/f.txt") == FS_OK &&
                                                         fs_stat("/tmp/_t/a/b/f.txt", &st) == FS_OK && st.mtime > m_before &&
                                                         st.size == 5);
    expect("touch creates a missing file", fs_touch("/tmp/_t/touched") == FS_OK && fs_size("/tmp/_t/touched") == 0);
    expect("directory time changes when entries change", fs_stat("/tmp/_t", &st) == FS_OK && st.mtime > m_before);
    fs_delete("/tmp/_t/touched");

    /* 이름 바꾸기 / 이동 */
    expect("rename file", fs_rename("/tmp/_t/a/b/f.txt", "/tmp/_t/a/b/g.txt") == FS_OK &&
                          fs_size("/tmp/_t/a/b/f.txt") == FS_ENOENT && read_is("/tmp/_t/a/b/g.txt", "hello"));
    expect("move file to another dir", fs_rename("/tmp/_t/a/b/g.txt", "/tmp/_t/g.txt") == FS_OK &&
                                       read_is("/tmp/_t/g.txt", "hello"));
    expect("rename over existing file replaces it", fs_write("/tmp/_t/h.txt", "old", 3) == FS_OK &&
                                                    fs_rename("/tmp/_t/g.txt", "/tmp/_t/h.txt") == FS_OK &&
                                                    read_is("/tmp/_t/h.txt", "hello") &&
                                                    fs_size("/tmp/_t/g.txt") == FS_ENOENT);
    expect("move directory (contents follow)", fs_write("/tmp/_t/a/b/k.txt", "kk", 2) == FS_OK &&
                                               fs_rename("/tmp/_t/a/b", "/tmp/_t/b2") == FS_OK &&
                                               read_is("/tmp/_t/b2/k.txt", "kk"));
    expect("moved dir '..' points to new parent", fs_chdir("/tmp/_t/b2") == FS_OK && fs_chdir("..") == FS_OK &&
                                                  cwd_is("/tmp/_t") && fs_chdir("/") == FS_OK);
    expect("dir into itself -> EINVAL", fs_rename("/tmp/_t/a", "/tmp/_t/a/zz") == FS_EINVAL);
    expect("dir over a file -> ENOTDIR", fs_rename("/tmp/_t/a", "/tmp/_t/h.txt") == FS_ENOTDIR);
    expect("rename missing -> ENOENT", fs_rename("/tmp/_t/none", "/tmp/_t/x") == FS_ENOENT);

    /* 삭제 규칙 */
    expect("delete on a dir -> EISDIR", fs_delete("/tmp/_t/a") == FS_EISDIR);
    expect("rmdir on a file -> ENOTDIR", fs_rmdir("/tmp/_t/h.txt") == FS_ENOTDIR);
    expect("rmdir non-empty -> ENOTEMPTY", fs_rmdir("/tmp/_t/b2") == FS_ENOTEMPTY);
    expect("rmdir current dir -> EBUSY", fs_chdir("/tmp/_t/a") == FS_OK && fs_rmdir("/tmp/_t/a") == FS_EBUSY &&
                                         fs_chdir("/") == FS_OK);
    expect("rmdir root -> error", fs_rmdir("/") != FS_OK);

    /* 이름 규칙 */
    expect("bad names rejected", fs_write("/tmp/_t/a b", "x", 1) == FS_EINVAL &&
                                 fs_write("/tmp/_t/0123456789012345678901234567890", "x", 1) == FS_EINVAL &&
                                 fs_mkdir("/tmp/_t/.") == FS_EEXIST && fs_write("/tmp/_t/..", "x", 1) == FS_EINVAL);

    /* 큰 파일 */
    uint8_t *big = kmalloc(FS_MAX_FILE_SIZE + 1);
    uint8_t *chk = kmalloc(FS_MAX_FILE_SIZE + 1);
    if (big && chk) {
        for (int i = 0; i < FS_MAX_FILE_SIZE + 1; i++)
            big[i] = (uint8_t)(i * 7 + 3);
        expect("8192-byte file round trip", fs_write("/tmp/_t/big", big, FS_MAX_FILE_SIZE) == FS_OK &&
                                            fs_read("/tmp/_t/big", chk, FS_MAX_FILE_SIZE + 1) == FS_MAX_FILE_SIZE &&
                                            memcmp(big, chk, FS_MAX_FILE_SIZE) == 0);
        expect("8193 bytes rejected", fs_write("/tmp/_t/big2", big, FS_MAX_FILE_SIZE + 1) == FS_ETOOBIG);
    } else {
        expect("allocate test buffers", 0);
    }
    kfree(big);
    kfree(chk);

    /* 디렉터리가 한 섹터(16항목)를 넘어 자라는지 */
    expect("make /tmp/_t/many", fs_mkdir("/tmp/_t/many") == FS_OK);
    int made = 0;
    for (int i = 0; i < 40; i++) {
        memcpy(name, "/tmp/_t/many/f", 14);
        name[14] = (char)('0' + i / 10);
        name[15] = (char)('0' + i % 10);
        name[16] = '\0';
        if (fs_write(name, "x", 1) == FS_OK)
            made++;
    }
    expect("40 files in one directory (spans 3 sectors)", made == 40);
    list = kmalloc(sizeof(*list) * FS_LIST_MAX);
    n = list ? fs_list("/tmp/_t/many", list, FS_LIST_MAX) : -1;
    expect("list returns 40", n == 40);
    kfree(list);
    expect("lookup last file", read_is("/tmp/_t/many/f39", "x"));
    for (int i = 0; i < 40; i += 2) {                          /* 중간 항목을 지우고 다시 채워 빈 칸 재사용 확인 */
        memcpy(name, "/tmp/_t/many/f", 14);
        name[14] = (char)('0' + i / 10);
        name[15] = (char)('0' + i % 10);
        name[16] = '\0';
        fs_delete(name);
    }
    expect("freed slots are reused", fs_write("/tmp/_t/many/new1", "n", 1) == FS_OK && fs_write("/tmp/_t/many/new2", "n", 1) == FS_OK);

    /* 다시 읽어도 같은가 (디스크 메타데이터가 맞는지) */
    expect("remount keeps everything", fs_remount() == FS_OK && read_is("/tmp/_t/h.txt", "hello") &&
                                       read_is("/tmp/_t/b2/k.txt", "kk") && read_is("/tmp/_t/many/new2", "n"));

    /* 정리 */
    fs_chdir("/");
    list = kmalloc(sizeof(*list) * FS_LIST_MAX);
    n = list ? fs_list("/tmp/_t/many", list, FS_LIST_MAX) : 0;
    for (int i = 0; i < n; i++) {
        char p[FS_PATH_MAX];
        join_path(p, "/tmp/_t/many", list[i].name);
        fs_delete(p);
    }
    kfree(list);
    expect("cleanup", fs_rmdir("/tmp/_t/many") == FS_OK && fs_delete("/tmp/_t/big") == FS_OK &&
                      fs_delete("/tmp/_t/h.txt") == FS_OK && fs_delete("/tmp/_t/file") == FS_OK &&
                      fs_delete("/tmp/_t/b2/k.txt") == FS_OK && fs_rmdir("/tmp/_t/b2") == FS_OK &&
                      fs_rmdir("/tmp/_t/a") == FS_OK && fs_rmdir("/tmp/_t") == FS_OK);
    fs_info(&after);
    expect("space, files and dirs restored", after.free_sectors == before.free_sectors &&
                                             after.files == before.files && after.dirs == before.dirs);
    fs_chdir(saved);
    expect("working directory restored", cwd_is(saved));

    vga_put_dec((uint32_t)t_total);
    vga_puts(" checks, ");
    if (t_fails) {
        vga_put_dec((uint32_t)t_fails);
        vga_puts(" FAILED\n");
    } else {
        vga_puts("all passed\n");
    }
}
