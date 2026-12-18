#include "ulib.h"

static char buf[8192];

int main(int argc, char **argv) {
    if (argc < 3) {
        printf("usage: cp <src> <dst>\n");
        return 1;
    }
    int n = file_read(argv[1], buf, sizeof(buf));
    if (n < 0) {
        printf("cp: cannot read '%s' (error %d)\n", argv[1], n);
        return 1;
    }
    int rc = file_write(argv[2], buf, (uint32_t)n);
    if (rc < 0) {
        printf("cp: cannot write '%s' (error %d)\n", argv[2], rc);
        return 1;
    }
    printf("copied %d bytes\n", n);
    return 0;
}
