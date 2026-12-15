; stage2.asm - 2단계 로더
; 역할: A20 활성화 -> GDT 로드 -> 보호모드(32비트) 전환 -> VGA에 직접 출력

[org 0x7e00]
[bits 16]

stage2_start:
    mov si, msg_stage2
    call print16

    ; A20 활성화 (Fast A20 gate, 포트 0x92)
    ; 비트 0은 시스템 리셋이므로 건드리지 않는다
    in al, 0x92
    or al, 2
    and al, 0xFE
    out 0x92, al

    cli                       ; 보호모드 전환 중에는 인터럽트 금지
    lgdt [gdt_descriptor]     ; GDT 등록

    mov eax, cr0
    or eax, 1                 ; CR0.PE = 1 -> 보호모드 ON
    mov cr0, eax

    jmp CODE_SEG:pm_start     ; far jump: 파이프라인 비우고 CS를 코드 세그먼트로 교체

; 16비트 문자열 출력 (보호모드 진입 전에만 사용 가능)
print16:
    lodsb
    or al, al
    jz .done
    mov ah, 0x0e
    int 0x10
    jmp print16
.done:
    ret

msg_stage2 db "[2] Stage2 OK. Entering protected mode...", 13, 10, 0

; ---------------- GDT ----------------
gdt_start:
    dq 0                      ; 널 디스크립터 (필수)
gdt_code:                     ; 코드 세그먼트: base 0, limit 4GB, 실행/읽기, ring 0
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10011010b
    db 11001111b
    db 0x00
gdt_data:                     ; 데이터 세그먼트: base 0, limit 4GB, 읽기/쓰기, ring 0
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10010010b
    db 11001111b
    db 0x00
gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

CODE_SEG equ gdt_code - gdt_start
DATA_SEG equ gdt_data - gdt_start

; ---------------- 32비트 보호모드 ----------------
[bits 32]
pm_start:
    mov ax, DATA_SEG
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000          ; 스택 설정

    ; 화면 지우기 (VGA 텍스트 버퍼 0xB8000, 한 칸 = 문자 1바이트 + 색 1바이트)
    mov edi, 0xB8000
    mov ecx, 80 * 25
    mov ax, 0x0720            ; 공백, 회색
    rep stosw

    ; 메시지 출력
    mov esi, msg_pm
    mov edi, 0xB8000
    mov ah, 0x0A              ; 연두색
.loop:
    lodsb
    or al, al
    jz .halt
    stosw                     ; AL=문자, AH=색상
    jmp .loop
.halt:
    hlt
    jmp .halt

msg_pm db "Protected mode OK! (32-bit)", 0

times 1024-($-$$) db 0        ; 2섹터(1024바이트)로 패딩
