CC = gcc
LD = ld
CFLAGS = -m32 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
         -O2 -Wall -Wextra -nostdlib
# 커널 영역 크기 (섹터 수, 1섹터=512B)
KERNEL_SECTORS = 32

all: os.img

boot.bin: boot.asm
	nasm -f bin boot.asm -o $@

stage2.bin: stage2.asm
	nasm -f bin -DKERNEL_SECTORS=$(KERNEL_SECTORS) stage2.asm -o $@

kernel_entry.o: kernel_entry.asm
	nasm -f elf32 $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

kernel.elf: kernel_entry.o kernel.o vga.o linker.ld
	$(LD) -m elf_i386 -T linker.ld -o $@ kernel_entry.o kernel.o vga.o

kernel.bin: kernel.elf
	objcopy -O binary $< $@
	@size=$$(stat -c%s $@); max=$$(($(KERNEL_SECTORS)*512)); \
	if [ $$size -gt $$max ]; then \
	  echo "커널이 너무 큼: $$size > $$max (KERNEL_SECTORS를 늘리세요)"; exit 1; fi; \
	truncate -s $$max $@

os.img: boot.bin stage2.bin kernel.bin
	cat boot.bin stage2.bin kernel.bin > $@

run: os.img
	qemu-system-i386 -drive format=raw,file=os.img

clean:
	rm -f *.bin *.o *.elf os.img

.PHONY: all run clean
