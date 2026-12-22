; interrupt.asm - 인터럽트 진입 스텁
; CPU 예외(0~31)와 하드웨어 IRQ(32~47)가 발생하면 각 스텁이 호출된다.
; 스텁은 (에러코드, 벡터번호)를 스택에 맞춰 쌓고 isr_common 으로 모인다.
; isr_common 은 레지스터를 저장하고 C의 isr_handler(struct regs*) 를 호출한다.

[bits 32]
section .text

extern isr_handler

%macro ISR_NOERR 1            ; 에러코드를 CPU가 안 넣어주는 예외
isr%1:
    push dword 0              ; 자리 맞추기용 가짜 에러코드
    push dword %1             ; 벡터 번호
    jmp isr_common
%endmacro

%macro ISR_ERR 1              ; 에러코드를 CPU가 이미 넣어준 예외
isr%1:
    push dword %1
    jmp isr_common
%endmacro

%macro IRQ 2                  ; IRQ번호, 벡터번호
irq%1:
    push dword 0
    push dword %2
    jmp isr_common
%endmacro

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR 8
ISR_NOERR 9
ISR_ERR 10
ISR_ERR 11
ISR_ERR 12
ISR_ERR 13
ISR_ERR 14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR 17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR 21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR 29
ISR_ERR 30
ISR_NOERR 31
IRQ 0, 32
IRQ 1, 33
IRQ 2, 34
IRQ 3, 35
IRQ 4, 36
IRQ 5, 37
IRQ 6, 38
IRQ 7, 39
IRQ 8, 40
IRQ 9, 41
IRQ 10, 42
IRQ 11, 43
IRQ 12, 44
IRQ 13, 45
IRQ 14, 46
IRQ 15, 47

global isr128
ISR_NOERR 128                   ; 시스템콜

isr_common:
    pusha                     ; eax,ecx,edx,ebx,esp,ebp,esi,edi 저장
    push ds
    push es
    push fs
    push gs
    cld                       ; C 호출 규약: 방향 플래그는 0이어야 함
    mov ax, 0x10              ; 커널 데이터 세그먼트
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    push esp                  ; 인자: struct regs *
    call isr_handler
    add esp, 4
    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 8                ; 벡터번호 + 에러코드 제거
    iret

; C에서 IDT를 채울 때 쓰는 주소 표 (0~31: 예외, 32~47: IRQ)
section .rodata
global isr_stub_table
isr_stub_table:
    dd isr0, isr1, isr2, isr3, isr4, isr5, isr6, isr7
    dd isr8, isr9, isr10, isr11, isr12, isr13, isr14, isr15
    dd isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
    dd isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31
    dd irq0, irq1, irq2, irq3, irq4, irq5, irq6, irq7
    dd irq8, irq9, irq10, irq11, irq12, irq13, irq14, irq15

section .note.GNU-stack noalloc noexec nowrite progbits
