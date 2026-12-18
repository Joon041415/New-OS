#ifndef PIC_H
#define PIC_H
void pic_init(void);            /* IRQ를 벡터 32~47로 재배치, 전부 마스크 */
void pic_unmask(int irq);
void pic_mask(int irq);
void pic_eoi(int irq);          /* 인터럽트 처리 끝 신호 */
#endif
