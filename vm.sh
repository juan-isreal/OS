#!/usr/bin/env bash
set -euo pipefail

AS="i686-elf-as"
CC="i686-elf-gcc"
LD="i686-elf-ld"
CFLAGS="-ffreestanding -fno-builtin -fno-stack-protector -Wall -Wextra -I."

rm -rf build
mkdir -p build

echo "[1/11] assembling boot.s..."
"$AS" boot.s -o build/boot.o

echo "[2/11] compiling kernel.c..."
"$CC" $CFLAGS -c kernel.c -o build/kernel.o

echo "[3/11] compiling shell/shell.c..."
"$CC" $CFLAGS -c shell/shell.c -o build/shell.o

echo "[4/11] compiling fs/fs.c..."
"$CC" $CFLAGS -c fs/fs.c -o build/fs.o

echo "[5/11] compiling ui/curses.c..."
"$CC" $CFLAGS -c ui/curses.c -o build/curses.o

echo "[6/11] compiling ui/fb.c..."
"$CC" $CFLAGS -c ui/fb.c -o build/fb.o

echo "[7/11] compiling ui/mouse.c..."
"$CC" $CFLAGS -c ui/mouse.c -o build/mouse.o

echo "[8/11] compiling ui/desktop.c..."
"$CC" $CFLAGS -c ui/desktop.c -o build/desktop.o

echo "[9/11] compiling ui/desktop_gui.c..."
"$CC" $CFLAGS -c ui/desktop_gui.c -o build/desktop_gui.o

echo "[10/11] compiling pkg/pkg.c..."
"$CC" $CFLAGS -c pkg/pkg.c -o build/pkg.o

echo "[11/11] linking build/kernel.elf..."
"$LD" -T linker.ld -o build/kernel.elf \
  build/boot.o \
  build/kernel.o \
  build/shell.o \
  build/fs.o \
  build/curses.o \
  build/fb.o \
  build/mouse.o \
  build/desktop.o \
  build/desktop_gui.o \
  build/pkg.o

echo "[run] starting qemu-system-i386..."
qemu-system-i386 -kernel build/kernel.elf -serial stdio -vga std