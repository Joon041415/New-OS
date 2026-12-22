/* 커널 스레드 + 사용자 프로세스, 라운드로빈 선점형 스케줄러.
 *
 * - 태스크마다 자기 커널 스택을 가진다. 전환은 switch_context()가 esp 를 바꾸는 것뿐.
 * - 사용자 프로세스는 거기에 더해 자기 페이지 디렉터리(주소 공간)를 가진다.
 *   전환할 때 CR3(주소 공간)와 TSS.esp0(커널 스택)도 함께 바꾼다.
 * - 태스크 0(shell)은 항상 READY 라서 idle 태스크가 필요 없다.
 * - schedule()은 반드시 인터럽트가 꺼진 상태에서 호출한다. */
#include "task.h"
#include "heap.h"
#include "string.h"
#include "timer.h"
#include "irq.h"
#include "vm.h"
#include "gdt.h"
#include "file.h"

#define STACK_SIZE 8192

extern void switch_context(uint32_t *old_esp, uint32_t new_esp);
extern void enter_user(uint32_t eip, uint32_t esp);

static struct task boot_task;
static struct task *current;
static int next_id = 1;
static int fg_ids[8];
static int fg_n;

static void set_name(char *dst, const char *src) {
    int i = 0;
    for (; i < 15 && src[i]; i++)
        dst[i] = src[i];
    dst[i] = '\0';
}

void task_init(void) {
    memset(&boot_task, 0, sizeof(boot_task));
    boot_task.id = 0;
    boot_task.state = TASK_READY;
    boot_task.next = &boot_task;
    boot_task.cwd = 1;                       /* FS_ROOT_INO */
    set_name(boot_task.name, "shell");
    current = &boot_task;
}

struct task *task_current(void) {
    return current;
}

int task_killed(void) {
    return current->killed;
}

static void schedule(void) {
    uint32_t now = timer_ticks();

    struct task *t = current;
    do {
        if (t->state == TASK_SLEEPING && (int32_t)(now - t->wake_tick) >= 0)
            t->state = TASK_READY;
        t = t->next;
    } while (t != current);

    struct task *next = current->next;
    while (next->state != TASK_READY && next != current)
        next = next->next;

    if (next == current || next->state != TASK_READY)
        return;

    struct task *prev = current;
    current = next;
    if (next->kstack_top)
        tss_set_kstack(next->kstack_top);   /* 이 태스크가 사용자 모드에서 인터럽트를 받을 때 쓸 스택 */
    vm_switch(next->pd);                    /* 주소 공간 교체 (커널 스레드는 커널 전용 공간) */
    switch_context(&prev->esp, next->esp);
}

void task_tick(void) {
    schedule();
}

/* 새 태스크가 처음 실행될 때 switch_context 의 ret 이 도착하는 곳 */
static void task_trampoline(void) {
    if (current->pd)
        enter_user(current->user_entry, current->user_esp);   /* iret 이 인터럽트를 켠다 */
    __asm__ volatile ("sti");
    current->entry(current->arg);
    task_exit();
}

static int create(const char *name, void (*entry)(void *), void *arg,
                  uint32_t pd, uint32_t uentry, uint32_t uesp,
                  struct file *in, struct file *out) {
    task_reap();

    struct task *t = kmalloc(sizeof(*t));
    uint8_t *stack = kmalloc(STACK_SIZE);
    if (!t || !stack) {
        kfree(t);
        kfree(stack);
        return -1;
    }
    memset(t, 0, sizeof(*t));
    set_name(t->name, name);
    t->entry = entry;
    t->arg = arg;
    t->stack = stack;
    t->kstack_top = (uint32_t)stack + STACK_SIZE;
    t->state = TASK_READY;
    t->cwd = current ? current->cwd : 1;     /* 만든 쪽의 작업 디렉터리를 물려받는다 */
    t->pd = pd;
    t->user_entry = uentry;
    t->user_esp = uesp;
    if (pd) {                                /* 표준 입출력 연결 (참조를 하나씩 늘려 가진다) */
        t->fds[0] = file_get(in ? in : file_console_in());
        t->fds[1] = file_get(out ? out : file_console_out());
        t->fds[2] = file_get(file_console_out());
    }

    uint32_t *sp = (uint32_t *)(stack + STACK_SIZE);
    *--sp = 0;
    *--sp = (uint32_t)task_trampoline;
    *--sp = 0;                               /* ebp */
    *--sp = 0;                               /* ebx */
    *--sp = 0;                               /* esi */
    *--sp = 0;                               /* edi */
    t->esp = (uint32_t)sp;

    uint32_t f = irq_save();
    t->id = next_id++;
    struct task *tail = &boot_task;
    while (tail->next != &boot_task)
        tail = tail->next;
    tail->next = t;
    t->next = &boot_task;
    irq_restore(f);
    return t->id;
}

int task_create(const char *name, void (*entry)(void *), void *arg) {
    return create(name, entry, arg, 0, 0, 0, 0, 0);
}

int task_create_user(const char *name, uint32_t pd, uint32_t entry, uint32_t esp,
                     struct file *in, struct file *out) {
    return create(name, 0, 0, pd, entry, esp, in, out);
}

void task_yield(void) {
    uint32_t f = irq_save();
    schedule();
    irq_restore(f);
}

void task_sleep(uint32_t ms) {
    uint32_t n = (ms * TIMER_HZ + 999) / 1000;
    if (n == 0)
        n = 1;
    uint32_t f = irq_save();
    current->wake_tick = timer_ticks() + n;
    current->state = TASK_SLEEPING;
    while (current->state != TASK_READY) {
        schedule();
        if (current->state != TASK_READY)
            __asm__ volatile ("sti; hlt; cli");
    }
    irq_restore(f);
}

void task_exit_code(int code) {
    if (current->pd) {
        /* 열려 있던 파일/파이프를 닫는다. 파이프 반대편이 "끝(EOF)"을 알아채려면 종료 즉시 닫아야 한다.
         * 파일 저장처럼 기다릴 수 있는 작업이 있어서 인터럽트를 켜고 한다(락을 쥐고 있지 않아 안전). */
        __asm__ volatile ("sti");
        for (int i = 0; i < TASK_FD_MAX; i++) {
            if (current->fds[i]) {
                file_put(current->fds[i]);
                current->fds[i] = 0;
            }
        }
    }
    irq_save();
    current->exit_code = code;
    current->state = TASK_ZOMBIE;            /* 스택/주소 공간은 아직 쓰는 중이라 나중에 회수 */
    for (;;) {
        schedule();
        __asm__ volatile ("sti; hlt; cli");
    }
}

void task_exit(void) {
    task_exit_code(0);
}

int task_kill(int id) {
    int rc = -1;
    uint32_t f = irq_save();
    struct task *t = &boot_task;
    do {
        if (t->id == id && t != &boot_task && t != current && t->state != TASK_ZOMBIE) {
            if (t->pd) {
                /* 사용자 프로세스는 커널 안에서 락을 쥐고 있을 수 있으므로 즉시 죽이지 않고
                 * 요청만 남긴다. 사용자 모드로 돌아가기 직전(또는 대기 루프)에 스스로 끝난다. */
                t->killed = 1;
                if (t->state == TASK_SLEEPING || t->state == TASK_BLOCKED)
                    t->state = TASK_READY;
            } else {
                t->state = TASK_ZOMBIE;
            }
            rc = 0;
            break;
        }
        t = t->next;
    } while (t != &boot_task);
    irq_restore(f);
    return rc;
}

void task_set_foreground(const int *ids, int n) {
    uint32_t f = irq_save();
    fg_n = 0;
    for (int i = 0; i < n && i < 8; i++)
        fg_ids[fg_n++] = ids[i];
    irq_restore(f);
}

int task_interrupt_foreground(void) {
    int hit = 0;
    uint32_t f = irq_save();
    for (int k = 0; k < fg_n; k++) {
        struct task *t = &boot_task;
        do {
            if (t->id == fg_ids[k] && t->pd && t->state != TASK_ZOMBIE) {
                t->killed = 1;
                if (t->state == TASK_SLEEPING || t->state == TASK_BLOCKED)
                    t->state = TASK_READY;
                hit = 1;
                break;
            }
            t = t->next;
        } while (t != &boot_task);
    }
    irq_restore(f);
    return hit;
}

/* 파이프처럼 "조건이 될 때까지" 기다릴 때 쓴다. 호출 전에 인터럽트가 꺼져 있어야
 * "조건 검사 -> 잠들기" 사이에 깨우는 신호를 놓치지 않는다. */
void task_wait_on(void *chan) {
    current->wait_chan = chan;
    current->state = TASK_BLOCKED;
    while (current->state != TASK_READY) {
        schedule();
        if (current->state != TASK_READY)
            __asm__ volatile ("sti; hlt; cli");   /* 아무도 못 돌 때만 (방어 코드) */
    }
}

void task_wakeup(void *chan) {
    uint32_t f = irq_save();
    struct task *t = &boot_task;
    do {
        if (t->state == TASK_BLOCKED && t->wait_chan == chan)
            t->state = TASK_READY;
        t = t->next;
    } while (t != &boot_task);
    irq_restore(f);
}

int task_wait(int id, int *code) {
    for (;;) {
        uint32_t f = irq_save();
        struct task *t = &boot_task;
        struct task *found = 0;
        do {
            if (t->id == id && t != &boot_task) {
                found = t;
                break;
            }
            t = t->next;
        } while (t != &boot_task);
        if (!found) {
            irq_restore(f);
            return -1;
        }
        found->waited = 1;                   /* 코드를 읽기 전에 회수되지 않게 */
        if (found->state == TASK_ZOMBIE) {
            *code = found->exit_code;
            found->waited = 0;
            irq_restore(f);
            return 0;
        }
        irq_restore(f);
        task_sleep(10);
    }
}

void task_reap(void) {
    for (;;) {
        struct task *victim = 0;
        uint32_t f = irq_save();
        struct task *p = &boot_task;
        for (;;) {
            struct task *n = p->next;
            if (n == &boot_task)
                break;
            if (n->state == TASK_ZOMBIE && n != current && !n->waited) {
                p->next = n->next;
                victim = n;
                break;
            }
            p = n;
        }
        irq_restore(f);
        if (!victim)
            return;
        if (victim->pd)
            vm_destroy_space(victim->pd);    /* 사용자 페이지, 페이지 테이블, 디렉터리 반납 */
        kfree(victim->stack);
        kfree(victim);
    }
}

int task_cwd_used(uint16_t ino) {
    int used = 0;
    uint32_t f = irq_save();
    struct task *t = &boot_task;
    do {
        if (t->state != TASK_ZOMBIE && t->cwd == ino)
            used = 1;
        t = t->next;
    } while (t != &boot_task);
    irq_restore(f);
    return used;
}

int task_count(void) {
    int n = 0;
    uint32_t f = irq_save();
    struct task *t = &boot_task;
    do {
        if (t->state != TASK_ZOMBIE)
            n++;
        t = t->next;
    } while (t != &boot_task);
    irq_restore(f);
    return n;
}

int task_list(struct task_info *out, int max) {
    int n = 0;
    uint32_t f = irq_save();
    struct task *t = &boot_task;
    do {
        if (n < max) {
            out[n].id = t->id;
            set_name(out[n].name, t->name);
            out[n].state = t->state;
            out[n].running = (t == current);
            out[n].user = t->pd != 0;
            out[n].mem_kb = t->pd ? vm_count_user_pages(t->pd) * (PAGE_SIZE / 1024) : 0;
            out[n].work = t->work;
            n++;
        }
        t = t->next;
    } while (t != &boot_task);
    irq_restore(f);
    return n;
}
