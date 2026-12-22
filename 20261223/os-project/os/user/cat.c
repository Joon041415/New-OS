#include "ulib.h"

static char buf[256];

static int copy(int fd) {
    int n;
    while ((n = read(fd, buf, sizeof(buf))) > 0)
        write(1, buf, (uint32_t)n);
    return n < 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        if (isatty(0)) {
            eprintf("usage: cat [file...]   (no file: reads standard input, use a pipe or '<')\n");
            return 1;
        }
        return copy(0);
    }
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        int fd = open(argv[i], O_RDONLY);
        if (fd < 0) {
            eprintf("cat: cannot open '%s' (error %d)\n", argv[i], fd);
            rc = 1;
            continue;
        }
        if (copy(fd))
            rc = 1;
        close(fd);
    }
    return rc;
}
