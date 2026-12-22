#ifndef TASK_H
#define TASK_H
#include <stdint.h>

struct file;                         /* file.h */
#define TASK_FD_MAX 8

enum task_state { TASK_READY, TASK_SLEEPING, TASK_ZOMBIE, TASK_BLOCKED };

struct task {
    uint32_t esp;                    /* 반드시 첫 필드: 저장된 커널 스택 위치 */
    int id;
    enum task_state state;
    char name[16];
    void *stack;                     /* kmalloc 한 커널 스택 (부팅 태스크는 NULL) */
    uint32_t kstack_top;             /* 그 스택의 맨 위: 사용자 모드에서 인터럽트가 오면 CPU 가 여기를 쓴다 */
    void (*entry)(void *);
    void *arg;
    uint32_t wake_tick;
    volatile uint64_t work;

    /* 사용자 프로세스 전용 (pd == 0 이면 순수 커널 스레드) */
    uint32_t pd;                     /* 페이지 디렉터리 물리 주소 */
    uint32_t user_entry;
    uint32_t user_esp;
    int exit_code;
    volatile int killed;             /* 종료 요청 (Ctrl+C, kill). 사용자 모드로 돌아가기 직전에 처리 */
    int waited;                      /* 누군가 exit code 를 기다리는 중이면 회수하지 않는다 */
    void *wait_chan;                 /* BLOCKED 일 때 기다리는 대상 (파이프 등) */
    uint16_t cwd;                    /* 작업 디렉터리 inode (루트=1). 자식은 부모 것을 물려받는다 */
    struct file *fds[TASK_FD_MAX];   /* 파일 디스크립터 표: 0=입력 1=출력 2=에러 */

    struct task *next;
};

struct task_info {                   /* ps 용 복사본 */
    int id;
    char name[16];
    int state;
    int running;
    int user;
    uint32_t mem_kb;
    uint64_t work;
};

void task_init(void);
int  task_create(const char *name, void (*entry)(void *), void *arg);
int  task_create_user(const char *name, uint32_t pd, uint32_t entry, uint32_t esp,
                      struct file *in, struct file *out);   /* in/out 이 NULL 이면 키보드/화면 */
void task_yield(void);
void task_sleep(uint32_t ms);
void task_exit(void);
void task_exit_code(int code) __attribute__((noreturn));
int  task_kill(int id);
int  task_wait(int id, int *code);   /* 끝날 때까지 기다린다. 0=성공, -1=없는 id */
void task_reap(void);
void task_tick(void);
void task_wait_on(void *chan);       /* 인터럽트를 끈 채 호출: chan 이 깨워줄 때까지 잠든다 */
void task_wakeup(void *chan);        /* chan 을 기다리는 태스크를 전부 깨운다 */
void task_set_foreground(const int *ids, int n);   /* Ctrl+C 가 향할 프로세스들 (파이프라인 전체) */
int  task_interrupt_foreground(void);   /* Ctrl+C: 전면 프로세스에 종료 요청, 있었으면 1 */
int  task_killed(void);                 /* 현재 태스크에 종료 요청이 와 있나 */
struct task *task_current(void);
int  task_count(void);
int  task_cwd_used(uint16_t ino);    /* 누군가 ino 디렉터리를 작업 디렉터리로 쓰고 있나 */
int  task_list(struct task_info *out, int max);
#endif
