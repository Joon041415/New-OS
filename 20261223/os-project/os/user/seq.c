#include "ulib.h"

/* seq N 또는 seq A B: 숫자를 한 줄에 하나씩 출력 */
int main(int argc, char **argv) {
    if (argc < 2) {
        eprintf("usage: seq N   or   seq FIRST LAST\n");
        return 1;
    }
    int a = 1, b = atoi(argv[1]);
    if (argc > 2) {
        a = atoi(argv[1]);
        b = atoi(argv[2]);
    }
    for (int i = a; i <= b; i++)
        printf("%d\n", i);
    return 0;
}
