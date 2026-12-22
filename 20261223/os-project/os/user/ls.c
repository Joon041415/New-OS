#include "ulib.h"

static struct abi_dirent ents[128];
static unsigned now_utc;
static int tz_min;

static void sort(int n) {
    for (int i = 1; i < n; i++) {
        struct abi_dirent key = ents[i];
        int j = i - 1;
        while (j >= 0 && strcmp(ents[j].name, key.name) > 0) {
            ents[j + 1] = ents[j];
            j--;
        }
        ents[j + 1] = key;
    }
}

static void put_mode(unsigned m) {
    char s[11];
    s[0] = S_ISDIR(m) ? 'd' : '-';
    for (int i = 0; i < 9; i++)
        s[1 + i] = (m & (0x100u >> i)) ? "rwxrwxrwx"[i] : '-';
    s[10] = 0;
    print(s);
}

static void put_entry(const struct abi_dirent *e, int tty, int longfmt) {
    int dir = S_ISDIR(e->mode);
    if (longfmt) {
        put_mode(e->mode);
        printf(" %6u ", dir ? 0u : e->size);
        char tb[13];
        time_fmt_ls(tb, e->mtime, now_utc, tz_min);
        printf("%s ", tb);
    }
    if (dir && tty)
        set_color(9, 0);                         /* 터미널일 때만 디렉터리를 파랗게 */
    print(e->name);
    if (dir && tty) {
        putchar('/');
        set_color(7, 0);
    }
}

static int width(const struct abi_dirent *e) {
    return (int)strlen(e->name) + (S_ISDIR(e->mode) ? 1 : 0);
}

static int list_dir(const char *path, int tty, int longfmt) {
    int n = 0;
    while (n < 128 && readdir(path, (uint32_t)n, &ents[n]) == 0)
        n++;
    sort(n);
    if (!tty || longfmt) {                       /* 파이프로 나가면 한 줄에 하나 (grep 등이 쓰기 좋게) */
        for (int i = 0; i < n; i++) {
            put_entry(&ents[i], tty, longfmt);
            putchar('\n');
        }
        return 0;
    }
    int w = 0;
    for (int i = 0; i < n; i++)
        if (width(&ents[i]) > w)
            w = width(&ents[i]);
    int colw = w + 2, cols = 80 / colw;
    if (cols < 1)
        cols = 1;
    int rows = (n + cols - 1) / cols;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            int i = c * rows + r;
            if (i >= n)
                break;
            put_entry(&ents[i], tty, 0);
            if ((c + 1) * rows + r < n)
                for (int k = width(&ents[i]); k < colw; k++)
                    putchar(' ');
        }
        putchar('\n');
    }
    return 0;
}

int main(int argc, char **argv) {
    int longfmt = 0, np = 0, rc = 0;
    const char *paths[16];
    int tty = isatty(1);
    get_time(&now_utc, &tz_min);
    for (int i = 1; i < argc && np < 16; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            for (const char *c = argv[i] + 1; *c; c++)
                if (*c == 'l')
                    longfmt = 1;
        } else {
            paths[np++] = argv[i];
        }
    }
    if (!np)
        paths[np++] = ".";
    for (int i = 0; i < np; i++) {
        struct abi_stat st;
        int r = stat(paths[i], &st);
        if (r < 0) {
            eprintf("ls: cannot access '%s' (error %d)\n", paths[i], r);
            rc = 1;
            continue;
        }
        if (np > 1)
            printf("%s:\n", paths[i]);
        if (S_ISDIR(st.mode)) {
            list_dir(paths[i], tty, longfmt);
        } else {
            struct abi_dirent e;
            memset(&e, 0, sizeof(e));
            const char *b = paths[i];
            for (const char *p = b; *p; p++)
                if (*p == '/' && p[1])
                    b = p + 1;
            memcpy(e.name, b, strlen(b) < 31 ? strlen(b) : 31);
            e.mode = st.mode;
            e.size = st.size;
            e.mtime = st.mtime;
            put_entry(&e, tty, longfmt);
            putchar('\n');
        }
        if (np > 1 && i < np - 1)
            putchar('\n');
    }
    return rc;
}
