#include "ulib.h"

/* count [n]: 0.5초마다 숫자를 센다 (기본 5). 자는 동안 CPU 는 다른 태스크가 쓴다. */
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 5;
    for (int i = 1; i <= n; i++) {
        printf("[pid %d] %d/%d\n", getpid(), i, n);
        sleep_ms(500);
    }
    return 0;
}
