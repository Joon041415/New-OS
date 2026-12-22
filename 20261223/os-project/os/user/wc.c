#include "ulib.h"

static void count(int fd, const char *label) {
    char buf[256];
    int n, lines = 0, words = 0, bytes = 0, inword = 0;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        bytes += n;
        for (int i = 0; i < n; i++) {
            if (buf[i] == '\n')
                lines++;
            if (buf[i] == ' ' || buf[i] == '\n' || buf[i] == '\t')
                inword = 0;
            else if (!inword) {
                inword = 1;
                words++;
            }
        }
    }
    printf("%d lines, %d words, %d bytes%s%s\n", lines, words, bytes, label ? "  " : "", label ? label : "");
}

/* wc [file...]: 줄/단어/바이트 수. 파일이 없으면 표준 입력(파이프, <)을 센다. */
int main(int argc, char **argv) {
    if (argc < 2) {
        if (isatty(0)) {
            eprintf("usage: wc <file>   or   <command> | wc\n");
            return 1;
        }
        count(0, 0);
        return 0;
    }
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        int fd = open(argv[i], O_RDONLY);
        if (fd < 0) {
            eprintf("wc: cannot read '%s' (error %d)\n", argv[i], fd);
            rc = 1;
            continue;
        }
        count(fd, argv[i]);
        close(fd);
    }
    return rc;
}
