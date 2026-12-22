#include "ulib.h"

int main(void) {
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) < 0) {
        eprintf("pwd: cannot get the working directory\n");
        return 1;
    }
    printf("%s\n", cwd);
    return 0;
}
