#include "ulib.h"

static int contains(const char *s, const char *pat) {
    for (; *s; s++) {
        const char *a = s, *b = pat;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (!*b)
            return 1;
    }
    return 0;
}

/* grep <글자>: 표준 입력에서 그 글자가 들어 있는 줄만 출력 */
int main(int argc, char **argv) {
    if (argc < 2 || isatty(0)) {
        eprintf("usage: <command> | grep <text>      or      grep <text> < file\n");
        return 2;
    }
    char line[256];
    int found = 0;
    while (readln(line, sizeof(line)) >= 0) {
        if (contains(line, argv[1])) {
            printf("%s\n", line);
            found = 1;
        }
    }
    return found ? 0 : 1;
}
