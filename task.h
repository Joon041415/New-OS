#ifndef TASK_H
#define TASK_H
#include <stdint.h>

enum task_state { TASK_READY, TASK_SLEEPING, TASK_ZOMBIE };

struct task {
    uint32_t esp;                    /* 반드시 첫 필드: 저장된 커널 스택 위치 */
    int id;
    enum task_state state;
    char name[16];
    void *stack;                     /* kmalloc 한 스택 (부팅 태스크는 NULL) */
    void (*entry)(void *);
    void *arg;
    uint32_t wake_tick;              /* SLEEPING 일 때 깨어날 틱 */
    volatile uint64_t work;          /* 데모용 작업량 카운터 */
    struct task *next;               /* 원형 연결 리스트 */
};

struct task_info {                   /* ps 용 복사본 */
    int id;
    char name[16];
    int state;
    int running;
    uint64_t work;
};

void task_init(void);                /* 지금 실행 중인 흐름을 태스크 0("shell")으로 등록 */
int  task_create(const char *name, void (*entry)(void *), void *arg);   /* id, 실패 -1 */
void task_yield(void);
void task_sleep(uint32_t ms);
void task_exit(void);
int  task_kill(int id);              /* 0=성공, -1=실패 */
void task_reap(void);                /* 끝난 태스크의 메모리 회수 */
void task_tick(void);                /* 타이머 인터럽트에서 호출 */
struct task *task_current(void);
int  task_count(void);               /* 살아 있는 태스크 수 */
int  task_list(struct task_info *out, int max);
#endif
