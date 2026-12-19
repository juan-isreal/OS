#ifndef UI_FB_H
#define UI_FB_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    volatile uint32_t *addr;
    uint32_t pitch;   /* bytes per scanline */
    uint32_t width;
    uint32_t height;
    uint32_t bpp;
} fb_info_t;

void fb_init(const fb_info_t *info);
int fb_ready(void);
int fb_init_bga(uint16_t width, uint16_t height, uint16_t bpp);
uint32_t fb_width(void);
uint32_t fb_height(void);

uint32_t *fb_backbuffer(void);
int fb_stride_pixels(void);

void fb_put_pixel(int x, int y, uint32_t color);
void fb_fill_rect(int x, int y, int w, int h, uint32_t color);
void fb_draw_rect(int x, int y, int w, int h, uint32_t color);
void fb_draw_text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int scale);

void fb_present(void);
void fb_present_rect(int x, int y, int w, int h);

#endif