/* 아주 단순한 파일시스템 "SFS1".
 *
 *  디스크 배치 (단위: 섹터 512B)
 *    0              슈퍼블록 (매직, 전체 크기, 각 영역의 위치)
 *    1 ..           비트맵   (섹터 1개 = 비트 1개, 1=사용 중)
 *    .. 8섹터       inode 표 (64바이트 x 64개 = 파일 최대 64개)
 *    그 뒤 전부      데이터 영역
 *
 *  - 디렉터리는 하나뿐(평평한 구조). inode 표가 곧 파일 목록이다.
 *  - 파일은 직접 블록 16개까지(최대 8KB). 블록은 비연속이어도 된다.
 *  - 메타데이터(비트맵, inode 표)는 메모리에 올려두고, 변경하면 즉시 디스크에 쓴다.
 *  - 쓰기 순서: 데이터 -> 비트맵/inode. 도중에 전원이 나가도 옛 메타데이터가 남는다. */
#include "fs.h"
#include "blk.h"
#include "heap.h"
#include "string.h"
#include "irq.h"
#include "task.h"

#define FS_MAGIC        0x31534653u        /* "SFS1" */
#define SECTOR          SECTOR_SIZE
#define INODE_SECTORS   8
#define INODE_SIZE      64
#define INODE_COUNT     (INODE_SECTORS * SECTOR / INODE_SIZE)
#define DIRECT          16
#define NAME_LEN        28
#define BITS_PER_SECTOR (SECTOR * 8)
#define MAX_SECTORS     65535              /* 블록 번호가 16비트라서 */

struct inode {                             /* 64바이트 */
    char     name[NAME_LEN];               /* name[0]==0 이면 빈 칸 */
    uint32_t size;
    uint16_t blocks[DIRECT];
} __attribute__((packed));

struct superblock {                        /* 512바이트 */
    uint32_t magic;
    uint32_t total;                        /* 사용하는 전체 섹터 수 */
    uint32_t bitmap_start;
    uint32_t bitmap_sectors;
    uint32_t inode_start;
    uint32_t data_start;
    uint8_t  pad[SECTOR - 24];
} __attribute__((packed));

_Static_assert(sizeof(struct inode) == INODE_SIZE, "inode must be 64 bytes");
_Static_assert(sizeof(struct superblock) == SECTOR, "superblock must be 512 bytes");
_Static_assert(INODE_COUNT == FS_MAX_FILES, "FS_MAX_FILES mismatch");

static struct superblock sb;
static uint8_t *bitmap;
static uint32_t bitmap_bytes;
static struct inode *inodes;
static int mounted;
static volatile int busy;

/* ---------------- 잠금: 한 번에 한 태스크만 파일시스템을 쓴다 ---------------- */

static void lock(void) {
    for (;;) {
        uint32_t f = irq_save();
        if (!busy) {
            busy = 1;
            irq_restore(f);
            return;
        }
        irq_restore(f);
        task_yield();                      /* 쓰고 있는 태스크에게 CPU 양보 */
    }
}

static void unlock(void) {
    busy = 0;
}

/* ---------------- 비트맵 도우미 ---------------- */

static int bit_get(uint32_t b)  { return (bitmap[b >> 3] >> (b & 7)) & 1; }
static void bit_set(uint32_t b) { bitmap[b >> 3] |= (uint8_t)(1u << (b & 7)); }
static void bit_clr(uint32_t b) { bitmap[b >> 3] &= (uint8_t)~(1u << (b & 7)); }

static uint32_t blocks_of(uint32_t size) {
    return (size + SECTOR - 1) / SECTOR;
}

static uint32_t free_blocks(void) {
    uint32_t n = 0;
    for (uint32_t b = sb.data_start; b < sb.total; b++)
        if (!bit_get(b))
            n++;
    return n;
}

static uint32_t usable_sectors(void) {
    uint32_t n = blk_sectors();
    return n > MAX_SECTORS ? MAX_SECTORS : n;
}

/* ---------------- 메타데이터 읽기/쓰기 ---------------- */

static int alloc_buffers(uint32_t bitmap_sectors) {
    uint32_t need = bitmap_sectors * SECTOR;
    if (bitmap && bitmap_bytes != need) {
        kfree(bitmap);
        bitmap = 0;
    }
    if (!bitmap) {
        bitmap = kmalloc(need);
        bitmap_bytes = need;
    }
    if (!inodes)
        inodes = kmalloc(INODE_SECTORS * SECTOR);
    return (bitmap && inodes) ? 0 : FS_EIO;
}

static int load_meta(void) {
    mounted = 0;
    if (blk_read(0, 1, &sb))
        return FS_EIO;
    if (sb.magic != FS_MAGIC)
        return FS_ENOFS;

    uint32_t bs = (sb.total + BITS_PER_SECTOR - 1) / BITS_PER_SECTOR;
    if (sb.total == 0 || sb.total > usable_sectors() || sb.bitmap_start != 1 ||
        sb.bitmap_sectors != bs || sb.inode_start != 1 + bs ||
        sb.data_start != sb.inode_start + INODE_SECTORS || sb.data_start >= sb.total)
        return FS_ENOFS;                   /* 매직은 맞지만 구조가 이상함 */

    if (alloc_buffers(sb.bitmap_sectors))
        return FS_EIO;
    if (blk_read(sb.bitmap_start, sb.bitmap_sectors, bitmap) ||
        blk_read(sb.inode_start, INODE_SECTORS, inodes))
        return FS_EIO;
    mounted = 1;
    return FS_OK;
}

/* 비트맵 전체 + idx번 inode가 들어 있는 섹터 하나를 디스크에 기록 */
static int flush_meta(int idx) {
    if (blk_write(sb.bitmap_start, sb.bitmap_sectors, bitmap))
        return FS_EIO;
    uint32_t sec = (uint32_t)idx * INODE_SIZE / SECTOR;
    if (blk_write(sb.inode_start + sec, 1, (uint8_t *)inodes + sec * SECTOR))
        return FS_EIO;
    return FS_OK;
}

static int format_locked(void) {
    uint32_t total = usable_sectors();
    if (total < 64)
        return FS_ENOFS;                   /* 디스크가 너무 작음 */

    memset(&sb, 0, sizeof(sb));
    sb.magic = FS_MAGIC;
    sb.total = total;
    sb.bitmap_start = 1;
    sb.bitmap_sectors = (total + BITS_PER_SECTOR - 1) / BITS_PER_SECTOR;
    sb.inode_start = 1 + sb.bitmap_sectors;
    sb.data_start = sb.inode_start + INODE_SECTORS;

    mounted = 0;
    if (alloc_buffers(sb.bitmap_sectors))
        return FS_EIO;

    memset(bitmap, 0, bitmap_bytes);
    for (uint32_t b = 0; b < sb.data_start; b++)
        bit_set(b);                        /* 메타데이터 영역은 사용 중 */
    for (uint32_t b = total; b < bitmap_bytes * 8; b++)
        bit_set(b);                        /* 디스크 밖 비트도 사용 중 */
    memset(inodes, 0, INODE_SECTORS * SECTOR);

    if (blk_write(0, 1, &sb) ||
        blk_write(sb.bitmap_start, sb.bitmap_sectors, bitmap) ||
        blk_write(sb.inode_start, INODE_SECTORS, inodes))
        return FS_EIO;
    mounted = 1;
    return FS_OK;
}

/* ---------------- 이름 / inode 찾기 ---------------- */

static int valid_name(const char *name) {
    size_t n = strlen(name);
    if (n == 0 || n > FS_NAME_MAX)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (name[i] <= 32 || name[i] >= 127 || name[i] == '/')
            return 0;
    return 1;
}

static int find(const char *name) {
    for (int i = 0; i < INODE_COUNT; i++)
        if (inodes[i].name[0] && strcmp(inodes[i].name, name) == 0)
            return i;
    return -1;
}

static int block_ok(uint16_t b) {
    return b >= sb.data_start && b < sb.total;
}

/* ---------------- 공개 함수 ---------------- */

int fs_init(void) {
    int t = blk_init();
    if (t == BLK_NONE)
        return FS_ENOFS;
    lock();
    int rc = (t == BLK_RAM) ? format_locked() : load_meta();
    unlock();
    return rc;
}

int fs_format(void) {
    lock();
    int rc = format_locked();
    unlock();
    return rc;
}

int fs_remount(void) {
    lock();
    int rc = load_meta();
    unlock();
    return rc;
}

int fs_mounted(void) {
    return mounted;
}

int fs_list(struct fs_entry *out, int max) {
    lock();
    if (!mounted) {
        unlock();
        return FS_ENOFS;
    }
    int n = 0;
    for (int i = 0; i < INODE_COUNT && n < max; i++) {
        if (!inodes[i].name[0])
            continue;
        memcpy(out[n].name, inodes[i].name, FS_NAME_MAX);
        out[n].name[FS_NAME_MAX] = '\0';
        out[n].size = inodes[i].size;
        n++;
    }
    unlock();
    return n;
}

int fs_size(const char *name) {
    lock();
    int rc;
    if (!mounted) {
        rc = FS_ENOFS;
    } else {
        int idx = find(name);
        rc = idx < 0 ? FS_ENOENT : (int)inodes[idx].size;
    }
    unlock();
    return rc;
}

static int read_locked(const char *name, void *buf, uint32_t max) {
    if (!mounted)
        return FS_ENOFS;
    int idx = find(name);
    if (idx < 0)
        return FS_ENOENT;

    const struct inode *in = &inodes[idx];
    uint32_t len = in->size < max ? in->size : max;
    uint8_t sec[SECTOR];
    uint8_t *dst = buf;
    for (uint32_t i = 0; i * SECTOR < len; i++) {
        if (!block_ok(in->blocks[i]))
            return FS_EIO;                 /* 손상된 inode */
        if (blk_read(in->blocks[i], 1, sec))
            return FS_EIO;
        uint32_t n = len - i * SECTOR;
        if (n > SECTOR)
            n = SECTOR;
        memcpy(dst + i * SECTOR, sec, n);
    }
    return (int)len;
}

int fs_read(const char *name, void *buf, uint32_t max) {
    lock();
    int rc = read_locked(name, buf, max);
    unlock();
    return rc;
}

static int write_locked(const char *name, const void *data, uint32_t len) {
    if (!mounted)
        return FS_ENOFS;
    if (!valid_name(name))
        return FS_EINVAL;
    if (len > FS_MAX_FILE_SIZE)
        return FS_ETOOBIG;

    int idx = find(name);
    uint32_t need = blocks_of(len);
    uint32_t old = idx >= 0 ? blocks_of(inodes[idx].size) : 0;
    if (idx < 0) {
        for (int i = 0; i < INODE_COUNT; i++)
            if (!inodes[i].name[0]) {
                idx = i;
                break;
            }
        if (idx < 0)
            return FS_EFILES;
    }
    if (free_blocks() + old < need)
        return FS_EFULL;

    struct inode *in = &inodes[idx];
    for (uint32_t i = 0; i < old; i++)     /* 옛 블록 반납 (메모리상) */
        if (block_ok(in->blocks[i]))
            bit_clr(in->blocks[i]);

    uint16_t nb[DIRECT];
    memset(nb, 0, sizeof(nb));
    uint32_t got = 0;
    for (uint32_t b = sb.data_start; b < sb.total && got < need; b++) {
        if (!bit_get(b)) {
            bit_set(b);
            nb[got++] = (uint16_t)b;
        }
    }

    int rc = FS_OK;
    uint8_t sec[SECTOR];
    const uint8_t *src = data;
    for (uint32_t i = 0; i < need && rc == FS_OK; i++) {
        uint32_t n = len - i * SECTOR;
        if (n > SECTOR)
            n = SECTOR;
        memset(sec, 0, sizeof(sec));
        memcpy(sec, src + i * SECTOR, n);
        if (blk_write(nb[i], 1, sec))
            rc = FS_EIO;
    }

    if (rc == FS_OK) {
        memset(in, 0, sizeof(*in));
        memcpy(in->name, name, strlen(name));
        in->size = len;
        memcpy(in->blocks, nb, sizeof(nb));
        rc = flush_meta(idx);
    }
    if (rc != FS_OK)
        load_meta();                       /* 실패하면 메모리 상태를 디스크 기준으로 되돌림 */
    return rc;
}

int fs_write(const char *name, const void *data, uint32_t len) {
    lock();
    int rc = write_locked(name, data, len);
    unlock();
    return rc;
}

static int delete_locked(const char *name) {
    if (!mounted)
        return FS_ENOFS;
    int idx = find(name);
    if (idx < 0)
        return FS_ENOENT;

    struct inode *in = &inodes[idx];
    uint32_t n = blocks_of(in->size);
    for (uint32_t i = 0; i < n; i++)
        if (block_ok(in->blocks[i]))
            bit_clr(in->blocks[i]);
    memset(in, 0, sizeof(*in));
    int rc = flush_meta(idx);
    if (rc != FS_OK)
        load_meta();
    return rc;
}

int fs_delete(const char *name) {
    lock();
    int rc = delete_locked(name);
    unlock();
    return rc;
}

int fs_info(struct fs_info *info) {
    lock();
    if (!mounted) {
        unlock();
        return FS_ENOFS;
    }
    info->total_sectors = sb.total;
    info->free_sectors = free_blocks();
    info->files = 0;
    for (int i = 0; i < INODE_COUNT; i++)
        if (inodes[i].name[0])
            info->files++;
    unlock();
    return FS_OK;
}

const char *fs_strerror(int err) {
    switch (err) {
    case FS_ENOFS:   return "no filesystem (run 'format yes')";
    case FS_ENOENT:  return "no such file";
    case FS_EINVAL:  return "invalid name (1-27 chars, no spaces or '/')";
    case FS_ETOOBIG: return "file too large (max 8192 bytes)";
    case FS_EFULL:   return "disk full";
    case FS_EFILES:  return "too many files (max 64)";
    case FS_EIO:     return "disk I/O error";
    default:         return "unknown error";
    }
}
