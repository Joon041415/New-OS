#ifndef EXEC_H
#define EXEC_H

#define PROC_ENOEXEC (-20)       /* 실행 파일 형식이 아님 */
#define PROC_ENOMEM  (-21)

/* 파일 name 을 읽어 새 프로세스를 만든다. 성공하면 pid(>=0), 실패하면 음수. argv[0] 은 프로그램 이름. */
struct file;
/* in/out: 표준 입력/출력으로 쓸 객체(NULL 이면 키보드/화면). 파이프나 파일을 연결할 때 사용. */
int proc_spawn(const char *name, int argc, char **argv, struct file *in, struct file *out);
const char *proc_strerror(int err);
#endif
