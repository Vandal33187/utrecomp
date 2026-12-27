#!/bin/bash
# Needs clang and lld with MIPS support, zip, and RecompModTool (ninja -C build/app RecompModTool)
set -e
cd "$(dirname "$(readlink -f "$0")")"
mkdir -p build
clang -target mips -mips2 -mabi=32 -O2 -G0 -mno-abicalls -mno-odd-spreg -mno-check-zero-division -fomit-frame-pointer \
    -fno-builtin -ffreestanding -Wall -c mod.c -o build/mod.o
ld.lld -nostdlib -T mod.ld --emit-relocs --unresolved-symbols=ignore-all -e 0 --no-nmagic build/mod.o -o build/mod.elf
../../build/app/RecompModTool mod.toml build
