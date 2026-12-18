CC = gcc
LD = ld
CFLAGS = -m32 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
         -fno-tree-loop-distribute-patterns \
         -O2 -Wall -Wextra -nostdlib
# 커널 영역 크기 (섹터 수, 1섹터=512B). INT 13h 한 번에 읽을 수 있는 한계(127) 안쪽
KERNEL_SECTORS = 120

OBJS = kernel_entry.o interrupt.o idt.o pic.o isr.o keyboard.o vga.o \
       string.o memmap.o pmm.o heap.o switch.o task.o timer.o ata.o blk.o fs.o \
       gdt.o vm.o file.o syscall.o exec.o shell.o kernel.o

# ---- 사용자 프로그램 (user/*.c) ----
APPS = hello args count wc cp guess crash iso echo cat ls grep head upper seq sort
APP_BINS = $(addprefix user/,$(addsuffix .bin,$(APPS)))
UCFLAGS = -m32 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
          -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables \
          -O2 -Wall -Wextra -nostdlib -I.

all: os.img apps

boot.bin: boot.asm
	nasm -f bin boot.asm -o $@

stage2.bin: stage2.asm
	nasm -f bin -DKERNEL_SECTORS=$(KERNEL_SECTORS) stage2.asm -o $@

%.o: %.asm
	nasm -f elf32 $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

kernel.elf: $(OBJS) linker.ld
	$(LD) -m elf_i386 -T linker.ld -o $@ $(OBJS)

kernel.bin: kernel.elf
	objcopy -O binary $< $@
	@size=$$(stat -c%s $@); max=$$(($(KERNEL_SECTORS)*512)); \
	if [ $$size -gt $$max ]; then \
	  echo "커널이 너무 큼: $$size > $$max (KERNEL_SECTORS를 늘리세요)"; exit 1; fi; \
	truncate -s $$max $@

os.img: boot.bin stage2.bin kernel.bin
	cat boot.bin stage2.bin kernel.bin > $@

# ---- 사용자 프로그램 빌드 ----
user/%.o: user/%.c ulib.h abi.h
	$(CC) $(UCFLAGS) -c $< -o $@

user/%.elf: user/crt0.o user/ulib.o user/%.o user/user.ld
	$(LD) -m elf_i386 -T user/user.ld -o $@ user/crt0.o user/ulib.o user/$*.o

user/%.bin: user/%.elf
	objcopy -O binary $< $@

apps: $(APP_BINS)

# ---- 데이터 디스크 ----
# 데이터 디스크(4MB): 파일이 저장되는 두 번째 디스크. 재빌드해도 유지된다.
data.img:
	truncate -s 4M $@

# 호스트에서 data.img 의 파일시스템에 프로그램을 넣는다 (비어 있으면 자동 포맷)
install: data.img apps
	@for f in $(APP_BINS); do python3 sfs.py data.img add $$f $$(basename $$f .bin); done

# 프로그램이 설치된 데이터 디스크를 붙여서 실행 (primary master = OS, primary slave = 데이터)
run: os.img install
	qemu-system-i386 -drive format=raw,file=os.img,index=0 -drive format=raw,file=data.img,index=1

# 데이터 디스크 없이 실행 (RAM 디스크, 프로그램 없음, 재부팅하면 파일 사라짐)
run-ram: os.img
	qemu-system-i386 -drive format=raw,file=os.img

clean:
	rm -f *.bin *.o *.elf os.img user/*.o user/*.elf user/*.bin

# data.img(저장한 파일)까지 지운다
distclean: clean
	rm -f data.img

.PHONY: all apps install run run-ram clean distclean
