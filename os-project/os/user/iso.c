#include "ulib.h"

/* iso <tag>: 같은 가상 주소의 전역 변수에 자기 태그를 쓰고 기다린다.
 * 다른 프로세스가 같은 프로그램을 동시에 실행해도 서로의 값이 바뀌지 않아야 한다. */
static volatile int g;
static unsigned char arr[4096];

int main(int argc, char **argv) {
    int tag = argc > 1 ? atoi(argv[1]) : 1;
    g = tag;
    memset(arr, tag, sizeof(arr));
    printf("iso %d: &g=0x%x started\n", tag, (uint32_t)&g);

    int ok = 1;
    for (int i = 0; i < 30; i++) {
        sleep_ms(50);
        if (g != tag)
            ok = 0;
        for (int j = 0; j < (int)sizeof(arr); j += 512)
            if (arr[j] != tag)
                ok = 0;
    }
    printf("iso %d: %s\n", tag, ok ? "memory intact" : "CORRUPTED!");
    return ok ? 0 : 1;
}
