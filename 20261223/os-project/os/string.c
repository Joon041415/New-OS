/* 표준 라이브러리가 없으므로 필요한 문자열/메모리 함수를 직접 구현한다.
 * (gcc가 구조체 복사 등에 memcpy/memset 호출을 끼워 넣기도 하므로 꼭 필요) */
#include "string.h"

size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

void *memset(void *dst, int c, size_t n) {
    unsigned char *d = dst;
    while (n--)
        *d++ = (unsigned char)c;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *x = a, *y = b;
    while (n--) {
        if (*x != *y)
            return *x - *y;
        x++;
        y++;
    }
    return 0;
}

char *strcat_s(char *dst, const char *src) {
    char *d = dst + strlen(dst);
    while ((*d++ = *src++))
        ;
    return dst;
}
