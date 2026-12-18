#ifndef ULIB_H
#define ULIB_H
/* 사용자 프로그램용 미니 라이브러리: 시스템콜 포장 + printf */
#include <stdint.h>
#include <stddef.h>
#include "abi.h"

void exit(int code) __attribute__((noreturn));
int  write(int fd, const void *buf, uint32_t len);
int  read(int fd, void *buf, uint32_t len);
void sleep_ms(uint32_t ms);
int  getpid(void);
uint32_t ticks(void);
void yield(void);
int  file_read(const char *name, void *buf, uint32_t max);
int  file_write(const char *name, const void *buf, uint32_t len);
int  file_delete(const char *name);
int  file_list(uint32_t index, struct abi_dirent *out);
void clear_screen(void);
void set_color(int fg, int bg);

int  putchar(int c);
int  getchar(void);                      /* 키 하나(기다림). 중단되면 -1 */
void print(const char *s);               /* 줄바꿈 없이 문자열 출력 */
int  printf(const char *fmt, ...);       /* %d %u %x %s %c %% 와 너비/0채움(%05d) */
int  atoi(const char *s);

size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
void  *memset(void *d, int c, size_t n);
void  *memcpy(void *d, const void *s, size_t n);
#endif
