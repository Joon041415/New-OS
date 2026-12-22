#include "ulib.h"

int main(int argc, char **argv) {
    if (argc != 3) {
        eprintf("usage: mv <from> <to>\n");
        return 1;
    }
    char dst[PATH_MAX];
    struct abi_stat st;
    if (stat(argv[2], &st) == 0 && S_ISDIR(st.mode)) {       /* 도착지가 디렉터리면 그 안으로 */
        const char *b = argv[1];
        for (const char *p = b; *p; p++)
            if (*p == '/' && p[1])
                b = p + 1;
        size_t dl = strlen(argv[2]), bl = strlen(b);
        if (dl + bl + 2 > PATH_MAX) {
            eprintf("mv: path too long\n");
            return 1;
        }
        memcpy(dst, argv[2], dl);
        if (dl && dst[dl - 1] != '/')
            dst[dl++] = '/';
        memcpy(dst + dl, b, bl + 1);
    } else {
        if (strlen(argv[2]) >= PATH_MAX) {
            eprintf("mv: path too long\n");
            return 1;
        }
        memcpy(dst, argv[2], strlen(argv[2]) + 1);
    }
    int r = rename(argv[1], dst);
    if (r < 0) {
        eprintf("mv: cannot move '%s' (error %d)\n", argv[1], r);
        return 1;
    }
    return 0;
}
