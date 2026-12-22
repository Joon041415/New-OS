#include "ulib.h"

static int join(char *out, const char *dir, const char *name) {
    size_t dl = strlen(dir), nl = strlen(name);
    if (dl + nl + 2 > PATH_MAX)
        return -1;
    memcpy(out, dir, dl);
    if (dl && dir[dl - 1] != '/')
        out[dl++] = '/';
    memcpy(out + dl, name, nl + 1);
    return 0;
}

/* 안쪽부터 비운 뒤 디렉터리를 지운다. 항목을 지우면 목록이 당겨지므로 항상 0번째를 처리한다. */
static int rm_tree(const char *path, int depth) {
    if (depth > 8)
        return -3;
    struct abi_dirent e;
    char child[PATH_MAX];
    while (readdir(path, 0, &e) == 0) {
        if (join(child, path, e.name) < 0)
            return -3;
        int r = S_ISDIR(e.mode) ? rm_tree(child, depth + 1) : file_delete(child);
        if (r < 0)
            return r;
    }
    return rmdir(path);
}

int main(int argc, char **argv) {
    int recursive = 0, force = 0, rc = 0, any = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            for (const char *c = argv[i] + 1; *c; c++) {
                if (*c == 'r' || *c == 'R')
                    recursive = 1;
                else if (*c == 'f')
                    force = 1;
            }
            continue;
        }
        any = 1;
        struct abi_stat st;
        int r = stat(argv[i], &st);
        if (r == 0)
            r = S_ISDIR(st.mode) ? (recursive ? rm_tree(argv[i], 0) : -40) : file_delete(argv[i]);
        if (r < 0 && !(force && r == -2)) {
            eprintf("rm: cannot remove '%s' (error %d%s)\n", argv[i], r, r == -40 ? ", use -r for directories" : "");
            rc = 1;
        }
    }
    if (!any) {
        eprintf("usage: rm [-r] [-f] <path>...\n");
        return 1;
    }
    return rc;
}
