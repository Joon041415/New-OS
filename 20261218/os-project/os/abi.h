#ifndef ABI_H
#define ABI_H
/* 커널과 사용자 프로그램이 함께 쓰는 약속: 주소 배치, 프로그램 헤더, 시스템콜 번호 */

#define USER_BASE        0x40000000u     /* 사용자 프로그램이 올라가는 가상 주소 (1GB) */
#define USER_STACK_TOP   0xC0000000u     /* 사용자 스택의 맨 위 (3GB) */
#define USER_STACK_PAGES 4               /* 16KB */
#define USER_MAX_IMAGE   (512 * 1024)

/* 프로그램 파일 맨 앞 12바이트 (user/crt0.asm 이 만든다) */
#define UPROG_MAGIC 0x47525055u          /* 'UPRG' */
struct uprog_header {
    unsigned int magic;
    unsigned int entry;                  /* 시작 주소 */
    unsigned int mem_end;                /* 프로그램이 쓰는 메모리의 끝(.bss 포함) */
};

/* 시스템콜: eax=번호, ebx/ecx/edx=인자, 결과는 eax. `int 0x80` 으로 호출 */
enum {
    SYS_EXIT = 1,        /* exit(code) */
    SYS_WRITE,           /* write(fd, buf, len)  fd 1,2 = 화면 */
    SYS_READ,            /* read(fd, buf, len)   fd 0 = 키보드 */
    SYS_SLEEP,           /* sleep(ms) */
    SYS_GETPID,
    SYS_TICKS,           /* 부팅 후 틱(100Hz) */
    SYS_YIELD,
    SYS_FILE_READ,       /* (name, buf, max) -> 읽은 바이트 */
    SYS_FILE_WRITE,      /* (name, buf, len) */
    SYS_FILE_DELETE,     /* (name) */
    SYS_FILE_LIST,       /* (index, struct abi_dirent *) -> 0, 끝이면 -1 */
    SYS_CLEAR,
    SYS_COLOR,           /* (fg, bg) */
    SYS_OPEN,            /* (name, flags) -> fd (>=3), 에러면 음수 */
    SYS_CLOSE,           /* (fd) */
    SYS_ISATTY           /* (fd) -> 키보드/화면이면 1 */
};

/* open() 플래그 */
#define O_RDONLY 0       /* 읽기 */
#define O_WRONLY 1       /* 쓰기: 만들고 내용을 비운다 */
#define O_APPEND 2       /* 쓰기: 끝에 이어 쓴다 */

struct abi_dirent {
    char name[28];
    unsigned int size;
};
#endif
