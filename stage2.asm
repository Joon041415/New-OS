; stage2.asm - 2단계 로더
; 역할: 커널을 디스크에서 0x10000으로 읽기 -> A20 -> GDT -> 보호모드 -> 커널 호출

[org 0x7e00]
[bits 16]

%ifndef KERNEL_SECTORS
%define KERNEL_SECTORS 32     ; Makefile에서 -D 로 덮어씀
%endif

KERNEL_LBA  equ 5             ; 디스크 배치: LBA 0=boot, 1~4=stage2, 5~=kernel
KERNEL_SEG  equ 0x1000        ; 0x1000:0000 = 선형 주소 0x10000
KERNEL_ADDR equ 0x10000

stage2_start:
    mov [boot_drive], dl      ; 1단계가 넘겨준 부팅 드라이브 번호
    mov si, msg_stage2
    call print16

    ; 커널 읽기: INT 13h 확장 읽기 (LBA 방식, DAP 구조체 사용)
    mov si, dap
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc disk_error

    ; A20 활성화 (Fast A20 gate, 포트 0x92. 비트 0은 리셋이라 건드리지 않음)
    in al, 0x92
    or al, 2
    and al, 0xFE
    out 0x92, al

    cli
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1                 ; CR0.PE = 1
    mov cr0, eax
    jmp CODE_SEG:pm_start     ; far jump로 CS 교체

disk_error:
    mov si, msg_err
    call print16
.hang:
    hlt
    jmp .hang

print16:
    lodsb
    or al, al
    jz .done
    mov ah, 0x0e
    int 0x10
    jmp print16
.done:
    ret

boot_drive db 0
msg_stage2 db "[2] Stage2 OK. Loading kernel...", 13, 10, 0
msg_err    db "Kernel read error!", 13, 10, 0

; Disk Address Packet (INT 13h AH=42h 입력)
align 4
dap:
    db 0x10                   ; 구조체 크기
    db 0
    dw KERNEL_SECTORS         ; 읽을 섹터 수
    dw 0x0000                 ; 목적지 오프셋
    dw KERNEL_SEG             ; 목적지 세그먼트
    dq KERNEL_LBA             ; 시작 LBA

; ---------------- GDT ----------------
gdt_start:
    dq 0
gdt_code:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10011010b
    db 11001111b
    db 0x00
gdt_data:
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
    mov esp, 0x90000

    mov eax, KERNEL_ADDR
    call eax                  ; 커널 진입 (kernel_entry.asm의 _start)
.halt:
    cli
    hlt
    jmp .halt

times 2048-($-$$) db 0        ; 4섹터(2048바이트)로 패딩
