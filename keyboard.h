#ifndef KEYBOARD_H
#define KEYBOARD_H
void keyboard_init(void);
char keyboard_getc(void);       /* 키가 눌릴 때까지 잠들어 기다린 뒤 문자 1개 반환 */
#endif
