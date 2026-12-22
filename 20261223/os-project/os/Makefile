CC = gcc
LD = ld
CFLAGS = -m32 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
         -fno-tree-loop-distribute-patterns \
         -O2 -Wall -Wextra -nostdlib
# 커널 영역 크기 (섹터 수, 1섹터=512B). 로더가 64섹터씩 나눠 읽으므로 127 한계와 무관하다.
# 커널이 0x10000 부터 올라가고 .bss(약 140KB)가 그 뒤에 오며 스택은 0x90000 에서 시작하므로 224(112KB) 안팎이 상한이다.
KERNEL_SECTORS = 224

OBJS = kernel_entry.o interrupt.o idt.o pic.o isr.o keyboard.o vga.o \
       string.o memmap.o pmm.o heap.o switch.o task.o timer.o ata.o blk.o fs.o \
       gdt.o vm.o file.o syscall.o exec.o timeutil.o rtc.o clock.o shtime.o shfs.o shell.o kernel.o

# ---- 사용자 프로그램 (user/*.c) ----
APPS = hello args count wc cp guess crash iso echo cat ls grep head upper seq sort \
       mkdir rm mv touch pwd edit date
APP_BINS = $(addprefix user/,$(addsuffix .bin,$(APPS)))
UCFLAGS = -m32 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
          -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables \
          -ffunction-sections -fdata-sections \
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
user/%.o: user/%.c ulib.h abi.h timeutil.h
	$(CC) $(UCFLAGS) -c $< -o $@

# 날짜 계산 코드는 커널과 같은 소스(timeutil.c)를 사용자용으로 한 번 더 컴파일해서 쓴다
user/timeutil.o: timeutil.c timeutil.h
	$(CC) $(UCFLAGS) -c $< -o $@

# --gc-sections: 라이브러리에서 그 프로그램이 안 쓰는 함수는 파일에서 뺀다 (프로그램은 8KB 이하여야 해서)
user/%.elf: user/crt0.o user/ulib.o user/timeutil.o user/%.o user/user.ld
	$(LD) -m elf_i386 --gc-sections -T user/user.ld -o $@ user/crt0.o user/ulib.o user/timeutil.o user/$*.o

user/%.bin: user/%.elf
	objcopy -O binary $< $@

apps: $(APP_BINS)

# ---- 데이터 디스크 ----
# 데이터 디스크(4MB): 파일이 저장되는 두 번째 디스크. 재빌드해도 유지된다.
data.img:
	truncate -s 4M $@

# 호스트에서 data.img 의 파일시스템에 프로그램을 넣는다 (비어 있으면 자동 포맷)
install: data.img apps
	@for f in $(APP_BINS); do python3 sfs.py data.img add $$f /bin/$$(basename $$f .bin); done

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
