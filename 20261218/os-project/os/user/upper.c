#include "ulib.h"

/* 표준 입력을 대문자로 바꿔서 출력 */
int main(void) {
    if (isatty(0)) {
        eprintf("usage: <command> | upper\n");
        return 2;
    }
    char buf[256];
    int n;
    while ((n = read(0, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++)
            if (buf[i] >= 'a' && buf[i] <= 'z')
                buf[i] = (char)(buf[i] - 32);
        write(1, buf, (uint32_t)n);
    }
    return 0;
}
