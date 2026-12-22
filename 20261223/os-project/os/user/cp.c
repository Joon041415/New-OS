#include "ulib.h"

static char buf[8192];

int main(int argc, char **argv) {
    if (argc != 3) {
        eprintf("usage: cp <src> <dst>   (files only)\n");
        return 1;
    }
    int n = file_read(argv[1], buf, sizeof(buf));
    if (n < 0) {
        eprintf("cp: cannot read '%s' (error %d)\n", argv[1], n);
        return 1;
    }
    char dst[PATH_MAX];
    struct abi_stat st;
    if (stat(argv[2], &st) == 0 && S_ISDIR(st.mode)) {       /* 도착지가 디렉터리면 그 안에 같은 이름으로 */
        const char *b = argv[1];
        for (const char *p = b; *p; p++)
            if (*p == '/' && p[1])
                b = p + 1;
        size_t dl = strlen(argv[2]), bl = strlen(b);
        if (dl + bl + 2 > PATH_MAX) {
            eprintf("cp: path too long\n");
            return 1;
        }
        memcpy(dst, argv[2], dl);
        if (dl && dst[dl - 1] != '/')
            dst[dl++] = '/';
        memcpy(dst + dl, b, bl + 1);
    } else {
        if (strlen(argv[2]) >= PATH_MAX) {
            eprintf("cp: path too long\n");
            return 1;
        }
        memcpy(dst, argv[2], strlen(argv[2]) + 1);
    }
    int rc = file_write(dst, buf, (uint32_t)n);
    if (rc < 0) {
        eprintf("cp: cannot write '%s' (error %d)\n", dst, rc);
        return 1;
    }
    printf("copied %d bytes\n", n);
    return 0;
}
