/* int 0x80 시스템콜. 사용자 프로그램이 커널 기능을 쓰는 유일한 문.
 * 사용자가 넘긴 포인터는 믿지 않는다: 반드시 "그 프로세스의 사용자 영역에 실제로 연결된
 * 주소인지" 확인한 뒤에만 읽고 쓴다(vm_copy_*). 커널 주소를 넘기면 거절된다. */
#include "syscall.h"
#include "abi.h"
#include "task.h"
#include "vm.h"
#include "vga.h"
#include "fs.h"
#include "file.h"
#include "heap.h"
#include "keyboard.h"
#include "timer.h"
#include "clock.h"
#include "string.h"

#define E_FAULT (-14)       /* 잘못된 포인터 */
#define E_INVAL (-22)
#define E_END   (-1)

static struct file *fd_get(int fd) {
    if (fd < 0 || fd >= TASK_FD_MAX)
        return 0;
    return task_current()->fds[fd];
}

static int sys_write(uint32_t fd, uint32_t buf, uint32_t len) {
    struct file *f = fd_get((int)fd);
    if (!f)
        return E_BADF;
    uint32_t pd = task_current()->pd;
    char tmp[128];
    uint32_t done = 0;
    while (done < len) {
        uint32_t n = len - done;
        if (n > sizeof(tmp))
            n = sizeof(tmp);
        if (vm_copy_from_user(pd, tmp, buf + done, n) < 0)
            return E_FAULT;
        int rc = file_write(f, tmp, n);
        if (rc == E_PIPE)
            task_exit_code(141);                 /* 읽는 쪽이 없는 파이프에 씀: 조용히 종료 (유닉스의 SIGPIPE) */
        if (rc < 0)
            return rc;
        done += n;
    }
    return (int)len;
}

static int sys_read(uint32_t fd, uint32_t buf, uint32_t len) {
    struct file *f = fd_get((int)fd);
    if (!f)
        return E_BADF;
    if (len == 0)
        return 0;
    char tmp[256];
    int n = file_read(f, tmp, len < sizeof(tmp) ? len : sizeof(tmp));
    if (n > 0 && vm_copy_to_user(task_current()->pd, buf, tmp, (uint32_t)n) < 0)
        return E_FAULT;
    return n;
}

static int sys_open(uint32_t name_va, uint32_t flags) {
    struct task *t = task_current();
    char name[FS_PATH_MAX];
    if (vm_strncpy_from_user(t->pd, name, name_va, sizeof(name)) < 0)
        return E_FAULT;
    if (flags > O_APPEND)
        return E_INVAL;
    int fd = 3;
    while (fd < TASK_FD_MAX && t->fds[fd])
        fd++;
    if (fd == TASK_FD_MAX)
        return E_MFILE;
    int err = 0;
    struct file *f = file_open(name, (int)flags, &err);
    if (!f)
        return err;
    t->fds[fd] = f;
    return fd;
}

static int sys_close(uint32_t fd) {
    struct file *f = fd_get((int)fd);
    if (!f)
        return E_BADF;
    task_current()->fds[fd] = 0;
    file_put(f);
    return 0;
}

/* 사용자가 준 경로 문자열을 커널 버퍼로 안전하게 복사 */
static int user_path(uint32_t va, char *path) {
    int n = vm_strncpy_from_user(task_current()->pd, path, va, FS_PATH_MAX);
    return n < 0 ? E_FAULT : 0;
}

static int sys_file_read(uint32_t path_va, uint32_t buf, uint32_t max) {
    uint32_t pd = task_current()->pd;
    char path[FS_PATH_MAX];
    if (user_path(path_va, path) < 0)
        return E_FAULT;
    if (max > FS_MAX_FILE_SIZE)
        max = FS_MAX_FILE_SIZE;
    uint8_t *k = kmalloc(max ? max : 1);
    if (!k)
        return FS_EIO;
    int n = fs_read(path, k, max);
    if (n > 0 && vm_copy_to_user(pd, buf, k, (uint32_t)n) < 0)
        n = E_FAULT;
    kfree(k);
    return n;
}

static int sys_file_write(uint32_t path_va, uint32_t buf, uint32_t len) {
    uint32_t pd = task_current()->pd;
    char path[FS_PATH_MAX];
    if (user_path(path_va, path) < 0)
        return E_FAULT;
    if (len > FS_MAX_FILE_SIZE)
        return FS_ETOOBIG;
    uint8_t *k = kmalloc(len ? len : 1);
    if (!k)
        return FS_EIO;
    int rc = vm_copy_from_user(pd, k, buf, len) < 0 ? E_FAULT : fs_write(path, k, len);
    kfree(k);
    return rc;
}

/* 경로 하나를 받는 시스템콜들: delete / mkdir / rmdir / chdir */
static int sys_path_op(uint32_t nr, uint32_t path_va) {
    char path[FS_PATH_MAX];
    if (user_path(path_va, path) < 0)
        return E_FAULT;
    switch (nr) {
    case SYS_FILE_DELETE: return fs_delete(path);
    case SYS_MKDIR:       return fs_mkdir(path);
    case SYS_RMDIR:       return fs_rmdir(path);
    case SYS_TOUCH:       return fs_touch(path);
    default:              return fs_chdir(path);
    }
}

static int sys_rename(uint32_t from_va, uint32_t to_va) {
    char from[FS_PATH_MAX], to[FS_PATH_MAX];
    if (user_path(from_va, from) < 0 || user_path(to_va, to) < 0)
        return E_FAULT;
    return fs_rename(from, to);
}

static int sys_getcwd(uint32_t buf_va, uint32_t size) {
    char cwd[FS_PATH_MAX];
    int rc = fs_getcwd(cwd, sizeof(cwd));
    if (rc < 0)
        return rc;
    uint32_t n = (uint32_t)strlen(cwd) + 1;
    if (n > size)
        return E_INVAL;
    if (vm_copy_to_user(task_current()->pd, buf_va, cwd, n) < 0)
        return E_FAULT;
    return (int)n - 1;
}

static int sys_stat(uint32_t path_va, uint32_t out_va) {
    char path[FS_PATH_MAX];
    struct fs_stat st;
    if (user_path(path_va, path) < 0)
        return E_FAULT;
    int rc = fs_stat(path, &st);
    if (rc < 0)
        return rc;
    struct abi_stat as = { st.mode, st.size, st.ino, st.nlink, st.mtime };
    return vm_copy_to_user(task_current()->pd, out_va, &as, sizeof(as)) < 0 ? E_FAULT : 0;
}

static int sys_readdir(uint32_t path_va, uint32_t index, uint32_t out_va) {
    char path[FS_PATH_MAX];
    if (user_path(path_va, path) < 0)
        return E_FAULT;
    struct fs_entry *list = kmalloc(sizeof(*list) * FS_LIST_MAX);
    if (!list)
        return FS_EIO;
    int n = fs_list(path, list, FS_LIST_MAX);
    int rc;
    if (n < 0) {
        rc = n;
    } else if (index >= (uint32_t)n) {
        rc = E_END;
    } else {
        struct abi_dirent de;
        memset(&de, 0, sizeof(de));
        memcpy(de.name, list[index].name, sizeof(list[index].name));
        de.size = list[index].size;
        de.mode = list[index].mode;
        de.mtime = list[index].mtime;
        rc = vm_copy_to_user(task_current()->pd, out_va, &de, sizeof(de)) < 0 ? E_FAULT : 0;
    }
    kfree(list);
    return rc;
}

static int sys_putat(uint32_t pos, uint32_t buf, uint32_t lenattr) {
    char tmp[80];
    uint32_t len = lenattr & 0xFFFF;
    if (len > sizeof(tmp))
        return E_INVAL;
    if (vm_copy_from_user(task_current()->pd, tmp, buf, len) < 0)
        return E_FAULT;
    vga_putat((int)(pos & 0xFF), (int)((pos >> 8) & 0xFF), tmp, (int)len, (uint8_t)((lenattr >> 16) & 0xFF));
    return 0;
}

void syscall_handler(struct regs *r) {
    __asm__ volatile ("sti");                   /* 시스템콜 도중에도 타이머/키보드 인터럽트 허용 */

    int ret = E_INVAL;
    switch (r->eax) {
    case SYS_EXIT:        task_exit_code((int)r->ebx);                          /* 돌아오지 않음 */
    case SYS_WRITE:       ret = sys_write(r->ebx, r->ecx, r->edx); break;
    case SYS_READ:        ret = sys_read(r->ebx, r->ecx, r->edx); break;
    case SYS_SLEEP:       task_sleep(r->ebx); ret = 0; break;
    case SYS_GETPID:      ret = task_current()->id; break;
    case SYS_TICKS:       ret = (int)timer_ticks(); break;
    case SYS_YIELD:       task_yield(); ret = 0; break;
    case SYS_FILE_READ:   ret = sys_file_read(r->ebx, r->ecx, r->edx); break;
    case SYS_FILE_WRITE:  ret = sys_file_write(r->ebx, r->ecx, r->edx); break;
    case SYS_FILE_DELETE:
    case SYS_MKDIR:
    case SYS_RMDIR:
    case SYS_TOUCH:
    case SYS_CHDIR:       ret = sys_path_op(r->eax, r->ebx); break;
    case SYS_TIME: {
        struct abi_time at = { clock_now(), clock_tz() };
        ret = vm_copy_to_user(task_current()->pd, r->ebx, &at, sizeof(at)) < 0 ? E_FAULT : 0;
        break;
    }
    case SYS_READDIR:     ret = sys_readdir(r->ebx, r->ecx, r->edx); break;
    case SYS_GETCWD:      ret = sys_getcwd(r->ebx, r->ecx); break;
    case SYS_RENAME:      ret = sys_rename(r->ebx, r->ecx); break;
    case SYS_STAT:        ret = sys_stat(r->ebx, r->ecx); break;
    case SYS_GOTOXY:      vga_gotoxy((int)r->ebx, (int)r->ecx); ret = 0; break;
    case SYS_PUTAT:       ret = sys_putat(r->ebx, r->ecx, r->edx); break;
    case SYS_CLEAR:       vga_clear(); ret = 0; break;
    case SYS_OPEN:        ret = sys_open(r->ebx, r->ecx); break;
    case SYS_CLOSE:       ret = sys_close(r->ebx); break;
    case SYS_ISATTY:      ret = fd_get((int)r->ebx) ? file_is_console(fd_get((int)r->ebx)) : E_BADF; break;
    case SYS_COLOR:       vga_set_color((enum vga_color)(r->ebx & 15), (enum vga_color)(r->ecx & 15)); ret = 0; break;
    default: break;
    }
    r->eax = (uint32_t)ret;                     /* iret 후 사용자 프로그램의 eax 가 된다 */
}
