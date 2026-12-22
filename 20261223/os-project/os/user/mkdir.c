#include "ulib.h"

int main(int argc, char **argv) {
    int parents = 0, rc = 0, any = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            for (const char *c = argv[i] + 1; *c; c++)
                if (*c == 'p')
                    parents = 1;
            continue;
        }
        any = 1;
        char path[PATH_MAX];
        if (strlen(argv[i]) >= PATH_MAX) {
            eprintf("mkdir: path too long\n");
            rc = 1;
            continue;
        }
        memcpy(path, argv[i], strlen(argv[i]) + 1);
        if (parents) {                               /* -p: 중간 디렉터리도 차례로 */
            for (char *p = path + 1; *p; p++) {
                if (*p == '/') {
                    *p = 0;
                    mkdir(path);
                    *p = '/';
                }
            }
        }
        int r = mkdir(path);
        if (r < 0 && !(parents && r == -42)) {       /* -42: 이미 있음 */
            eprintf("mkdir: cannot create '%s' (error %d)\n", argv[i], r);
            rc = 1;
        }
    }
    if (!any) {
        eprintf("usage: mkdir [-p] <dir>...\n");
        return 1;
    }
    return rc;
}
