#ifndef KEYBOARD_H
#define KEYBOARD_H
void keyboard_init(void);
int  keyboard_getc_user(void);       /* 종료 요청이 오면 -1 */
int  keyboard_try_getc(void);         /* 기다리지 않음, 없으면 -1 */
void keyboard_flush(void);
char keyboard_getc(void);       /* 키가 눌릴 때까지 잠들어 기다린 뒤 문자 1개 반환 */
#endif
