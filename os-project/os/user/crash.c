#include "ulib.h"

/* 일부러 잘못된 일을 해서, 커널이 시스템 전체가 아니라 이 프로세스만 정리하는지 보는 프로그램 */
int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "";

    if (!strcmp(mode, "mem")) {
        printf("writing to kernel memory (0x00100000)...\n");
        *(volatile int *)0x00100000 = 1234;
    } else if (!strcmp(mode, "null")) {
        printf("reading address 0...\n");
        printf("%d\n", *(volatile int *)0);
    } else if (!strcmp(mode, "hlt")) {
        printf("executing privileged instruction (hlt)...\n");
        __asm__ volatile ("hlt");
    } else if (!strcmp(mode, "io")) {
        printf("touching I/O port 0x60 directly...\n");
        unsigned char v;
        __asm__ volatile ("inb $0x60, %0" : "=a"(v));
    } else if (!strcmp(mode, "div")) {
        printf("dividing by zero...\n");
        __asm__ volatile ("xor %%ecx, %%ecx; mov $1, %%eax; xor %%edx, %%edx; div %%ecx" : : : "eax", "ecx", "edx");
    } else if (!strcmp(mode, "badptr")) {
        int r = write(1, (void *)0x1000, 16);
        printf("write(unmapped pointer) returned %d (expected -14)\n", r);
    } else if (!strcmp(mode, "kptr")) {
        int r = write(1, (void *)0x00100000, 16);
        printf("write(kernel pointer) returned %d (expected -14)\n", r);
    } else if (!strcmp(mode, "loop")) {
        printf("looping forever; press Ctrl+C\n");
        for (;;)
            ;
    } else {
        printf("usage: crash mem|null|hlt|io|div|badptr|kptr|loop\n");
        return 1;
    }
    printf("(still alive)\n");
    return 0;
}
