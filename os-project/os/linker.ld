/* 커널을 선형 주소 0x10000에 배치. 진입점(.text.entry)이 맨 앞 */
ENTRY(_start)
SECTIONS
{
    . = 0x10000;
    .text   : { *(.text.entry) *(.text*) }
    .rodata : { *(.rodata*) }
    .data   : { *(.data*) }
    __bss_start = .;
    .bss    : { *(COMMON) *(.bss*) }
    __bss_end = .;
}
