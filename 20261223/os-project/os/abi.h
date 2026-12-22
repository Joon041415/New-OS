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
    SYS_READDIR,         /* (path, index, struct abi_dirent *) -> 0, 끝이면 -1 */
    SYS_CLEAR,
    SYS_COLOR,           /* (fg, bg) */
    SYS_OPEN,            /* (name, flags) -> fd (>=3), 에러면 음수 */
    SYS_CLOSE,           /* (fd) */
    SYS_ISATTY,          /* (fd) -> 키보드/화면이면 1 */
    SYS_CHDIR,           /* (path) 작업 디렉터리 변경 */
    SYS_GETCWD,          /* (buf, size) */
    SYS_MKDIR,           /* (path) */
    SYS_RMDIR,           /* (path) */
    SYS_RENAME,          /* (from, to) 이름 바꾸기/이동 */
    SYS_STAT,            /* (path, struct abi_stat *) */
    SYS_GOTOXY,          /* (x, y) 화면 커서 위치 (y: 1~24, 0번 줄은 상태 표시줄) */
    SYS_PUTAT,           /* (x | y<<8, buf, len | attr<<16) 화면의 (x,y)에 글자를 직접 그린다. 스크롤 없음 */
    SYS_TIME,            /* (struct abi_time *) 현재 시각과 시간대 */
    SYS_TOUCH            /* (path) 수정 시간을 지금으로, 없으면 빈 파일 만들기 */
};

struct abi_time {
    unsigned int utc;    /* UTC 유닉스 시간(초) */
    int tz_min;          /* 시간대(분). 한국 = +540 */
};

/* open() 플래그 */
#define O_RDONLY 0       /* 읽기 */
#define O_WRONLY 1       /* 쓰기: 만들고 내용을 비운다 */
#define O_APPEND 2       /* 쓰기: 끝에 이어 쓴다 */

#define PATH_MAX 128

/* st_mode: 위 4비트 = 종류(0x4000 디렉터리, 0x8000 일반 파일), 아래 9비트 = rwxrwxrwx 권한(저장만 하고 아직 검사하지 않음) */
#define S_IFDIR  0x4000
#define S_IFREG  0x8000
#define S_ISDIR(m) (((m) & 0xF000) == S_IFDIR)

struct abi_dirent {
    char name[32];
    unsigned int size;
    unsigned int mode;
    unsigned int mtime;
};

struct abi_stat {
    unsigned int mode;
    unsigned int size;
    unsigned int ino;
    unsigned int nlink;
    unsigned int mtime;
};

/* 키보드가 돌려주는 특수키 코드 (일반 글자는 ASCII, Ctrl+글자는 1~26) */
#define KEY_UP    0x80
#define KEY_DOWN  0x81
#define KEY_LEFT  0x82
#define KEY_RIGHT 0x83
#define KEY_HOME  0x84
#define KEY_END   0x85
#define KEY_DEL   0x86
#define KEY_PGUP  0x87
#define KEY_PGDN  0x88
#endif
