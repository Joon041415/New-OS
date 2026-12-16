/* 커널 스레드 + 라운드로빈 선점형 스케줄러.
 *
 * - 태스크마다 자기 커널 스택을 가진다. 전환은 switch_context()가 esp 를 바꾸는 것뿐.
 * - 타이머 틱마다 schedule()이 다음 READY 태스크로 넘긴다 (선점).
 * - 태스크는 원형 연결 리스트. 태스크 0(shell)은 항상 READY 라서 idle 태스크가 필요 없다.
 * - schedule()은 반드시 인터럽트가 꺼진 상태에서 호출한다. */
#include "task.h"
#include "heap.h"
#include "string.h"
#include "timer.h"
#include "irq.h"

#define STACK_SIZE 8192

extern void switch_context(uint32_t *old_esp, uint32_t new_esp);

static struct task boot_task;
static struct task *current;
static int next_id = 1;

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
    set_name(boot_task.name, "shell");
    current = &boot_task;
}

struct task *task_current(void) {
    return current;
}

static void schedule(void) {
    uint32_t now = timer_ticks();

    /* 잠든 태스크 중 시간이 된 것을 깨운다 */
    struct task *t = current;
    do {
        if (t->state == TASK_SLEEPING && (int32_t)(now - t->wake_tick) >= 0)
            t->state = TASK_READY;
        t = t->next;
    } while (t != current);

    /* current 다음부터 한 바퀴 돌며 READY 태스크 찾기 */
    struct task *next = current->next;
    while (next->state != TASK_READY && next != current)
        next = next->next;

    if (next == current || next->state != TASK_READY)
        return;                              /* 바꿀 상대가 없으면 계속 실행 */

    struct task *prev = current;
    current = next;
    switch_context(&prev->esp, next->esp);   /* 돌아왔다 = 다시 내 차례 */
}

void task_tick(void) {
    schedule();
}

/* 새 태스크가 처음 실행될 때 switch_context 의 ret 이 도착하는 곳 */
static void task_trampoline(void) {
    __asm__ volatile ("sti");                /* 타이머 핸들러 안에서 넘어왔다면 IF=0 이다 */
    current->entry(current->arg);
    task_exit();
}

int task_create(const char *name, void (*entry)(void *), void *arg) {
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
    t->state = TASK_READY;

    /* 첫 전환 때 switch_context 가 pop 하고 ret 할 값들을 미리 만들어 둔다.
     * 높은 주소부터: [가짜 반환주소][trampoline 주소][ebp ebx esi edi] */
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
            __asm__ volatile ("sti; hlt; cli");   /* 아무도 못 돌 때만 (방어 코드) */
    }
    irq_restore(f);
}

void task_exit(void) {
    irq_save();
    current->state = TASK_ZOMBIE;            /* 스택은 아직 쓰는 중이라 나중에 회수 */
    for (;;) {
        schedule();
        __asm__ volatile ("sti; hlt; cli");
    }
}

int task_kill(int id) {
    int rc = -1;
    uint32_t f = irq_save();
    struct task *t = &boot_task;
    do {
        if (t->id == id && t != &boot_task && t != current && t->state != TASK_ZOMBIE) {
            t->state = TASK_ZOMBIE;
            rc = 0;
            break;
        }
        t = t->next;
    } while (t != &boot_task);
    irq_restore(f);
    return rc;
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
            if (n->state == TASK_ZOMBIE && n != current) {
                p->next = n->next;           /* 리스트에서 분리 */
                victim = n;
                break;
            }
            p = n;
        }
        irq_restore(f);
        if (!victim)
            return;
        kfree(victim->stack);
        kfree(victim);
    }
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
            out[n].work = t->work;
            n++;
        }
        t = t->next;
    } while (t != &boot_task);
    irq_restore(f);
    return n;
}
