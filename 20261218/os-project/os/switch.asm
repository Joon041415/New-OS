; switch.asm - 태스크 전환, 사용자 모드 진입

[bits 32]
section .text

; void switch_context(uint32_t *old_esp, uint32_t new_esp)
;   현재 태스크의 callee-saved 레지스터를 현재 스택에 저장하고, esp 를 *old_esp 에 기록한 뒤
;   new_esp 스택으로 갈아타서 레지스터를 복원하고 ret 한다.
global switch_context
switch_context:
    mov eax, [esp + 4]        ; &old->esp
    mov edx, [esp + 8]        ; new->esp
    push ebp
    push ebx
    push esi
    push edi
    mov [eax], esp
    mov esp, edx
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

; void enter_user(uint32_t eip, uint32_t esp)
;   ring 3 으로 점프한다. iret 은 스택에서 (eip, cs, eflags, esp, ss)를 꺼내 쓰므로
;   그 5개를 직접 쌓아 두고 iret 하면 권한이 낮아지면서 사용자 코드가 시작된다.
global enter_user
enter_user:
    mov eax, [esp + 4]        ; 사용자 eip
    mov ecx, [esp + 8]        ; 사용자 esp
    mov dx, 0x23              ; 사용자 데이터 세그먼트
    mov ds, dx
    mov es, dx
    mov fs, dx
    mov gs, dx
    push dword 0x23           ; ss
    push ecx                  ; esp
    push dword 0x202          ; eflags: IF=1 (타이머 인터럽트 허용), IOPL=0 (포트 접근 금지)
    push dword 0x1B           ; cs (ring 3)
    push eax                  ; eip
    iret

section .note.GNU-stack noalloc noexec nowrite progbits
