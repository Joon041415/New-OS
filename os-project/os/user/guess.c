#include "ulib.h"

/* 한 줄 입력 (백스페이스 지원). 중단되면 -1 */
static int readline(char *buf, int max) {
    int n = 0;
    for (;;) {
        int c = getchar();
        if (c < 0)
            return -1;
        if (c == '\n') {
            putchar('\n');
            buf[n] = 0;
            return n;
        }
        if (c == '\b') {
            if (n > 0) {
                n--;
                putchar('\b');
            }
        } else if (c >= 32 && c < 127 && n < max - 1) {
            buf[n++] = (char)c;
            putchar(c);
        }
    }
}

int main(void) {
    uint32_t seed = ticks() * 2654435761u;
    int secret = 1 + (int)((seed >> 16) % 100);
    int tries = 0;
    char line[16];

    set_color(14, 0);
    printf("Guess the number (1-100). Type q to quit.\n");
    set_color(7, 0);
    for (;;) {
        printf("> ");
        if (readline(line, sizeof(line)) < 0)
            return 1;
        if (line[0] == 'q')
            return 0;
        int g = atoi(line);
        tries++;
        if (g < secret)
            printf("higher\n");
        else if (g > secret)
            printf("lower\n");
        else {
            printf("Correct! %d tries.\n", tries);
            return 0;
        }
    }
}
