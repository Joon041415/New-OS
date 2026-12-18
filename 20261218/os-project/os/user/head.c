#include "ulib.h"

/* head [N]: 표준 입력의 앞 N줄 (기본 10). 다 읽기 전에 끝내면 앞쪽 프로그램은 조용히 종료된다. */
int main(int argc, char **argv) {
    if (isatty(0)) {
        eprintf("usage: <command> | head [N]\n");
        return 2;
    }
    int n = argc > 1 ? atoi(argv[1]) : 10;
    char line[256];
    for (int i = 0; i < n && readln(line, sizeof(line)) >= 0; i++)
        printf("%s\n", line);
    return 0;
}
