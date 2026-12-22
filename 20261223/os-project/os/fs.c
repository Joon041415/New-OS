/* 계층형 파일시스템 "SFS2" (ext2 와 비슷한 구조를 아주 단순하게 줄인 것).
 *
 *  디스크 배치 (단위: 섹터 512B)
 *    0               슈퍼블록
 *    1 ..            비트맵   (섹터 1개 = 비트 1개, 1=사용 중)
 *    .. 32섹터        inode 표 (64바이트 x 256개)
 *    그 뒤 전부       데이터 영역
 *
 *  - inode: 종류+권한(mode), 크기, 데이터 블록 번호 16개. "이름"은 inode 에 없다.
 *  - 디렉터리 = 종류가 디렉터리인 inode. 그 데이터 블록에 (inode 번호, 이름) 32바이트 항목들이 들어 있다.
 *    모든 디렉터리는 "." (자기 자신)과 ".." (부모)을 가진다. 루트(inode 1)의 ".." 은 자기 자신.
 *  - 경로 "/a/b/c" 는 루트에서 시작해 한 이름씩 디렉터리 항목을 찾아 내려가며 해석한다.
 *    상대 경로는 프로세스의 작업 디렉터리(cwd)에서 시작한다.
 *  - 메타데이터(비트맵, inode 표)는 메모리에 올려두고 바뀌면 즉시 디스크에 쓴다.
 *  - 파일 하나는 최대 16블록(8KB). 권한/소유자는 저장만 하고 아직 검사하지 않는다. */
#include "fs.h"
#include "blk.h"
#include "heap.h"
#include "string.h"
#include "irq.h"
#include "task.h"
#include "clock.h"

#define FS_MAGIC        0x32534653u        /* "SFS2" */
#define FS_MAGIC_OLD    0x31534653u        /* "SFS1" (평평한 예전 형식) */
#define SECTOR          SECTOR_SIZE
#define INODE_COUNT     256
#define INODE_SIZE      64
#define INODE_SECTORS   (INODE_COUNT * INODE_SIZE / SECTOR)     /* 32 */
#define DIRECT          16
#define DIRENT_SIZE     32
#define DIRENTS_PER_SEC (SECTOR / DIRENT_SIZE)                  /* 16 */
#define BITS_PER_SECTOR (SECTOR * 8)
#define MAX_SECTORS     65535              /* 블록 번호가 16비트라서 */

struct inode {                             /* 64바이트 */
    uint16_t mode;                         /* 0 이면 빈 칸 */
    uint16_t nlink;
    uint16_t uid;
    uint16_t gid;
    uint32_t size;
    uint32_t mtime;                        /* 아직 시계가 없어서 0 */
    uint16_t blocks[DIRECT];
    uint8_t  reserved[16];
} __attribute__((packed));

struct dirent {                            /* 32바이트: 디렉터리 안의 한 항목 */
    uint16_t ino;                          /* 0 이면 빈 칸 */
    char     name[30];
} __attribute__((packed));

struct superblock {                        /* 512바이트 */
    uint32_t magic;
    uint32_t total;
    uint32_t bitmap_start;
    uint32_t bitmap_sectors;
    uint32_t inode_start;
    uint32_t inode_sectors;
    uint32_t data_start;
    uint32_t inode_count;
    uint8_t  pad[SECTOR - 32];
} __attribute__((packed));

_Static_assert(sizeof(struct inode) == INODE_SIZE, "inode must be 64 bytes");
_Static_assert(sizeof(struct dirent) == DIRENT_SIZE, "dirent must be 32 bytes");
_Static_assert(sizeof(struct superblock) == SECTOR, "superblock must be 512 bytes");

static struct superblock sb;
static uint8_t *bitmap;
static uint32_t bitmap_bytes;
static struct inode *inodes;
static int mounted;
static int mount_err = FS_ENOFS;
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

static uint16_t cur_dir(void) {
    struct task *t = task_current();
    return t ? t->cwd : FS_ROOT_INO;
}

/* ---------------- 비트맵 / 블록 ---------------- */

static int bit_get(uint32_t b)  { return (bitmap[b >> 3] >> (b & 7)) & 1; }
static void bit_set(uint32_t b) { bitmap[b >> 3] |= (uint8_t)(1u << (b & 7)); }
static void bit_clr(uint32_t b) { bitmap[b >> 3] &= (uint8_t)~(1u << (b & 7)); }

static uint32_t blocks_of(uint32_t size) {
    return (size + SECTOR - 1) / SECTOR;
}

static int block_ok(uint32_t b) {
    return b >= sb.data_start && b < sb.total;
}

static uint32_t free_blocks(void) {
    uint32_t n = 0;
    for (uint32_t b = sb.data_start; b < sb.total; b++)
        if (!bit_get(b))
            n++;
    return n;
}

static uint16_t alloc_block(void) {
    for (uint32_t b = sb.data_start; b < sb.total; b++)
        if (!bit_get(b)) {
            bit_set(b);
            return (uint16_t)b;
        }
    return 0;
}

static void free_block(uint32_t b) {
    if (block_ok(b))
        bit_clr(b);
}

static uint32_t usable_sectors(void) {
    uint32_t n = blk_sectors();
    return n > MAX_SECTORS ? MAX_SECTORS : n;
}

/* ---------------- inode ---------------- */

static int ino_valid(uint32_t n) { return n > 0 && n < INODE_COUNT && inodes[n].mode; }
static int is_dir(uint32_t n)    { return FS_ISDIR(inodes[n].mode); }

static uint16_t ino_alloc(uint16_t mode) {
    for (uint16_t n = 2; n < INODE_COUNT; n++)
        if (!inodes[n].mode) {
            memset(&inodes[n], 0, sizeof(inodes[n]));
            inodes[n].mode = mode;
            inodes[n].nlink = 1;
            return n;
        }
    return 0;
}

static void ino_free(uint16_t n) {
    struct inode *in = &inodes[n];
    uint32_t nb = blocks_of(in->size);
    for (uint32_t i = 0; i < nb && i < DIRECT; i++)
        free_block(in->blocks[i]);
    memset(in, 0, sizeof(*in));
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
    mount_err = FS_ENOFS;
    if (blk_read(0, 1, &sb)) {
        mount_err = FS_EIO;
        return FS_EIO;
    }
    if (sb.magic == FS_MAGIC_OLD) {
        mount_err = FS_EOLD;
        return FS_EOLD;
    }
    if (sb.magic != FS_MAGIC)
        return FS_ENOFS;

    uint32_t bs = (sb.total + BITS_PER_SECTOR - 1) / BITS_PER_SECTOR;
    if (sb.total == 0 || sb.total > usable_sectors() || sb.bitmap_start != 1 ||
        sb.bitmap_sectors != bs || sb.inode_start != 1 + bs ||
        sb.inode_sectors != INODE_SECTORS || sb.inode_count != INODE_COUNT ||
        sb.data_start != sb.inode_start + INODE_SECTORS || sb.data_start >= sb.total)
        return FS_ENOFS;                   /* 매직은 맞지만 구조가 이상함 */

    if (alloc_buffers(sb.bitmap_sectors)) {
        mount_err = FS_EIO;
        return FS_EIO;
    }
    if (blk_read(sb.bitmap_start, sb.bitmap_sectors, bitmap) ||
        blk_read(sb.inode_start, INODE_SECTORS, inodes)) {
        mount_err = FS_EIO;
        return FS_EIO;
    }
    if (!ino_valid(FS_ROOT_INO) || !is_dir(FS_ROOT_INO))
        return FS_ENOFS;
    mounted = 1;
    mount_err = FS_OK;
    return FS_OK;
}

static int flush_bitmap(void) {
    return blk_write(sb.bitmap_start, sb.bitmap_sectors, bitmap) ? FS_EIO : FS_OK;
}

static int flush_inode(uint16_t n) {
    uint32_t sec = (uint32_t)n * INODE_SIZE / SECTOR;
    return blk_write(sb.inode_start + sec, 1, (uint8_t *)inodes + sec * SECTOR) ? FS_EIO : FS_OK;
}

/* ---------------- 디렉터리 ---------------- */

static void set_name(char *dst, const char *src) {
    size_t i = 0;
    for (; src[i] && i < sizeof(((struct dirent *)0)->name) - 1; i++)
        dst[i] = src[i];
    dst[i] = '\0';
}

/* 디렉터리 d 의 i번째 블록을 읽고, 그 블록에서 유효한 항목 수를 돌려준다(-1=오류) */
static int dir_block(uint16_t d, uint32_t i, struct dirent *ents) {
    struct inode *in = &inodes[d];
    if (i >= DIRECT || !block_ok(in->blocks[i]) || blk_read(in->blocks[i], 1, ents))
        return -1;
    uint32_t n = in->size - i * SECTOR;
    if (n > SECTOR)
        n = SECTOR;
    return (int)(n / DIRENT_SIZE);
}

static uint16_t dir_lookup(uint16_t d, const char *name) {
    struct dirent ents[DIRENTS_PER_SEC];
    uint32_t nblk = blocks_of(inodes[d].size);
    for (uint32_t i = 0; i < nblk; i++) {
        int n = dir_block(d, i, ents);
        if (n < 0)
            return 0;
        for (int j = 0; j < n; j++)
            if (ents[j].ino && strcmp(ents[j].name, name) == 0)
                return ents[j].ino;
    }
    return 0;
}

/* 항목을 지운 뒤 호출: 끝쪽의 빈 칸을 걷어내 size 를 줄이고, 더 이상 안 쓰는 블록은 돌려준다.
 * ("." 과 ".." 두 칸은 항상 남는다) 바뀐 디렉터리 inode 와 비트맵은 호출자가 flush 한다. */
static void dir_trim(uint16_t d) {
    struct inode *in = &inodes[d];
    struct dirent ents[DIRENTS_PER_SEC];
    uint32_t nblk = blocks_of(in->size);
    uint32_t used = 2;
    for (int i = (int)nblk - 1; i >= 0 && used == 2; i--) {
        int n = dir_block(d, (uint32_t)i, ents);
        if (n < 0)
            return;
        for (int j = n - 1; j >= 0; j--) {
            if (ents[j].ino) {
                uint32_t u = (uint32_t)i * DIRENTS_PER_SEC + (uint32_t)j + 1;
                if (u > used)
                    used = u;
                break;
            }
        }
        if (used > 2)
            break;
    }
    uint32_t new_size = used * DIRENT_SIZE;
    for (uint32_t b = blocks_of(new_size); b < nblk && b < DIRECT; b++) {
        free_block(in->blocks[b]);
        in->blocks[b] = 0;
    }
    in->size = new_size;
}

/* 이름 name 의 항목을 ino 로 바꾼다. ino==0 이면 항목을 지운다. 찾으면 0 */
static int dir_replace(uint16_t d, const char *name, uint16_t ino) {
    struct dirent ents[DIRENTS_PER_SEC];
    uint32_t nblk = blocks_of(inodes[d].size);
    for (uint32_t i = 0; i < nblk; i++) {
        int n = dir_block(d, i, ents);
        if (n < 0)
            return FS_EIO;
        for (int j = 0; j < n; j++) {
            if (ents[j].ino && strcmp(ents[j].name, name) == 0) {
                if (ino) {
                    ents[j].ino = ino;
                } else {
                    memset(&ents[j], 0, sizeof(ents[j]));
                }
                if (blk_write(inodes[d].blocks[i], 1, ents))
                    return FS_EIO;
                if (!ino) {
                    dir_trim(d);                         /* 지웠다면 디렉터리 꼬리를 줄인다 */
                    inodes[d].mtime = clock_now();
                }
                return FS_OK;
            }
        }
    }
    return FS_ENOENT;
}

/* 디렉터리에 항목 추가. 디렉터리 inode(size/blocks)나 비트맵이 바뀔 수 있으니 호출자가 flush 한다. */
static int dir_add(uint16_t d, const char *name, uint16_t ino) {
    struct inode *in = &inodes[d];
    in->mtime = clock_now();                         /* 디렉터리 내용이 바뀐 시각 */
    struct dirent ents[DIRENTS_PER_SEC];
    uint32_t nblk = blocks_of(in->size);

    for (uint32_t i = 0; i < nblk; i++) {            /* 1) 중간에 비어 있는 칸 */
        int n = dir_block(d, i, ents);
        if (n < 0)
            return FS_EIO;
        for (int j = 0; j < n; j++) {
            if (!ents[j].ino) {
                ents[j].ino = ino;
                set_name(ents[j].name, name);
                return blk_write(in->blocks[i], 1, ents) ? FS_EIO : FS_OK;
            }
        }
    }

    uint32_t off = in->size % SECTOR;                /* 2) 끝에 덧붙이기 */
    if (off == 0) {
        if (nblk >= DIRECT)
            return FS_EFULL;                         /* 디렉터리가 가득 참 */
        uint16_t b = alloc_block();
        if (!b)
            return FS_EFULL;
        memset(ents, 0, sizeof(ents));
        ents[0].ino = ino;
        set_name(ents[0].name, name);
        if (blk_write(b, 1, ents))
            return FS_EIO;
        in->blocks[nblk] = b;
    } else {
        uint32_t last = nblk - 1;
        if (blk_read(in->blocks[last], 1, ents))
            return FS_EIO;
        struct dirent *e = &ents[off / DIRENT_SIZE];
        e->ino = ino;
        set_name(e->name, name);
        if (blk_write(in->blocks[last], 1, ents))
            return FS_EIO;
    }
    in->size += DIRENT_SIZE;
    return FS_OK;
}

static int dir_list(uint16_t d, struct fs_entry *out, int max) {
    struct dirent ents[DIRENTS_PER_SEC];
    uint32_t nblk = blocks_of(inodes[d].size);
    int count = 0;
    for (uint32_t i = 0; i < nblk; i++) {
        int n = dir_block(d, i, ents);
        if (n < 0)
            return FS_EIO;
        for (int j = 0; j < n && count < max; j++) {
            if (!ents[j].ino || !strcmp(ents[j].name, ".") || !strcmp(ents[j].name, ".."))
                continue;
            if (!ino_valid(ents[j].ino))
                continue;
            set_name(out[count].name, ents[j].name);
            out[count].mode = inodes[ents[j].ino].mode;
            out[count].size = inodes[ents[j].ino].size;
            out[count].mtime = inodes[ents[j].ino].mtime;
            count++;
        }
    }
    return count;
}

static int dir_is_empty(uint16_t d) {
    struct dirent ents[DIRENTS_PER_SEC];
    uint32_t nblk = blocks_of(inodes[d].size);
    for (uint32_t i = 0; i < nblk; i++) {
        int n = dir_block(d, i, ents);
        if (n < 0)
            return 0;
        for (int j = 0; j < n; j++)
            if (ents[j].ino && strcmp(ents[j].name, ".") && strcmp(ents[j].name, ".."))
                return 0;
    }
    return 1;
}

/* 부모 디렉터리 d 안에서 inode child 의 이름을 찾는다 (getcwd 용) */
static int dir_name_of(uint16_t d, uint16_t child, char *out) {
    struct dirent ents[DIRENTS_PER_SEC];
    uint32_t nblk = blocks_of(inodes[d].size);
    for (uint32_t i = 0; i < nblk; i++) {
        int n = dir_block(d, i, ents);
        if (n < 0)
            return -1;
        for (int j = 0; j < n; j++) {
            if (ents[j].ino == child && strcmp(ents[j].name, ".") && strcmp(ents[j].name, "..")) {
                set_name(out, ents[j].name);
                return 0;
            }
        }
    }
    return -1;
}

/* ---------------- 경로 해석 ---------------- */

static int valid_leaf(const char *name) {
    size_t n = strlen(name);
    if (n == 0 || n > FS_NAME_MAX || !strcmp(name, ".") || !strcmp(name, ".."))
        return 0;
    for (size_t i = 0; i < n; i++)
        if (name[i] <= 32 || name[i] >= 127 || name[i] == '/')
            return 0;
    return 1;
}

/* 경로를 "마지막 이름의 부모 디렉터리"와 "마지막 이름"으로 나눈다.
 * 중간 디렉터리들은 실제로 따라 내려가며 확인한다. 마지막 이름이 비어 있으면 경로가 "/" 처럼 디렉터리 자체를 가리킨다. */
static int split_path(const char *path, uint16_t *parent, char *leaf) {
    if (!path || !path[0] || strlen(path) >= FS_PATH_MAX)
        return FS_EINVAL;
    uint16_t cur = (path[0] == '/') ? FS_ROOT_INO : cur_dir();
    const char *p = path;
    while (*p == '/')
        p++;
    for (;;) {
        char name[FS_NAME_MAX + 1];
        size_t n = 0;
        while (*p && *p != '/') {
            if (n >= FS_NAME_MAX)
                return FS_EINVAL;
            name[n++] = *p++;
        }
        name[n] = '\0';
        while (*p == '/')
            p++;
        if (*p == '\0') {                            /* 마지막 이름 */
            *parent = cur;
            memcpy(leaf, name, n + 1);
            return FS_OK;
        }
        uint16_t next = dir_lookup(cur, name);       /* 중간 이름: 디렉터리로 내려간다 */
        if (!next)
            return FS_ENOENT;
        if (!is_dir(next))
            return FS_ENOTDIR;
        cur = next;
    }
}

static int resolve(const char *path, uint16_t *ino) {
    uint16_t parent;
    char leaf[FS_NAME_MAX + 1];
    int rc = split_path(path, &parent, leaf);
    if (rc != FS_OK)
        return rc;
    if (leaf[0] == '\0') {
        *ino = parent;
        return FS_OK;
    }
    uint16_t n = dir_lookup(parent, leaf);
    if (!n)
        return FS_ENOENT;
    *ino = n;
    return FS_OK;
}

/* ---------------- 포맷 / 마운트 ---------------- */

static int mkdir_in(uint16_t parent, const char *leaf) {
    if (!valid_leaf(leaf))
        return FS_EINVAL;
    if (dir_lookup(parent, leaf))
        return FS_EEXIST;
    uint16_t ino = ino_alloc(FS_S_IFDIR | 0755);
    if (!ino)
        return FS_EFILES;
    uint16_t b = alloc_block();
    if (!b) {
        inodes[ino].mode = 0;
        return FS_EFULL;
    }
    struct inode *in = &inodes[ino];
    in->nlink = 2;
    in->size = 2 * DIRENT_SIZE;
    in->blocks[0] = b;
    in->mtime = clock_now();

    struct dirent ents[DIRENTS_PER_SEC];
    memset(ents, 0, sizeof(ents));
    ents[0].ino = ino;
    set_name(ents[0].name, ".");
    ents[1].ino = parent;
    set_name(ents[1].name, "..");

    int rc = blk_write(b, 1, ents) ? FS_EIO : FS_OK;
    if (rc == FS_OK)
        rc = dir_add(parent, leaf, ino);
    if (rc == FS_OK) {
        inodes[parent].nlink++;
        rc = flush_bitmap();
        if (rc == FS_OK) rc = flush_inode(ino);
        if (rc == FS_OK) rc = flush_inode(parent);
    }
    if (rc != FS_OK)
        load_meta();                                 /* 실패하면 디스크 기준으로 되돌림 */
    return rc;
}

static int format_locked(void) {
    uint32_t total = usable_sectors();
    if (total < 128)
        return FS_ENOFS;                             /* 디스크가 너무 작음 */

    memset(&sb, 0, sizeof(sb));
    sb.magic = FS_MAGIC;
    sb.total = total;
    sb.bitmap_start = 1;
    sb.bitmap_sectors = (total + BITS_PER_SECTOR - 1) / BITS_PER_SECTOR;
    sb.inode_start = 1 + sb.bitmap_sectors;
    sb.inode_sectors = INODE_SECTORS;
    sb.inode_count = INODE_COUNT;
    sb.data_start = sb.inode_start + INODE_SECTORS;

    mounted = 0;
    if (alloc_buffers(sb.bitmap_sectors))
        return FS_EIO;

    memset(bitmap, 0, bitmap_bytes);
    for (uint32_t b = 0; b < sb.data_start; b++)
        bit_set(b);                                  /* 메타데이터 영역은 사용 중 */
    for (uint32_t b = total; b < bitmap_bytes * 8; b++)
        bit_set(b);                                  /* 디스크 밖 비트도 사용 중 */
    memset(inodes, 0, INODE_SECTORS * SECTOR);

    /* 루트 디렉터리: inode 1, "." 과 ".." 모두 자기 자신 */
    struct inode *root = &inodes[FS_ROOT_INO];
    uint16_t b = alloc_block();
    root->mode = FS_S_IFDIR | 0755;
    root->nlink = 2;
    root->size = 2 * DIRENT_SIZE;
    root->blocks[0] = b;
    root->mtime = clock_now();
    struct dirent ents[DIRENTS_PER_SEC];
    memset(ents, 0, sizeof(ents));
    ents[0].ino = FS_ROOT_INO;
    set_name(ents[0].name, ".");
    ents[1].ino = FS_ROOT_INO;
    set_name(ents[1].name, "..");

    if (blk_write(b, 1, ents) || blk_write(0, 1, &sb) ||
        blk_write(sb.bitmap_start, sb.bitmap_sectors, bitmap) ||
        blk_write(sb.inode_start, INODE_SECTORS, inodes))
        return FS_EIO;
    mounted = 1;
    mount_err = FS_OK;

    static const char *const skeleton[] = { "bin", "home", "tmp", "etc" };   /* 리눅스식 기본 디렉터리 */
    for (unsigned i = 0; i < sizeof(skeleton) / sizeof(skeleton[0]); i++) {
        int rc = mkdir_in(FS_ROOT_INO, skeleton[i]);
        if (rc != FS_OK)
            return rc;
    }
    return FS_OK;
}

/* ---------------- 공개 함수: 마운트/포맷 ---------------- */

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

int fs_mounted(void)     { return mounted; }
int fs_mount_error(void) { return mount_err; }

/* ---------------- 공개 함수: 조회 ---------------- */

int fs_list(const char *path, struct fs_entry *out, int max) {
    lock();
    int rc;
    uint16_t ino;
    if (!mounted)
        rc = FS_ENOFS;
    else if ((rc = resolve(path, &ino)) == FS_OK)
        rc = is_dir(ino) ? dir_list(ino, out, max) : FS_ENOTDIR;
    unlock();
    return rc;
}

int fs_stat(const char *path, struct fs_stat *st) {
    lock();
    int rc;
    uint16_t ino;
    if (!mounted) {
        rc = FS_ENOFS;
    } else if ((rc = resolve(path, &ino)) == FS_OK) {
        st->mode = inodes[ino].mode;
        st->nlink = inodes[ino].nlink;
        st->size = inodes[ino].size;
        st->ino = ino;
        st->mtime = inodes[ino].mtime;
    }
    unlock();
    return rc;
}

int fs_size(const char *path) {
    struct fs_stat st;
    int rc = fs_stat(path, &st);
    if (rc != FS_OK)
        return rc;
    return FS_ISDIR(st.mode) ? FS_EISDIR : (int)st.size;
}

static int read_locked(const char *path, void *buf, uint32_t max) {
    if (!mounted)
        return FS_ENOFS;
    uint16_t ino;
    int rc = resolve(path, &ino);
    if (rc != FS_OK)
        return rc;
    if (is_dir(ino))
        return FS_EISDIR;

    const struct inode *in = &inodes[ino];
    uint32_t len = in->size < max ? in->size : max;
    uint8_t sec[SECTOR];
    uint8_t *dst = buf;
    for (uint32_t i = 0; i * SECTOR < len; i++) {
        if (i >= DIRECT || !block_ok(in->blocks[i]))
            return FS_EIO;                           /* 손상된 inode */
        if (blk_read(in->blocks[i], 1, sec))
            return FS_EIO;
        uint32_t n = len - i * SECTOR;
        if (n > SECTOR)
            n = SECTOR;
        memcpy(dst + i * SECTOR, sec, n);
    }
    return (int)len;
}

int fs_read(const char *path, void *buf, uint32_t max) {
    lock();
    int rc = read_locked(path, buf, max);
    unlock();
    return rc;
}

int fs_getcwd(char *buf, uint32_t size) {
    lock();
    int rc = FS_OK;
    if (!mounted) {
        rc = FS_ENOFS;
    } else {
        char tmp[FS_PATH_MAX];
        int pos = FS_PATH_MAX - 1;
        tmp[pos] = '\0';
        uint16_t cur = cur_dir();
        int guard = 0;
        while (cur != FS_ROOT_INO && guard++ < 128) {
            uint16_t parent = dir_lookup(cur, "..");
            char name[FS_NAME_MAX + 1];
            if (!parent || dir_name_of(parent, cur, name) < 0) {
                rc = FS_ENOENT;
                break;
            }
            int n = (int)strlen(name);
            if (pos - n - 1 < 0) {
                rc = FS_EINVAL;
                break;
            }
            pos -= n;
            memcpy(tmp + pos, name, (size_t)n);
            tmp[--pos] = '/';
            cur = parent;
        }
        if (rc == FS_OK) {
            const char *s = tmp + pos;
            if (cur == FS_ROOT_INO && tmp[pos] == '\0')
                s = "/";
            if (strlen(s) + 1 > size)
                rc = FS_EINVAL;
            else
                memcpy(buf, s, strlen(s) + 1);
        }
    }
    unlock();
    return rc;
}

int fs_chdir(const char *path) {
    lock();
    int rc;
    uint16_t ino;
    if (!mounted) {
        rc = FS_ENOFS;
    } else if ((rc = resolve(path, &ino)) == FS_OK) {
        if (!is_dir(ino)) {
            rc = FS_ENOTDIR;
        } else {
            struct task *t = task_current();
            if (t)
                t->cwd = ino;
        }
    }
    unlock();
    return rc;
}

/* ---------------- 공개 함수: 쓰기 ---------------- */

int fs_resolve_target(const char *path, uint16_t *dir, char *leaf) {
    lock();
    int rc = mounted ? split_path(path, dir, leaf) : FS_ENOFS;
    if (rc == FS_OK && !valid_leaf(leaf))
        rc = FS_EINVAL;
    unlock();
    return rc;
}

static int write_in_locked(uint16_t dir, const char *leaf, const void *data, uint32_t len) {
    if (!mounted)
        return FS_ENOFS;
    if (!valid_leaf(leaf))
        return FS_EINVAL;
    if (len > FS_MAX_FILE_SIZE)
        return FS_ETOOBIG;
    if (!ino_valid(dir) || !is_dir(dir))
        return FS_ENOTDIR;

    uint16_t ino = dir_lookup(dir, leaf);
    uint32_t need = blocks_of(len), old = 0;
    int created = 0;
    if (ino) {
        if (is_dir(ino))
            return FS_EISDIR;
        old = blocks_of(inodes[ino].size);
    } else {
        ino = ino_alloc(FS_S_IFREG | 0644);
        if (!ino)
            return FS_EFILES;
        created = 1;
    }
    if (free_blocks() + old < need) {
        if (created)
            inodes[ino].mode = 0;
        return FS_EFULL;
    }

    struct inode *in = &inodes[ino];
    for (uint32_t i = 0; i < old && i < DIRECT; i++)     /* 옛 블록 반납 (메모리상) */
        free_block(in->blocks[i]);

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
        in->size = len;
        in->mtime = clock_now();
        memcpy(in->blocks, nb, sizeof(nb));
        if (created)
            rc = dir_add(dir, leaf, ino);
    }
    if (rc == FS_OK) rc = flush_bitmap();
    if (rc == FS_OK) rc = flush_inode(ino);
    if (rc == FS_OK && created) rc = flush_inode(dir);
    if (rc != FS_OK)
        load_meta();                                     /* 실패하면 메모리 상태를 디스크 기준으로 되돌림 */
    return rc;
}

int fs_write_in(uint16_t dir, const char *leaf, const void *data, uint32_t len) {
    lock();
    int rc = write_in_locked(dir, leaf, data, len);
    unlock();
    return rc;
}

int fs_write(const char *path, const void *data, uint32_t len) {
    lock();
    int rc = FS_ENOFS;
    if (mounted) {
        uint16_t dir;
        char leaf[FS_NAME_MAX + 1];
        rc = split_path(path, &dir, leaf);
        if (rc == FS_OK)
            rc = write_in_locked(dir, leaf, data, len);
    }
    unlock();
    return rc;
}

static int delete_locked(const char *path) {
    if (!mounted)
        return FS_ENOFS;
    uint16_t parent;
    char leaf[FS_NAME_MAX + 1];
    int rc = split_path(path, &parent, leaf);
    if (rc != FS_OK)
        return rc;
    if (!valid_leaf(leaf))
        return FS_EINVAL;
    uint16_t ino = dir_lookup(parent, leaf);
    if (!ino)
        return FS_ENOENT;
    if (is_dir(ino))
        return FS_EISDIR;

    rc = dir_replace(parent, leaf, 0);
    if (rc == FS_OK) {
        ino_free(ino);
        rc = flush_bitmap();
        if (rc == FS_OK) rc = flush_inode(ino);
        if (rc == FS_OK) rc = flush_inode(parent);
    }
    if (rc != FS_OK)
        load_meta();
    return rc;
}

int fs_delete(const char *path) {
    lock();
    int rc = delete_locked(path);
    unlock();
    return rc;
}

static int mkdir_locked(const char *path) {
    if (!mounted)
        return FS_ENOFS;
    uint16_t parent;
    char leaf[FS_NAME_MAX + 1];
    int rc = split_path(path, &parent, leaf);
    if (rc != FS_OK)
        return rc;
    if (leaf[0] == '\0' || !strcmp(leaf, ".") || !strcmp(leaf, ".."))
        return dir_lookup(parent, leaf[0] ? leaf : ".") ? FS_EEXIST : FS_EINVAL;
    return mkdir_in(parent, leaf);
}

int fs_mkdir(const char *path) {
    lock();
    int rc = mkdir_locked(path);
    unlock();
    return rc;
}

static int rmdir_locked(const char *path) {
    if (!mounted)
        return FS_ENOFS;
    uint16_t parent;
    char leaf[FS_NAME_MAX + 1];
    int rc = split_path(path, &parent, leaf);
    if (rc != FS_OK)
        return rc;
    if (!valid_leaf(leaf))
        return FS_EINVAL;
    uint16_t ino = dir_lookup(parent, leaf);
    if (!ino)
        return FS_ENOENT;
    if (!is_dir(ino))
        return FS_ENOTDIR;
    if (ino == FS_ROOT_INO || task_cwd_used(ino))
        return FS_EBUSY;
    if (!dir_is_empty(ino))
        return FS_ENOTEMPTY;

    rc = dir_replace(parent, leaf, 0);
    if (rc == FS_OK) {
        ino_free(ino);
        inodes[parent].nlink--;
        rc = flush_bitmap();
        if (rc == FS_OK) rc = flush_inode(ino);
        if (rc == FS_OK) rc = flush_inode(parent);
    }
    if (rc != FS_OK)
        load_meta();
    return rc;
}

int fs_rmdir(const char *path) {
    lock();
    int rc = rmdir_locked(path);
    unlock();
    return rc;
}

static int rename_locked(const char *from, const char *to) {
    if (!mounted)
        return FS_ENOFS;
    uint16_t sp, dp;
    char sl[FS_NAME_MAX + 1], dl[FS_NAME_MAX + 1];
    int rc = split_path(from, &sp, sl);
    if (rc != FS_OK)
        return rc;
    rc = split_path(to, &dp, dl);
    if (rc != FS_OK)
        return rc;
    if (!valid_leaf(sl) || !valid_leaf(dl))
        return FS_EINVAL;

    uint16_t src = dir_lookup(sp, sl);
    if (!src)
        return FS_ENOENT;
    uint16_t dst = dir_lookup(dp, dl);
    if (dst == src)
        return FS_OK;                                    /* 같은 것으로의 이동 */
    int sdir = is_dir(src);

    if (sdir) {                                          /* 디렉터리를 자기 자신 안으로 옮길 수 없다 */
        uint16_t c = dp;
        for (int guard = 0; guard < 64; guard++) {
            if (c == src)
                return FS_EINVAL;
            if (c == FS_ROOT_INO)
                break;
            c = dir_lookup(c, "..");
            if (!c)
                break;
        }
    }
    if (dst) {
        if (is_dir(dst))
            return FS_EISDIR;                            /* 디렉터리는 덮어쓰지 않는다 */
        if (sdir)
            return FS_ENOTDIR;
        rc = dir_replace(dp, dl, 0);                     /* 파일을 파일 위로 옮기면 대상은 사라진다 */
        if (rc == FS_OK)
            ino_free(dst);
    }
    if (rc == FS_OK)
        rc = dir_add(dp, dl, src);
    if (rc == FS_OK)
        rc = dir_replace(sp, sl, 0);
    if (rc == FS_OK && sdir && sp != dp) {               /* 디렉터리가 다른 부모로 옮겨졌다: ".." 갱신 */
        rc = dir_replace(src, "..", dp);
        inodes[sp].nlink--;
        inodes[dp].nlink++;
    }
    if (rc == FS_OK) rc = flush_bitmap();
    if (rc == FS_OK) rc = flush_inode(sp);
    if (rc == FS_OK) rc = flush_inode(dp);
    if (rc == FS_OK && dst) rc = flush_inode(dst);
    if (rc != FS_OK)
        load_meta();
    return rc;
}

int fs_rename(const char *from, const char *to) {
    lock();
    int rc = rename_locked(from, to);
    unlock();
    return rc;
}

int fs_touch(const char *path) {
    lock();
    int rc;
    uint16_t ino;
    if (!mounted) {
        rc = FS_ENOFS;
    } else if ((rc = resolve(path, &ino)) == FS_OK) {
        inodes[ino].mtime = clock_now();                 /* 있으면 수정 시간만 갱신 */
        rc = flush_inode(ino);
        if (rc != FS_OK)
            load_meta();
    } else if (rc == FS_ENOENT) {
        uint16_t dir;
        char leaf[FS_NAME_MAX + 1];
        rc = split_path(path, &dir, leaf);               /* 없으면 빈 파일을 만든다 */
        if (rc == FS_OK)
            rc = write_in_locked(dir, leaf, "", 0);
    }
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
    info->files = info->dirs = info->inodes_free = 0;
    for (int i = 1; i < INODE_COUNT; i++) {
        if (!inodes[i].mode)
            info->inodes_free++;
        else if (FS_ISDIR(inodes[i].mode))
            info->dirs++;
        else
            info->files++;
    }
    unlock();
    return FS_OK;
}

const char *fs_strerror(int err) {
    switch (err) {
    case FS_ENOFS:    return "no filesystem (run 'format yes')";
    case FS_ENOENT:   return "no such file or directory";
    case FS_EINVAL:   return "invalid name or path (names: 1-29 chars, no spaces)";
    case FS_ETOOBIG:  return "file too large (max 8192 bytes)";
    case FS_EFULL:    return "disk full";
    case FS_EFILES:   return "too many files and directories (max 255)";
    case FS_EIO:      return "disk I/O error";
    case FS_EISDIR:   return "is a directory";
    case FS_ENOTDIR:  return "not a directory";
    case FS_EEXIST:   return "already exists";
    case FS_ENOTEMPTY: return "directory not empty";
    case FS_EBUSY:    return "resource busy (root, or someone's current directory)";
    case FS_EOLD:     return "old SFS1 disk: convert on the host with 'python3 sfs.py data.img convert'";
    default:          return "unknown error";
    }
}
