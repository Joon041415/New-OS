#include "file.h"
#include "abi.h"
#include "fs.h"
#include "heap.h"
#include "irq.h"
#include "keyboard.h"
#include "string.h"
#include "task.h"
#include "vga.h"

#define PIPE_SIZE 512            /* 일부러 작게: 데이터가 많으면 쓰는 쪽이 기다리는 동작이 드러난다 */

enum { F_CONIN, F_CONOUT, F_PIPE_R, F_PIPE_W, F_FILE_R, F_FILE_W };

struct pipe {
    uint8_t  buf[PIPE_SIZE];     /* 원형 버퍼 */
    uint32_t head;               /* 다음에 읽을 위치 */
    uint32_t count;              /* 들어 있는 바이트 수 */
    int readers;                 /* 열려 있는 읽기 끝 개수 */
    int writers;                 /* 열려 있는 쓰기 끝 개수 */
};

struct file {
    int type;
    int refs;
    struct pipe *pipe;
    uint16_t dir;                /* 쓰기용 파일: 저장할 디렉터리(inode)와 */
    char name[FS_NAME_MAX + 1];  /* 그 안에서의 이름. 경로 문자열 대신 기억해야 cd 해도 같은 곳에 저장된다 */
    uint8_t *data;               /* 디스크 파일: 통째로 메모리에 올려 두고 다룬다 */
    uint32_t size;
    uint32_t pos;
};

static struct file con_in  = { .type = F_CONIN };
static struct file con_out = { .type = F_CONOUT };

struct file *file_console_in(void)  { return &con_in; }
struct file *file_console_out(void) { return &con_out; }

int file_is_console(struct file *f) {
    return f == &con_in || f == &con_out;
}

struct file *file_get(struct file *f) {
    if (f && !file_is_console(f)) {
        uint32_t fl = irq_save();
        f->refs++;
        irq_restore(fl);
    }
    return f;
}

void file_put(struct file *f) {
    if (!f || file_is_console(f))
        return;

    uint32_t fl = irq_save();
    int last = (--f->refs == 0);
    irq_restore(fl);
    if (!last)
        return;

    switch (f->type) {
    case F_PIPE_R:
    case F_PIPE_W: {
        struct pipe *p = f->pipe;
        fl = irq_save();
        if (f->type == F_PIPE_R)
            p->readers--;
        else
            p->writers--;
        int dead = (p->readers == 0 && p->writers == 0);
        task_wakeup(p);              /* 반대편이 "끝났다/막혔다"를 알아채게 깨운다 */
        irq_restore(fl);
        if (dead)
            kfree(p);
        break;
    }
    case F_FILE_W:
        fs_write_in(f->dir, f->name, f->data, f->size);   /* 닫을 때 디스크에 저장 */
        kfree(f->data);
        break;
    case F_FILE_R:
        kfree(f->data);
        break;
    }
    kfree(f);
}

int file_pipe(struct file **rd, struct file **wr) {
    struct pipe *p = kmalloc(sizeof(*p));
    struct file *r = kmalloc(sizeof(*r));
    struct file *w = kmalloc(sizeof(*w));
    if (!p || !r || !w) {
        kfree(p);
        kfree(r);
        kfree(w);
        return -1;
    }
    memset(p, 0, sizeof(*p));
    p->readers = p->writers = 1;
    memset(r, 0, sizeof(*r));
    memset(w, 0, sizeof(*w));
    r->type = F_PIPE_R; r->refs = 1; r->pipe = p;
    w->type = F_PIPE_W; w->refs = 1; w->pipe = p;
    *rd = r;
    *wr = w;
    return 0;
}

struct file *file_open(const char *name, int flags, int *err) {
    struct file *f = kmalloc(sizeof(*f));
    if (!f) {
        *err = FS_EIO;
        return 0;
    }
    memset(f, 0, sizeof(*f));
    f->refs = 1;
    if (!name || !name[0]) {
        kfree(f);
        *err = FS_EINVAL;
        return 0;
    }

    if (flags == O_RDONLY) {
        int size = fs_size(name);
        if (size < 0) {
            kfree(f);
            *err = size;
            return 0;
        }
        f->data = kmalloc((size_t)size + 1);
        int n = f->data ? fs_read(name, f->data, (uint32_t)size) : FS_EIO;
        if (n < 0) {
            kfree(f->data);
            kfree(f);
            *err = n;
            return 0;
        }
        f->type = F_FILE_R;
        f->size = (uint32_t)n;
        return f;
    }

    f->data = kmalloc(FS_MAX_FILE_SIZE);
    if (!f->data) {
        kfree(f);
        *err = FS_EIO;
        return 0;
    }
    int rc = fs_resolve_target(name, &f->dir, f->name);   /* 저장될 위치 (디렉터리, 이름) */
    if (rc == FS_OK) {
        int existing = (flags & O_APPEND) ? fs_size(name) : FS_ENOENT;
        if (existing > 0) {
            rc = fs_read(name, f->data, (uint32_t)existing);   /* 이어 쓰기: 기존 내용을 먼저 읽어 둔다 */
            if (rc >= 0)
                f->size = (uint32_t)rc;
        } else if (existing < 0 && existing != FS_ENOENT) {
            rc = existing;                                     /* 디렉터리 등 */
        } else {
            rc = fs_write(name, "", 0);                        /* 만들기/비우기. 공간 확인도 겸한다 */
        }
    }
    if (rc < 0) {
        kfree(f->data);
        kfree(f);
        *err = rc;
        return 0;
    }
    f->type = F_FILE_W;
    return f;
}

/* ---------------- 읽기 / 쓰기 ---------------- */

static int console_read(void *dst, uint32_t n) {
    uint8_t *d = dst;
    int c = keyboard_getc_user();                 /* 첫 글자는 올 때까지 기다린다 */
    if (c < 0)
        return E_INTR;
    uint32_t got = 0;
    d[got++] = (uint8_t)c;
    while (got < n && (c = keyboard_try_getc()) >= 0)
        d[got++] = (uint8_t)c;                    /* 이미 들어와 있는 건 이어서 */
    return (int)got;
}

static int pipe_read(struct pipe *p, uint8_t *dst, uint32_t n) {
    uint32_t fl = irq_save();
    while (p->count == 0) {
        if (p->writers == 0) {                    /* 쓰는 쪽이 전부 닫음 = 끝(EOF) */
            irq_restore(fl);
            return 0;
        }
        if (task_killed()) {
            irq_restore(fl);
            return E_INTR;
        }
        task_wait_on(p);                          /* 데이터가 올 때까지 잠든다 */
    }
    uint32_t got = n < p->count ? n : p->count;
    for (uint32_t i = 0; i < got; i++)
        dst[i] = p->buf[(p->head + i) % PIPE_SIZE];
    p->head = (p->head + got) % PIPE_SIZE;
    p->count -= got;
    task_wakeup(p);                               /* 자리가 났으니 쓰려고 기다리던 쪽을 깨운다 */
    irq_restore(fl);
    return (int)got;
}

static int pipe_write(struct pipe *p, const uint8_t *src, uint32_t n) {
    uint32_t done = 0;
    while (done < n) {
        uint32_t fl = irq_save();
        while (p->count == PIPE_SIZE) {           /* 가득 참: 읽는 쪽이 비울 때까지 기다린다 */
            if (p->readers == 0) {
                irq_restore(fl);
                return E_PIPE;
            }
            if (task_killed()) {
                irq_restore(fl);
                return E_INTR;
            }
            task_wait_on(p);
        }
        if (p->readers == 0) {                    /* 읽는 쪽이 없다 */
            irq_restore(fl);
            return E_PIPE;
        }
        uint32_t room = PIPE_SIZE - p->count;
        uint32_t chunk = (n - done) < room ? (n - done) : room;
        for (uint32_t i = 0; i < chunk; i++)
            p->buf[(p->head + p->count + i) % PIPE_SIZE] = src[done + i];
        p->count += chunk;
        done += chunk;
        task_wakeup(p);                           /* 기다리던 읽는 쪽을 깨운다 */
        irq_restore(fl);
    }
    return (int)done;
}

int file_read(struct file *f, void *dst, uint32_t n) {
    switch (f->type) {
    case F_CONIN:
        return console_read(dst, n);
    case F_PIPE_R:
        return pipe_read(f->pipe, dst, n);
    case F_FILE_R: {
        uint32_t left = f->size - f->pos;
        uint32_t got = n < left ? n : left;
        memcpy(dst, f->data + f->pos, got);
        f->pos += got;
        return (int)got;                          /* 0 이면 파일 끝 */
    }
    default:
        return E_BADF;                            /* 쓰기 전용 */
    }
}

int file_write(struct file *f, const void *src, uint32_t n) {
    const uint8_t *s = src;
    switch (f->type) {
    case F_CONOUT:
        for (uint32_t i = 0; i < n; i++)
            vga_putc((char)s[i]);
        return (int)n;
    case F_PIPE_W:
        return pipe_write(f->pipe, s, n);
    case F_FILE_W:
        if (f->size + n > FS_MAX_FILE_SIZE)
            return FS_ETOOBIG;
        memcpy(f->data + f->size, s, n);
        f->size += n;
        return (int)n;
    default:
        return E_BADF;                            /* 읽기 전용 */
    }
}
