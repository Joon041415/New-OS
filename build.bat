@echo off
nasm -f bin boot.asm -o boot.bin || exit /b 1
nasm -f bin stage2.asm -o stage2.bin || exit /b 1
copy /b boot.bin+stage2.bin os.img >nul
qemu-system-i386 -drive format=raw,file=os.img
