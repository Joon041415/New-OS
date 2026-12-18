#include "ulib.h"

static char buf[8192];

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("usage: wc <file>\n");
        return 1;
    }
    int n = file_read(argv[1], buf, sizeof(buf));
    if (n < 0) {
        printf("wc: cannot read '%s' (error %d)\n", argv[1], n);
        return 1;
    }
    int lines = 0, words = 0, inword = 0;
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
    printf("%d lines, %d words, %d bytes  %s\n", lines, words, n, argv[1]);
    return 0;
}
