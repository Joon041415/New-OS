#ifndef FS_H
#define FS_H
#include <stdint.h>

#define FS_NAME_MAX      29                /* 경로의 한 이름(파일/디렉터리) 최대 길이 */
#define FS_PATH_MAX      128               /* 경로 전체 최대 길이 */
#define FS_MAX_FILE_SIZE (16 * 512)        /* 직접 블록 16개 = 8KB */
#define FS_ROOT_INO      1                 /* 루트 디렉터리 "/" */
#define FS_LIST_MAX      256

#define FS_S_IFDIR 0x4000                  /* mode: 위 4비트 = 종류, 아래 9비트 = rwxrwxrwx 권한 */
#define FS_S_IFREG 0x8000
#define FS_ISDIR(m) (((m) & 0xF000) == FS_S_IFDIR)

enum {
    FS_OK       =  0,
    FS_ENOFS    = -1,    /* 파일시스템 없음(포맷 안 됨) */
    FS_ENOENT   = -2,    /* 그런 파일/디렉터리 없음 */
    FS_EINVAL   = -3,    /* 잘못된 이름/경로 */
    FS_ETOOBIG  = -4,    /* 파일이 너무 큼 */
    FS_EFULL    = -5,    /* 디스크 공간 부족 */
    FS_EFILES   = -6,    /* inode(파일+디렉터리 수) 한계 */
    FS_EIO      = -7,    /* 디스크 입출력 오류 */
    FS_EISDIR   = -40,   /* 디렉터리라서 안 됨 */
    FS_ENOTDIR  = -41,   /* 디렉터리가 아님 */
    FS_EEXIST   = -42,   /* 이미 있음 */
    FS_ENOTEMPTY = -43,  /* 디렉터리가 비어 있지 않음 */
    FS_EBUSY    = -44,   /* 사용 중이라 안 됨(루트, 누군가의 작업 디렉터리) */
    FS_EOLD     = -45    /* 예전 형식(SFS1) 디스크 */
};

struct fs_entry {                          /* 디렉터리 목록의 한 항목 */
    char name[FS_NAME_MAX + 1];
    uint16_t mode;
    uint32_t size;
    uint32_t mtime;                        /* 마지막 수정 시각 (UTC 유닉스 시간, 0=기록 없음) */
};

struct fs_stat {
    uint16_t mode;
    uint16_t nlink;
    uint32_t size;
    uint32_t ino;
    uint32_t mtime;
};

struct fs_info {
    uint32_t total_sectors;
    uint32_t free_sectors;
    uint32_t files;
    uint32_t dirs;
    uint32_t inodes_free;
};

int  fs_init(void);                    /* 디스크 선택 후 마운트 (RAM 디스크면 자동 포맷) */
int  fs_format(void);                  /* 모든 파일 삭제! /bin /home /tmp /etc 를 만든다 */
int  fs_remount(void);                 /* 디스크에서 메타데이터를 다시 읽는다 */
int  fs_mounted(void);
int  fs_mount_error(void);             /* 마운트 실패 이유 (FS_ENOFS, FS_EOLD ...) */

/* 경로: "/a/b" 절대 경로, "a/b" 현재 작업 디렉터리 기준, ".", ".." 사용 가능 */
int  fs_list(const char *path, struct fs_entry *out, int max);     /* "." ".." 제외. 개수 또는 에러 */
int  fs_stat(const char *path, struct fs_stat *st);
int  fs_size(const char *path);                                    /* 파일 크기, 디렉터리면 FS_EISDIR */
int  fs_read(const char *path, void *buf, uint32_t max);           /* 읽은 바이트 또는 에러 */
int  fs_write(const char *path, const void *data, uint32_t len);   /* 만들기/덮어쓰기 (부모 디렉터리는 있어야 함) */
int  fs_delete(const char *path);                                  /* 파일 삭제 */
int  fs_touch(const char *path);                                   /* 수정 시간을 지금으로 (없으면 빈 파일 생성) */
int  fs_mkdir(const char *path);
int  fs_rmdir(const char *path);                                   /* 빈 디렉터리만 */
int  fs_rename(const char *from, const char *to);                  /* 이름 바꾸기/이동 */
int  fs_chdir(const char *path);                                   /* 현재 프로세스의 작업 디렉터리 변경 */
int  fs_getcwd(char *buf, uint32_t size);
int  fs_info(struct fs_info *info);
const char *fs_strerror(int err);

/* 열린 파일을 닫을 때 저장하려면 "경로 문자열" 대신 (디렉터리, 이름)을 기억해 두는 편이 안전하다
 * (그사이 작업 디렉터리가 바뀌어도 같은 위치에 저장된다) */
int  fs_resolve_target(const char *path, uint16_t *dir, char *leaf);
int  fs_write_in(uint16_t dir, const char *leaf, const void *data, uint32_t len);
#endif
