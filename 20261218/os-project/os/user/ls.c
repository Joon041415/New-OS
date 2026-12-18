#include "ulib.h"

int main(void) {
    struct abi_dirent e;
    for (uint32_t i = 0; file_list(i, &e) == 0; i++) {
        print(e.name);
        for (int pad = 20 - (int)strlen(e.name); pad > 0; pad--)
            putchar(' ');
        printf(" %u\n", e.size);
    }
    return 0;
}
