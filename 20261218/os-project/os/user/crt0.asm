; crt0.asm - 모든 사용자 프로그램의 맨 앞
; 파일 맨 앞 12바이트가 헤더(커널 로더가 읽는다), 그다음이 _start.
; 커널이 만들어 준 스택: [esp]=argc, [esp+4]=argv[0], ...

[bits 32]
extern main
extern exit
extern __bss_end

global _start

section .header
    dd 0x47525055             ; 'UPRG'
    dd _start                 ; 시작 주소
    dd __bss_end              ; 이 프로그램이 쓰는 메모리의 끝 (.bss 포함)

section .text.entry
_start:
    mov eax, [esp]            ; argc
    lea ebx, [esp + 4]        ; argv
    push ebx
    push eax
    call main                 ; main(argc, argv)
    push eax
    call exit                 ; main 이 return 하면 그 값으로 종료
.hang:
    jmp .hang

section .note.GNU-stack noalloc noexec nowrite progbits
