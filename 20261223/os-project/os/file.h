#ifndef FILE_H
#define FILE_H
#include <stdint.h>

/* 프로세스의 파일 디스크립터(0,1,2,...)가 가리키는 "열린 파일" 객체.
 * 종류: 키보드(입력) / 화면(출력) / 파이프의 읽기 끝 / 파이프의 쓰기 끝 / 디스크 파일(읽기) / 디스크 파일(쓰기).
 * 여러 프로세스가 같은 객체를 가리킬 수 있어서 참조 횟수(refs)를 센다. 0이 되면 정리한다. */

#define E_BADF  (-9)
#define E_MFILE (-24)
#define E_PIPE  (-32)       /* 읽는 쪽이 없는 파이프에 씀 */
#define E_INTR  (-4)        /* 종료 요청(Ctrl+C, kill)으로 중단됨 */

struct file;

struct file *file_console_in(void);
struct file *file_console_out(void);
struct file *file_get(struct file *f);          /* 참조 +1 (NULL 허용), 같은 포인터를 돌려준다 */
void         file_put(struct file *f);          /* 참조 -1, 마지막이면 정리 (NULL 허용) */
int          file_pipe(struct file **rd, struct file **wr);        /* 0=성공 */
struct file *file_open(const char *name, int flags, int *err);     /* 실패하면 NULL + *err */
int          file_read(struct file *f, void *dst, uint32_t n);     /* 읽은 바이트, 0=끝(EOF), 음수=에러 */
int          file_write(struct file *f, const void *src, uint32_t n);
int          file_is_console(struct file *f);
#endif
