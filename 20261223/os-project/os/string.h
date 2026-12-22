#ifndef STRING_H
#define STRING_H
#include <stddef.h>

size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
void  *memset(void *dst, int c, size_t n);
void  *memcpy(void *dst, const void *src, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
char  *strcat_s(char *dst, const char *src);       /* dst 뒤에 src 를 붙인다 (크기 확인은 호출자 몫) */
#endif
