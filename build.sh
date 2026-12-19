#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT_DIR/build}"
ISO_NAME="${ISO_NAME:-kgui-os.iso}"
ISO_PATH="$BUILD_DIR/$ISO_NAME"
ISO_ROOT="$BUILD_DIR/iso_root"

CC="${CC:-i686-elf-gcc}"
CFLAGS=(
    -m32
    -ffreestanding
    -fno-pie
    -fno-stack-protector
    -Wall
    -Wextra
    -O2
    -I"$ROOT_DIR/include"
    -I"$ROOT_DIR"
    -I"$ROOT_DIR/fs"
    -I"$ROOT_DIR/pkg"
    -I"$ROOT_DIR/shell"
)

if ! command -v "$CC" >/dev/null 2>&1; then
    echo "error: $CC not found in PATH" >&2
    exit 1
fi

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR/obj" "$ISO_ROOT/boot/grub"

C_SRCS=()
for f in \
    "$ROOT_DIR/kernel.c" \
    "$ROOT_DIR/fs/fs.c" \
    "$ROOT_DIR/pkg/pkg.c" \
    "$ROOT_DIR/shell/shell.c" \
    "$ROOT_DIR/ui/curses.c" \
    "$ROOT_DIR/ui/mouse.c" \
    "$ROOT_DIR/ui/fb.c" \
    "$ROOT_DIR/ui/desktop_gui.c"
do
    if [ -f "$f" ]; then
        C_SRCS+=("$f")
    fi
done

ASM_SRCS=()
if [ -f "$ROOT_DIR/boot.s" ]; then
    ASM_SRCS+=("$ROOT_DIR/boot.s")
fi

while IFS= read -r -d '' f; do
    case "$f" in
        "$ROOT_DIR/boot.s"|"$ROOT_DIR/build/"*|"$ROOT_DIR/archive/"*) continue ;;
        *) ASM_SRCS+=("$f") ;;
    esac
done < <(find "$ROOT_DIR" -maxdepth 3 \( -name '*.S' -o -name '*.s' \) -print0 2>/dev/null || true)

OBJS=()
for src in "${ASM_SRCS[@]}"; do
    rel="${src#"$ROOT_DIR"/}"
    obj="$BUILD_DIR/obj/${rel//\//_}.o"
    "$CC" "${CFLAGS[@]}" -c "$src" -o "$obj"
    OBJS+=("$obj")
done

for src in "${C_SRCS[@]}"; do
    rel="${src#"$ROOT_DIR"/}"
    obj="$BUILD_DIR/obj/${rel//\//_}.o"
    "$CC" "${CFLAGS[@]}" -c "$src" -o "$obj"
    OBJS+=("$obj")
done

LINKER_SCRIPT="${LINKER_SCRIPT:-$ROOT_DIR/linker.ld}"
KERNEL_ELF="$ISO_ROOT/boot/kernel.elf"

if [ -f "$LINKER_SCRIPT" ]; then
    "$CC" -m32 -ffreestanding -fno-pie -nostdlib -T "$LINKER_SCRIPT" "${OBJS[@]}" -o "$KERNEL_ELF" -lgcc
else
    "$CC" -m32 -ffreestanding -fno-pie -nostdlib "${OBJS[@]}" -o "$KERNEL_ELF" -lgcc
fi

cat > "$ISO_ROOT/boot/grub/grub.cfg" <<'EOF'
set timeout=0
set default=0

menuentry "kgui OS" {
    multiboot /boot/kernel.elf
    boot
}
EOF

if command -v grub-mkrescue >/dev/null 2>&1; then
    grub-mkrescue -o "$ISO_PATH" "$ISO_ROOT"
elif command -v i686-elf-grub-mkrescue >/dev/null 2>&1; then
    i686-elf-grub-mkrescue -o "$ISO_PATH" "$ISO_ROOT"
else
    echo "error: grub-mkrescue not found (install xorriso + grub)" >&2
    exit 1
fi

echo "Built ISO: $ISO_PATH"
echo "Run with QEMU:"
echo "  qemu-system-i386 -cdrom \"$ISO_PATH\" -vga std -m 256M -serial stdio"