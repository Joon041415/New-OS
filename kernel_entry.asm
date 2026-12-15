; kernel_entry.asm - 커널 맨 앞에 놓이는 진입점
; 역할: .bss 0으로 초기화 -> C의 kmain() 호출

[bits 32]
section .text.entry

global _start
extern kmain
extern __bss_start
extern __bss_end

_start:
    cld
    mov edi, __bss_start      ; objcopy -O binary 는 .bss를 파일에 넣지 않으므로
    mov ecx, __bss_end        ; 직접 0으로 채워줘야 한다
    sub ecx, edi
    xor eax, eax
    rep stosb

    call kmain
.hang:
    cli
    hlt
    jmp .hang

section .note.GNU-stack noalloc noexec nowrite progbits
