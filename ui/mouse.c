#include "ui/mouse.h"

#define PS2_DATA 0x60
#define PS2_STAT 0x64
#define PS2_CMD  0x64

static mouse_state_t g_mouse = {
    .x = 400,
    .y = 300,
    .buttons = 0,
    .prev_buttons = 0,
    .ready = 0
};

static int g_max_w = 800;
static int g_max_h = 600;

static uint8_t g_packet[3];
static int g_packet_idx = 0;

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static int ps2_wait_write(void) {
    for (int i = 0; i < 100000; i++) {
        if ((inb(PS2_STAT) & 0x02U) == 0) return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int ps2_wait_read(void) {
    for (int i = 0; i < 100000; i++) {
        if ((inb(PS2_STAT) & 0x01U) != 0) return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static void ps2_write_cmd(uint8_t cmd) {
    if (!ps2_wait_write()) return;
    outb(PS2_CMD, cmd);
}

static void ps2_write_data(uint8_t data) {
    if (!ps2_wait_write()) return;
    outb(PS2_DATA, data);
}

static int ps2_mouse_write(uint8_t val) {
    ps2_write_cmd(0xD4);
    ps2_write_data(val);
    if (!ps2_wait_read()) return 0;
    return inb(PS2_DATA) == 0xFAU;
}

static void clamp_cursor(void) {
    if (g_mouse.x < 0) g_mouse.x = 0;
    if (g_mouse.y < 0) g_mouse.y = 0;
    if (g_mouse.x >= g_max_w) g_mouse.x = g_max_w - 1;
    if (g_mouse.y >= g_max_h) g_mouse.y = g_max_h - 1;
}

void mouse_set_bounds(int screen_w, int screen_h) {
    if (screen_w > 0) g_max_w = screen_w;
    if (screen_h > 0) g_max_h = screen_h;
    clamp_cursor();
}

void mouse_init(int screen_w, int screen_h) {
    mouse_set_bounds(screen_w, screen_h);
    g_mouse.x = g_max_w / 2;
    g_mouse.y = g_max_h / 2;
    g_mouse.buttons = 0;
    g_mouse.prev_buttons = 0;
    g_packet_idx = 0;

    /* Enable auxiliary PS/2 port */
    ps2_write_cmd(0xA8);

    /* Read controller config byte, enable aux clock (clear bit 5), keep IRQ polling safe */
    ps2_write_cmd(0x20);
    if (!ps2_wait_read()) {
        g_mouse.ready = 0;
        return;
    }
    uint8_t status = inb(PS2_DATA);
    status &= (uint8_t)~0x20U;
    status |= 0x02U;
    ps2_write_cmd(0x60);
    ps2_write_data(status);

    /* Set defaults and enable packet streaming */
    if (!ps2_mouse_write(0xF6)) {
        g_mouse.ready = 0;
        return;
    }
    if (!ps2_mouse_write(0xF4)) {
        g_mouse.ready = 0;
        return;
    }

    g_mouse.ready = 1;
}

void mouse_poll(void) {
    g_mouse.prev_buttons = g_mouse.buttons;

    for (int budget = 0; budget < 64; budget++) {
        uint8_t st = inb(PS2_STAT);
        if ((st & 0x01U) == 0) break;
        if ((st & 0x20U) == 0) break; /* wait for aux (mouse) byte */

        uint8_t data = inb(PS2_DATA);

        if (g_packet_idx == 0 && (data & 0x08U) == 0) {
            /* Resync if bit 3 (always-1 packet header) is not set */
            continue;
        }

        g_packet[g_packet_idx++] = data;
        if (g_packet_idx < 3) continue;
        g_packet_idx = 0;

        uint8_t flags = g_packet[0];
        if ((flags & 0xC0U) != 0) {
            /* Discard overflowed packets */
            continue;
        }

        int32_t dx = (int32_t)g_packet[1];
        int32_t dy = (int32_t)g_packet[2];
        if (flags & 0x10U) dx |= ~0xFF;
        if (flags & 0x20U) dy |= ~0xFF;

        g_mouse.x += dx;
        g_mouse.y -= dy; /* PS/2 +Y is up; framebuffer +Y is down */
        g_mouse.buttons = flags & 0x07U;
        clamp_cursor();
    }
}

void mouse_get_state(mouse_state_t *out) {
    if (!out) return;
    *out = g_mouse;
}