
> [!**IMPORTANT WARNING: this may break hearts, but this is a vibecoded project.**]

# myos (`kgui`)

A 32-bit x86 (`i686-elf`) hobby operating system with a framebuffer-backed desktop environment (`kgui`), modular subsystems (`fs`, `pkg`, `shell`), and Multiboot ISO packaging.

## Project Layout

```text
myos/
├── boot.s                  # Multiboot entry stub
├── kernel.c                # Kernel entry point (kernel_main)
├── linker.ld               # Cross-linker script
├── build.sh                # Cross-compile, link, and ISO build script
├── vm.sh                   # VM launch helper
├── include/
│   └── ui/
│       ├── curses.h
│       ├── desktop.h
│       ├── fb.h
│       ├── kgui.h
│       └── mouse.h
├── fs/
│   ├── fs.c
│   └── fs.h
├── pkg/
│   ├── pkg.c
│   └── pkg.h
├── shell/
│   ├── shell.c
│   └── shell.h
├── ui/
│   ├── curses.c
│   ├── desktop_gui.c       # Active kgui desktop loop
│   ├── fb.c                # BGA/VBE + PCI BAR0 framebuffer & dirty-rect blit
│   └── mouse.c
└── archive/
    └── desktop_legacy.c    # Archived legacy desktop implementation
