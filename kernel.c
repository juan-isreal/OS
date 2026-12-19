#include <stddef.h>
#include <stdint.h>

#include "fs/fs.h"
#include "shell/shell.h"
#include "ui/fb.h"

#define VGA_COLS 80
#define VGA_ROWS 25
#define VGA_ATTR 0x07

#define COM1     0x3F8
#define KBD_DATA 0x60
#define KBD_STAT 0x64

#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002U
#define MULTIBOOT_INFO_FRAMEBUFFER (1U << 12)

typedef struct __attribute__((packed)) {
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length;
    uint32_t mmap_addr;
    uint32_t drives_length;
    uint32_t drives_addr;
    uint32_t config_table;
    uint32_t boot_loader_name;
    uint32_t apm_table;
    uint32_t vbe_control_info;
    uint32_t vbe_mode_info;
    uint16_t vbe_mode;
    uint16_t vbe_interface_seg;
    uint16_t vbe_interface_off;
    uint16_t vbe_interface_len;
    uint64_t framebuffer_addr;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t  framebuffer_bpp;
    uint8_t  framebuffer_type;
} multiboot_info_t;

static volatile uint16_t *const VGA_MEM = (volatile uint16_t *)0xB8000;

static int vga_row = 0;
static int vga_col = 0;

static int shift_held = 0;
static int caps_lock = 0;
static int e0_prefix = 0;

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static void vga_sync_cursor(void) {
    uint16_t pos = (uint16_t)(vga_row * VGA_COLS + vga_col);
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)((pos >> 8) & 0xFF));
}

static void vga_scroll(void) {
    for (int r = 1; r < VGA_ROWS; r++) {
        for (int c = 0; c < VGA_COLS; c++) {
            VGA_MEM[(r - 1) * VGA_COLS + c] = VGA_MEM[r * VGA_COLS + c];
        }
    }
    uint16_t blank = ((uint16_t)VGA_ATTR << 8) | ' ';
    for (int c = 0; c < VGA_COLS; c++) {
        VGA_MEM[(VGA_ROWS - 1) * VGA_COLS + c] = blank;
    }
    vga_row = VGA_ROWS - 1;
    vga_col = 0;
}

void vga_clear(void) {
    uint16_t blank = ((uint16_t)VGA_ATTR << 8) | ' ';
    for (int i = 0; i < VGA_ROWS * VGA_COLS; i++) {
        VGA_MEM[i] = blank;
    }
    vga_row = 0;
    vga_col = 0;
    vga_sync_cursor();
}

static void serial_putc(char c) {
    while ((inb(COM1 + 5) & 0x20) == 0) {
        __asm__ volatile ("pause");
    }
    outb(COM1, (uint8_t)c);
}

void kputc(char c) {
    if (c == '\n') {
        serial_putc('\r');
        serial_putc('\n');
        vga_col = 0;
        vga_row++;
        if (vga_row >= VGA_ROWS) vga_scroll();
        vga_sync_cursor();
        return;
    }
    if (c == '\r') {
        vga_col = 0;
        vga_sync_cursor();
        return;
    }
    if (c == '\b') {
        if (vga_col > 0) {
            vga_col--;
        } else if (vga_row > 0) {
            vga_row--;
            vga_col = VGA_COLS - 1;
        }
        VGA_MEM[vga_row * VGA_COLS + vga_col] = ((uint16_t)VGA_ATTR << 8) | ' ';
        vga_sync_cursor();
        return;
    }
    if (c == '\t') {
        int next = (vga_col + 4) & ~3;
        while (vga_col < next && vga_col < VGA_COLS) {
            VGA_MEM[vga_row * VGA_COLS + vga_col] = ((uint16_t)VGA_ATTR << 8) | ' ';
            vga_col++;
        }
        if (vga_col >= VGA_COLS) {
            vga_col = 0;
            vga_row++;
            if (vga_row >= VGA_ROWS) vga_scroll();
        }
        vga_sync_cursor();
        return;
    }

    serial_putc(c);
    VGA_MEM[vga_row * VGA_COLS + vga_col] = ((uint16_t)VGA_ATTR << 8) | (uint8_t)c;
    vga_col++;
    if (vga_col >= VGA_COLS) {
        vga_col = 0;
        vga_row++;
        if (vga_row >= VGA_ROWS) vga_scroll();
    }
    vga_sync_cursor();
}

void kputs(const char *s) {
    if (!s) return;
    while (*s) kputc(*s++);
}

static int serial_has_data(void) {
    return (inb(COM1 + 5) & 0x01) != 0;
}

static int kbd_has_scancode(void) {
    uint8_t st = inb(KBD_STAT);
    return (st & 0x01) != 0 && (st & 0x20) == 0;
}

static char apply_caps_shift(char c, int shifted, int caps) {
    if (c >= 'a' && c <= 'z') {
        if (shifted ^ caps) return (char)(c - 'a' + 'A');
        return c;
    }
    if (c >= 'A' && c <= 'Z') {
        if (!(shifted ^ caps)) return (char)(c - 'A' + 'a');
        return c;
    }
    return c;
}

static char scancode_to_ascii(uint8_t sc, int shifted, int caps) {
    static const char normal[128] = {
        0, 27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
        'q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,
        'a','s','d','f','g','h','j','k','l',';','\'','`', 0,'\\',
        'z','x','c','v','b','n','m',',','.','/', 0, '*', 0, ' '
    };
    static const char shifted_map[128] = {
        0, 27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
        'Q','W','E','R','T','Y','U','I','O','P','{','}','\n', 0,
        'A','S','D','F','G','H','J','K','L',':','"','~', 0,'|',
        'Z','X','C','V','B','N','M','<','>','?', 0, '*', 0, ' '
    };

    if (sc >= 128) return 0;
    char c = shifted ? shifted_map[sc] : normal[sc];
    return apply_caps_shift(c, shifted, caps);
}

int try_getc(char *out) {
    if (kbd_has_scancode()) {
        uint8_t sc = inb(KBD_DATA);

        if (sc == 0xE0) {
            e0_prefix = 1;
            return 0;
        }
        if (e0_prefix) {
            e0_prefix = 0;
            if (sc == 0x36) shift_held = 1;
            else if (sc == 0xB6) shift_held = 0;
            return 0;
        }

        if (sc == 0x2A || sc == 0x36) {
            shift_held = 1;
            return 0;
        }
        if (sc == 0xAA || sc == 0xB6) {
            shift_held = 0;
            return 0;
        }
        if (sc == 0x3A) {
            caps_lock = !caps_lock;
            return 0;
        }
        if (sc & 0x80) {
            return 0;
        }

        char c = scancode_to_ascii(sc, shift_held, caps_lock);
        if (c) {
            *out = c;
            return 1;
        }
        return 0;
    }

    if (serial_has_data()) {
        char c = (char)inb(COM1);
        *out = apply_caps_shift(c, shift_held, caps_lock);
        return 1;
    }
    return 0;
}

static void init_multiboot_fb(uint32_t magic, uint32_t mbi_addr) {
    if (magic != MULTIBOOT_BOOTLOADER_MAGIC || mbi_addr == 0) return;
    const multiboot_info_t *mbi = (const multiboot_info_t *)(uintptr_t)mbi_addr;
    if ((mbi->flags & MULTIBOOT_INFO_FRAMEBUFFER) == 0) return;
    if (mbi->framebuffer_addr == 0 || mbi->framebuffer_addr > 0xFFFFFFFFULL) return;

    fb_info_t fb = {
        .addr = (volatile uint32_t *)(uintptr_t)mbi->framebuffer_addr,
        .pitch = mbi->framebuffer_pitch,
        .width = mbi->framebuffer_width,
        .height = mbi->framebuffer_height,
        .bpp = mbi->framebuffer_bpp
    };
    fb_init(&fb);
}

void kernel_main(uint32_t magic, uint32_t mbi_addr) {
    vga_clear();
    init_multiboot_fb(magic, mbi_addr);
    fs_init();
    shell_run();
}