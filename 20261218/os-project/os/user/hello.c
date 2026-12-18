#include "ulib.h"

int main(void) {
    unsigned cs;
    __asm__ volatile ("mov %%cs, %0" : "=r"(cs));

    set_color(10, 0);
    printf("Hello from a user program!\n");
    set_color(7, 0);
    printf("  pid      : %d\n", getpid());
    printf("  cs       : 0x%x  (privilege level %u = %s)\n", cs, cs & 3, (cs & 3) == 3 ? "user mode" : "kernel");
    printf("  uptime   : %u ticks\n", ticks());
    return 0;
}
