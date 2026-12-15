; boot.asm - 1단계: 부트섹터 (512바이트)
; 역할: 디스크의 2번 섹터부터 2단계 로더를 메모리 0x7E00에 읽어오고 점프

[org 0x7c00]
[bits 16]

STAGE2_ADDR    equ 0x7e00
STAGE2_SECTORS equ 2          ; stage2.asm 크기(1024바이트) = 2섹터

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7c00
    sti

    mov [boot_drive], dl      ; BIOS가 넘겨준 부팅 드라이브 번호 저장

    mov si, msg_load
    call print

    mov di, 3                 ; 디스크 읽기 재시도 횟수
.retry:
    mov bx, STAGE2_ADDR       ; ES:BX = 읽어올 목적지
    mov ah, 0x02              ; INT 13h: 섹터 읽기
    mov al, STAGE2_SECTORS
    mov ch, 0                 ; 실린더 0
    mov cl, 2                 ; 섹터 2 (섹터 번호는 1부터 시작)
    mov dh, 0                 ; 헤드 0
    mov dl, [boot_drive]
    int 0x13
    jnc .ok
    xor ah, ah                ; 실패 시 디스크 리셋 후 재시도
    mov dl, [boot_drive]
    int 0x13
    dec di
    jnz .retry
    mov si, msg_err
    call print
.hang:
    hlt
    jmp .hang

.ok:
    mov dl, [boot_drive]
    jmp 0x0000:STAGE2_ADDR    ; 2단계 로더로 점프

; SI가 가리키는 문자열 출력 (0으로 끝남)
print:
    lodsb
    or al, al
    jz .done
    mov ah, 0x0e
    int 0x10
    jmp print
.done:
    ret

boot_drive db 0
msg_load   db "[1] Loading stage2...", 13, 10, 0
msg_err    db "Disk read error!", 13, 10, 0

times 510-($-$$) db 0
dw 0xAA55
