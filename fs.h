#ifndef FS_H
#define FS_H
#include <stdint.h>

#define FS_NAME_MAX      27                /* 파일 이름 최대 길이 */
#define FS_MAX_FILES     64
#define FS_MAX_FILE_SIZE (16 * 512)        /* 직접 블록 16개 = 8KB */

enum {
    FS_OK      =  0,
    FS_ENOFS   = -1,    /* 파일시스템 없음(포맷 안 됨) */
    FS_ENOENT  = -2,    /* 그런 파일 없음 */
    FS_EINVAL  = -3,    /* 잘못된 이름 */
    FS_ETOOBIG = -4,    /* 파일이 너무 큼 */
    FS_EFULL   = -5,    /* 디스크 공간 부족 */
    FS_EFILES  = -6,    /* 파일 개수 한계 */
    FS_EIO     = -7     /* 디스크 입출력 오류 */
};

struct fs_entry {
    char name[FS_NAME_MAX + 1];
    uint32_t size;
};

struct fs_info {
    uint32_t total_sectors;
    uint32_t free_sectors;
    uint32_t files;
};

int  fs_init(void);                    /* 디스크 선택 후 마운트 (RAM 디스크면 자동 포맷) */
int  fs_format(void);                  /* 모든 파일 삭제! */
int  fs_remount(void);                 /* 디스크에서 메타데이터를 다시 읽는다 */
int  fs_mounted(void);
int  fs_list(struct fs_entry *out, int max);                  /* 개수 또는 에러 */
int  fs_size(const char *name);                               /* 크기 또는 에러 */
int  fs_read(const char *name, void *buf, uint32_t max);      /* 읽은 바이트 또는 에러 */
int  fs_write(const char *name, const void *data, uint32_t len);   /* 생성/덮어쓰기 */
int  fs_delete(const char *name);
int  fs_info(struct fs_info *info);
const char *fs_strerror(int err);
#endif
