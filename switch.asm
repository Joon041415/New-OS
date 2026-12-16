; switch.asm - 태스크 전환
; void switch_context(uint32_t *old_esp, uint32_t new_esp)
;   현재 태스크의 callee-saved 레지스터를 현재 스택에 저장하고, esp 를 *old_esp 에 기록한 뒤
;   new_esp 스택으로 갈아타서 레지스터를 복원하고 ret 한다.
;   (eax/ecx/edx 는 C 규약상 호출자가 이미 처리하므로 저장 불필요)

[bits 32]
section .text

global switch_context
switch_context:
    mov eax, [esp + 4]        ; &old->esp
    mov edx, [esp + 8]        ; new->esp
    push ebp
    push ebx
    push esi
    push edi
    mov [eax], esp            ; 지금 스택 위치 저장
    mov esp, edx              ; 새 태스크의 스택으로 교체
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret                       ; 새 태스크가 마지막으로 멈췄던 곳(또는 시작점)으로

section .note.GNU-stack noalloc noexec nowrite progbits
