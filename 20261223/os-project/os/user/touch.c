#include "ulib.h"

/* touch <파일>...: 있으면 수정 시간을 지금으로, 없으면 빈 파일을 만든다 */
int main(int argc, char **argv) {
    int rc = 0;
    if (argc < 2) {
        eprintf("usage: touch <file>...\n");
        return 1;
    }
    for (int i = 1; i < argc; i++) {
        int r = touch(argv[i]);
        if (r < 0) {
            eprintf("touch: cannot touch '%s' (error %d)\n", argv[i], r);
            rc = 1;
        }
    }
    return rc;
}
