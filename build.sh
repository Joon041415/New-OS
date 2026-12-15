#!/bin/sh
set -e
nasm -f bin boot.asm -o boot.bin
nasm -f bin stage2.asm -o stage2.bin
cat boot.bin stage2.bin > os.img
qemu-system-i386 -drive format=raw,file=os.img
