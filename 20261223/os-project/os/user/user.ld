/* 사용자 프로그램 링커 스크립트: 모든 프로그램이 같은 가상 주소 0x40000000 에서 시작한다.
 * (프로세스마다 주소 공간이 따로라서 겹쳐도 문제없다) */
ENTRY(_start)
SECTIONS
{
    . = 0x40000000;
    .header : { KEEP(*(.header)) }
    .text   : { KEEP(*(.text.entry)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data   : { *(.data*) }
    .bss    : { *(COMMON) *(.bss*) . = ALIGN(16); __bss_end = .; }
    /DISCARD/ : { *(.note*) *(.comment*) *(.eh_frame*) }
}
