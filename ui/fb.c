#include "ui/fb.h"

#define VBE_DISPI_IOPORT_INDEX 0x01CEU
#define VBE_DISPI_IOPORT_DATA  0x01CFU

#define VBE_DISPI_INDEX_ID          0U
#define VBE_DISPI_INDEX_XRES        1U
#define VBE_DISPI_INDEX_YRES        2U
#define VBE_DISPI_INDEX_BPP         3U
#define VBE_DISPI_INDEX_ENABLE      4U
#define VBE_DISPI_INDEX_BANK        5U
#define VBE_DISPI_INDEX_VIRT_WIDTH  6U
#define VBE_DISPI_INDEX_VIRT_HEIGHT 7U
#define VBE_DISPI_INDEX_X_OFFSET    8U
#define VBE_DISPI_INDEX_Y_OFFSET    9U

#define VBE_DISPI_DISABLED     0x00U
#define VBE_DISPI_ENABLED      0x01U
#define VBE_DISPI_LFB_ENABLED  0x40U

/* Keep max resolution within your kernel's static BSS budget. */
#define FB_MAX_W 2048
#define FB_MAX_H 1330

volatile uint32_t *g_fb_lfb = 0;
uint32_t g_fb_w = 0;
uint32_t g_fb_h = 0;
uint32_t g_fb_pitch_px = 0;
int g_fb_ready = 0;

static uint32_t g_fb_back[FB_MAX_W * FB_MAX_H] __attribute__((aligned(16)));

static inline void outw(uint16_t port, uint16_t val) {
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint16_t inw(uint16_t port) {
    uint16_t ret;
    __asm__ volatile ("inw %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outl(uint16_t port, uint32_t val) {
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint32_t inl(uint16_t port) {
    uint32_t ret;
    __asm__ volatile ("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static void bga_write(uint16_t index, uint16_t value) {
    outw(VBE_DISPI_IOPORT_INDEX, index);
    outw(VBE_DISPI_IOPORT_DATA, value);
}

static uint16_t bga_read(uint16_t index) {
    outw(VBE_DISPI_IOPORT_INDEX, index);
    return inw(VBE_DISPI_IOPORT_DATA);
}

static uint32_t pci_cfg_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    uint32_t addr = (1U << 31)
        | ((uint32_t)bus << 16)
        | ((uint32_t)slot << 11)
        | ((uint32_t)func << 8)
        | (offset & 0xFCU);
    outl(0xCF8U, addr);
    return inl(0xCFCU);
}

static uint32_t bga_find_lfb(void) {
    for (uint8_t slot = 0; slot < 32; slot++) {
        uint32_t id = pci_cfg_read32(0, slot, 0, 0x00);
        if ((id & 0xFFFFU) == 0x1234U && (id >> 16) == 0x1111U) {
            uint32_t bar0 = pci_cfg_read32(0, slot, 0, 0x10);
            if ((bar0 & 0x1U) == 0) {
                return bar0 & ~0xFU;
            }
        }
    }
    return 0;
}

static uint32_t *back_ptr(void) {
    if (g_fb_w == 0 || g_fb_h == 0) return 0;
    if ((size_t)g_fb_w * (size_t)g_fb_h > sizeof(g_fb_back) / sizeof(g_fb_back[0])) {
        return 0;
    }
    return g_fb_back;
}

/* Minimal 8x8 ASCII table covering printable characters used by the UI. */
static const uint8_t FONT8X8[128][8] = {
    [' '] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    ['-'] = { 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00 },
    ['.'] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00 },
    ['/'] = { 0x00, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x00, 0x00 },
    ['0'] = { 0x3C, 0x66, 0x6E, 0x76, 0x66, 0x66, 0x3C, 0x00 },
    ['1'] = { 0x18, 0x38, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00 },
    ['2'] = { 0x3C, 0x66, 0x06, 0x1C, 0x30, 0x60, 0x7E, 0x00 },
    ['3'] = { 0x7E, 0x0C, 0x18, 0x1C, 0x06, 0x66, 0x3C, 0x00 },
    ['4'] = { 0x0C, 0x1C, 0x3C, 0x6C, 0x7E, 0x0C, 0x0C, 0x00 },
    ['5'] = { 0x7E, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00 },
    ['6'] = { 0x3C, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x3C, 0x00 },
    ['7'] = { 0x7E, 0x66, 0x0C, 0x18, 0x18, 0x18, 0x18, 0x00 },
    ['8'] = { 0x3C, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00 },
    ['9'] = { 0x3C, 0x66, 0x66, 0x3E, 0x06, 0x0C, 0x38, 0x00 },
    [':'] = { 0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00 },
    ['>'] = { 0x00, 0x60, 0x30, 0x18, 0x30, 0x60, 0x00, 0x00 },
    ['?'] = { 0x3C, 0x66, 0x06, 0x1C, 0x18, 0x00, 0x18, 0x00 },
    ['A'] = { 0x18, 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x00 },
    ['B'] = { 0x7C, 0x66, 0x66, 0x7C, 0x66, 0x66, 0x7C, 0x00 },
    ['C'] = { 0x3C, 0x66, 0x60, 0x60, 0x60, 0x66, 0x3C, 0x00 },
    ['D'] = { 0x78, 0x6C, 0x66, 0x66, 0x66, 0x6C, 0x78, 0x00 },
    ['E'] = { 0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x7E, 0x00 },
    ['F'] = { 0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x00 },
    ['G'] = { 0x3C, 0x66, 0x60, 0x6E, 0x66, 0x66, 0x3E, 0x00 },
    ['H'] = { 0x66, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00 },
    ['I'] = { 0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00 },
    ['K'] = { 0x66, 0x6C, 0x78, 0x70, 0x78, 0x6C, 0x66, 0x00 },
    ['L'] = { 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x7E, 0x00 },
    ['M'] = { 0x63, 0x77, 0x7F, 0x6B, 0x63, 0x63, 0x63, 0x00 },
    ['N'] = { 0x66, 0x76, 0x7E, 0x7E, 0x6E, 0x66, 0x66, 0x00 },
    ['O'] = { 0x3C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00 },
    ['P'] = { 0x7C, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x00 },
    ['Q'] = { 0x3C, 0x66, 0x66, 0x66, 0x6A, 0x6C, 0x36, 0x00 },
    ['R'] = { 0x7C, 0x66, 0x66, 0x7C, 0x6C, 0x66, 0x66, 0x00 },
    ['S'] = { 0x3E, 0x60, 0x60, 0x3C, 0x06, 0x06, 0x7C, 0x00 },
    ['T'] = { 0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00 },
    ['U'] = { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00 },
    ['V'] = { 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x00 },
    ['W'] = { 0x63, 0x63, 0x63, 0x6B, 0x7F, 0x77, 0x63, 0x00 },
    ['X'] = { 0x66, 0x66, 0x3C, 0x18, 0x3C, 0x66, 0x66, 0x00 },
    ['Y'] = { 0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x00 },
    ['Z'] = { 0x7E, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00 },
    ['a'] = { 0x00, 0x00, 0x3C, 0x06, 0x3E, 0x66, 0x3E, 0x00 },
    ['b'] = { 0x60, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x7C, 0x00 },
    ['c'] = { 0x00, 0x00, 0x3C, 0x66, 0x60, 0x66, 0x3C, 0x00 },
    ['d'] = { 0x06, 0x06, 0x3E, 0x66, 0x66, 0x66, 0x3E, 0x00 },
    ['e'] = { 0x00, 0x00, 0x3C, 0x66, 0x7E, 0x60, 0x3C, 0x00 },
    ['f'] = { 0x1C, 0x30, 0x7C, 0x30, 0x30, 0x30, 0x30, 0x00 },
    ['g'] = { 0x00, 0x00, 0x3E, 0x66, 0x66, 0x3E, 0x06, 0x3C },
    ['h'] = { 0x60, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x66, 0x00 },
    ['i'] = { 0x18, 0x00, 0x38, 0x18, 0x18, 0x18, 0x3C, 0x00 },
    ['k'] = { 0x60, 0x60, 0x66, 0x6C, 0x78, 0x6C, 0x66, 0x00 },
    ['l'] = { 0x38, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00 },
    ['m'] = { 0x00, 0x00, 0x76, 0x7F, 0x6B, 0x6B, 0x63, 0x00 },
    ['n'] = { 0x00, 0x00, 0x7C, 0x66, 0x66, 0x66, 0x66, 0x00 },
    ['o'] = { 0x00, 0x00, 0x3C, 0x66, 0x66, 0x66, 0x3C, 0x00 },
    ['p'] = { 0x00, 0x00, 0x7C, 0x66, 0x66, 0x7C, 0x60, 0x60 },
    ['r'] = { 0x00, 0x00, 0x76, 0x6C, 0x60, 0x60, 0x60, 0x00 },
    ['s'] = { 0x00, 0x00, 0x3E, 0x60, 0x3C, 0x06, 0x7C, 0x00 },
    ['t'] = { 0x18, 0x18, 0x7E, 0x18, 0x18, 0x18, 0x0E, 0x00 },
    ['u'] = { 0x00, 0x00, 0x66, 0x66, 0x66, 0x66, 0x3E, 0x00 },
    ['v'] = { 0x00, 0x00, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x00 },
    ['w'] = { 0x00, 0x00, 0x63, 0x6B, 0x6B, 0x7F, 0x36, 0x00 },
    ['x'] = { 0x00, 0x00, 0x66, 0x3C, 0x18, 0x3C, 0x66, 0x00 },
    ['y'] = { 0x00, 0x00, 0x66, 0x66, 0x66, 0x3E, 0x06, 0x3C },
    ['z'] = { 0x00, 0x00, 0x7E, 0x0C, 0x18, 0x30, 0x7E, 0x00 }
};

const uint8_t (*fb_font8x8_table(void))[8] {
    return FONT8X8;
}

void fb_init(const fb_info_t *info) {
    if (!info || !info->addr || info->width == 0 || info->height == 0) {
        g_fb_ready = 0;
        return;
    }
    g_fb_lfb = info->addr;
    g_fb_w = info->width;
    g_fb_h = info->height;
    g_fb_pitch_px = (info->pitch >= info->width * 4U)
        ? (info->pitch / 4U)
        : info->width;
    g_fb_ready = 1;
}

int fb_ready(void) {
    return g_fb_ready;
}

int fb_init_bga(uint16_t width, uint16_t height, uint16_t bpp) {
    if (width == 0 || height == 0 || bpp != 32) return 0;
    if ((size_t)width * (size_t)height > sizeof(g_fb_back) / sizeof(g_fb_back[0])) {
        return 0;
    }

    uint16_t id = bga_read(VBE_DISPI_INDEX_ID);
    if (id < 0xB0C0U || id > 0xB0CFU) return 0;

    if (!g_fb_lfb) {
        uint32_t lfb = bga_find_lfb();
        if (!lfb) return 0;
        g_fb_lfb = (volatile uint32_t *)(uintptr_t)lfb;
    }

    bga_write(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED);
    bga_write(VBE_DISPI_INDEX_XRES, width);
    bga_write(VBE_DISPI_INDEX_YRES, height);
    bga_write(VBE_DISPI_INDEX_BPP, bpp);
    bga_write(VBE_DISPI_INDEX_VIRT_WIDTH, width);
    bga_write(VBE_DISPI_INDEX_VIRT_HEIGHT, height);
    bga_write(VBE_DISPI_INDEX_X_OFFSET, 0);
    bga_write(VBE_DISPI_INDEX_Y_OFFSET, 0);
    bga_write(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_ENABLED | VBE_DISPI_LFB_ENABLED);

    g_fb_w = width;
    g_fb_h = height;
    g_fb_pitch_px = width;
    g_fb_ready = 1;
    return 1;
}

uint32_t fb_width(void) {
    return g_fb_w;
}

uint32_t fb_height(void) {
    return g_fb_h;
}

uint32_t *fb_backbuffer(void) {
    return back_ptr();
}

int fb_stride_pixels(void) {
    if (g_fb_pitch_px > 0) return (int)g_fb_pitch_px;
    return (int)g_fb_w;
}

void fb_put_pixel(int x, int y, uint32_t color) {
    uint32_t *back = back_ptr();
    int stride = fb_stride_pixels();
    if (!back || stride <= 0) return;
    if (x < 0 || y < 0 || x >= (int)g_fb_w || y >= (int)g_fb_h) return;
    back[(size_t)y * (size_t)stride + (size_t)x] = color;
}

void fb_fill_rect(int x, int y, int w, int h, uint32_t color) {
    uint32_t *back = back_ptr();
    int stride = fb_stride_pixels();
    if (!back || stride <= 0 || w <= 0 || h <= 0) return;

    int sw = (int)g_fb_w;
    int sh = (int)g_fb_h;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > sw) w = sw - x;
    if (y + h > sh) h = sh - y;
    if (w <= 0 || h <= 0) return;

    for (int row = y; row < y + h; row++) {
        uint32_t *dst = back + (size_t)row * (size_t)stride + (size_t)x;
        for (int col = 0; col < w; col++) dst[col] = color;
    }
}

void fb_draw_rect(int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    fb_fill_rect(x, y, w, 1, color);
    fb_fill_rect(x, y + h - 1, w, 1, color);
    fb_fill_rect(x, y, 1, h, color);
    fb_fill_rect(x + w - 1, y, 1, h, color);
}

void fb_draw_text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int scale) {
    if (!s) return;
    if (scale < 1) scale = 1;
    int cx = x;
    for (int i = 0; s[i]; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch >= 128) ch = '?';
        const uint8_t *glyph = FONT8X8[ch];
        for (int row = 0; row < 8; row++) {
            uint8_t bits = glyph[row];
            for (int col = 0; col < 8; col++) {
                uint32_t color = (bits & (uint8_t)(0x80U >> col)) ? fg : bg;
                fb_fill_rect(cx + col * scale, y + row * scale, scale, scale, color);
            }
        }
        cx += 8 * scale;
    }
}

void fb_present_rect(int x, int y, int w, int h) {
    uint32_t *src = back_ptr();
    if (!src || !g_fb_lfb || !g_fb_ready) return;

    int sw = (int)g_fb_w;
    int sh = (int)g_fb_h;
    int stride = fb_stride_pixels();
    if (stride <= 0) return;

    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > sw) w = sw - x;
    if (y + h > sh) h = sh - y;
    if (w <= 0 || h <= 0) return;

    for (int row = y; row < y + h; row++) {
        size_t off = (size_t)row * (size_t)stride + (size_t)x;
        volatile uint32_t *dst = g_fb_lfb + off;
        const uint32_t *s = src + off;
        for (int col = 0; col < w; col++) {
            dst[col] = s[col];
        }
    }
}

void fb_present(void) {
    fb_present_rect(0, 0, (int)g_fb_w, (int)g_fb_h);
}