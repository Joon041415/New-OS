#include <stdarg.h>
#include "ulib.h"

static inline int sys3(int n, uint32_t a, uint32_t b, uint32_t c) {
    int r;
    __asm__ volatile ("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory");
    return r;
}

void exit(int code) {
    sys3(SYS_EXIT, (uint32_t)code, 0, 0);
    for (;;)
        ;
}

int  write(int fd, const void *buf, uint32_t len) { return sys3(SYS_WRITE, (uint32_t)fd, (uint32_t)buf, len); }
int  read(int fd, void *buf, uint32_t len)        { return sys3(SYS_READ, (uint32_t)fd, (uint32_t)buf, len); }
void sleep_ms(uint32_t ms)                        { sys3(SYS_SLEEP, ms, 0, 0); }
int  getpid(void)                                 { return sys3(SYS_GETPID, 0, 0, 0); }
uint32_t ticks(void)                              { return (uint32_t)sys3(SYS_TICKS, 0, 0, 0); }
void yield(void)                                  { sys3(SYS_YIELD, 0, 0, 0); }
int  file_read(const char *n, void *b, uint32_t m){ return sys3(SYS_FILE_READ, (uint32_t)n, (uint32_t)b, m); }
int  file_write(const char *n, const void *b, uint32_t l) { return sys3(SYS_FILE_WRITE, (uint32_t)n, (uint32_t)b, l); }
int  file_delete(const char *n)                   { return sys3(SYS_FILE_DELETE, (uint32_t)n, 0, 0); }
int  file_list(uint32_t i, struct abi_dirent *o)  { return sys3(SYS_FILE_LIST, i, (uint32_t)o, 0); }
int  open(const char *n, int flags)               { return sys3(SYS_OPEN, (uint32_t)n, (uint32_t)flags, 0); }
int  close(int fd)                                { return sys3(SYS_CLOSE, (uint32_t)fd, 0, 0); }
int  isatty(int fd)                               { return sys3(SYS_ISATTY, (uint32_t)fd, 0, 0); }
void clear_screen(void)                           { sys3(SYS_CLEAR, 0, 0, 0); }
void set_color(int fg, int bg)                    { sys3(SYS_COLOR, (uint32_t)fg, (uint32_t)bg, 0); }

int putchar(int c) {
    char ch = (char)c;
    write(1, &ch, 1);
    return c;
}

int getchar(void) {
    char c;
    return read(0, &c, 1) == 1 ? (unsigned char)c : -1;
}

void print(const char *s) {
    write(1, s, (uint32_t)strlen(s));
}

/* printf: 모아서 한 번에 write 해서 시스템콜 횟수를 줄인다 */
static char obuf[256];
static int olen;
static int out_fd = 1;

static void flush(void) {
    if (olen) {
        write(out_fd, obuf, (uint32_t)olen);
        olen = 0;
    }
}

static void emit(char c) {
    if (olen == (int)sizeof(obuf))
        flush();
    obuf[olen++] = c;
}

static void emit_num(uint32_t v, uint32_t base, int neg, int width, int zero) {
    char t[12];
    int n = 0;
    do {
        t[n++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v);
    int len = n + (neg ? 1 : 0);
    if (neg && zero)
        emit('-');
    for (; len < width; len++)
        emit(zero ? '0' : ' ');
    if (neg && !zero)
        emit('-');
    while (n)
        emit(t[--n]);
}

static int vfmt(int fd, const char *fmt, va_list ap) {
    out_fd = fd;
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            emit(*fmt);
            continue;
        }
        fmt++;
        int zero = 0, width = 0;
        if (*fmt == '0') {
            zero = 1;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        switch (*fmt) {
        case 'd': {
            int v = va_arg(ap, int);
            emit_num(v < 0 ? (uint32_t)(-v) : (uint32_t)v, 10, v < 0, width, zero);
            break;
        }
        case 'u': emit_num(va_arg(ap, uint32_t), 10, 0, width, zero); break;
        case 'x': emit_num(va_arg(ap, uint32_t), 16, 0, width, zero); break;
        case 'c': emit((char)va_arg(ap, int)); break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            while (*s)
                emit(*s++);
            break;
        }
        case '%': emit('%'); break;
        default:  emit('%'); emit(*fmt); break;
        }
    }
    flush();
    return 0;
}

int printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vfmt(1, fmt, ap);
    va_end(ap);
    return r;
}

int eprintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vfmt(2, fmt, ap);
    va_end(ap);
    return r;
}

/* 표준 입력에서 한 줄 읽기 (파이프/파일/키보드 모두). 너무 긴 줄은 잘라낸다. */
static char ibuf[256];
static int ipos, ilen, ieof;

int readln(char *buf, int max) {
    int n = 0;
    for (;;) {
        if (ipos == ilen) {
            if (ieof)
                break;
            int r = read(0, ibuf, sizeof(ibuf));
            if (r <= 0) {
                ieof = 1;
                break;
            }
            ilen = r;
            ipos = 0;
        }
        char c = ibuf[ipos++];
        if (c == '\n') {
            buf[n] = 0;
            return n;
        }
        if (n < max - 1)
            buf[n++] = c;
    }
    if (n == 0)
        return -1;                                 /* 더 읽을 게 없음 */
    buf[n] = 0;                                    /* 마지막 줄(개행 없이 끝남) */
    return n;
}

int atoi(const char *s) {
    int sign = 1, v = 0;
    if (*s == '-') {
        sign = -1;
        s++;
    }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return sign * v;
}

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

void *memset(void *d, int c, size_t n) {
    unsigned char *p = d;
    while (n--)
        *p++ = (unsigned char)c;
    return d;
}

void *memcpy(void *d, const void *s, size_t n) {
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}
