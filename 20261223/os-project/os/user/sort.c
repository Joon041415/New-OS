#include "ulib.h"

static char pool[8192];
static char *lines[256];

/* 표준 입력의 줄들을 사전순으로 정렬해서 출력 (최대 256줄, 8KB) */
int main(void) {
    if (isatty(0)) {
        eprintf("usage: <command> | sort\n");
        return 2;
    }
    char line[256];
    int n = 0, used = 0;
    while (n < 256 && readln(line, sizeof(line)) >= 0) {
        int len = (int)strlen(line) + 1;
        if (used + len > (int)sizeof(pool))
            break;
        memcpy(pool + used, line, (size_t)len);
        lines[n++] = pool + used;
        used += len;
    }
    for (int i = 1; i < n; i++) {                  /* 삽입 정렬 */
        char *key = lines[i];
        int j = i - 1;
        while (j >= 0 && strcmp(lines[j], key) > 0) {
            lines[j + 1] = lines[j];
            j--;
        }
        lines[j + 1] = key;
    }
    for (int i = 0; i < n; i++)
        printf("%s\n", lines[i]);
    return 0;
}
