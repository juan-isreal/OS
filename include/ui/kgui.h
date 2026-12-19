#ifndef KGUI_H
#define KGUI_H

#include <stdint.h>

#define KGUI_CLIP_STACK_MAX 8

typedef struct {
    int x;
    int y;
    int w;
    int h;
} kgui_rect_t;

typedef struct {
    int x;
    int y;
    int buttons;
    int prev_buttons;
    int ready;
} kgui_input_t;

typedef struct {
    uint32_t bg;
    uint32_t panel_bg;
    uint32_t panel_border;
    uint32_t win_bg;
    uint32_t win_border_active;
    uint32_t win_border_idle;
    uint32_t title_active;
    uint32_t title_idle;
    uint32_t sidebar_bg;
    uint32_t sidebar_sep;
    uint32_t nav_active_bg;
    uint32_t nav_active_fg;
    uint32_t card_bg;
    uint32_t card_border;
    uint32_t accent;
    uint32_t text_dark;
    uint32_t text_muted;
    uint32_t text_light;
    uint32_t close_bg;
    uint32_t min_bg;
    int radius_win;
    int radius_ctrl;
} kgui_theme_t;

typedef struct {
    uint32_t *back;          /* 32-bit ARGB/XRGB backbuffer */
    int width;
    int height;
    int stride;              /* pixels per row */
    kgui_input_t input;
    kgui_theme_t theme;

    kgui_rect_t clip_stack[KGUI_CLIP_STACK_MAX];
    int clip_depth;

    int dirty_valid;
    kgui_rect_t dirty;

    const uint8_t (*font8x8)[8]; /* optional 128 * 8 bitmap font */
} kgui_ctx_t;

static inline kgui_theme_t kgui_theme_breeze_light(void) {
    kgui_theme_t t = {
        .bg                = 0x002659A8U,
        .panel_bg          = 0x00E7EAEEU,
        .panel_border      = 0x00C4CCD4U,
        .win_bg            = 0x00FCFCFCU,
        .win_border_active = 0x003DAEE9U,
        .win_border_idle   = 0x00B8C2CCU,
        .title_active      = 0x00EFF0F1U,
        .title_idle        = 0x00E3E5E7U,
        .sidebar_bg        = 0x00F5F7F9U,
        .sidebar_sep       = 0x00DCE2E8U,
        .nav_active_bg     = 0x00D8ECFCU,
        .nav_active_fg     = 0x001D6FA5U,
        .card_bg           = 0x00FFFFFFU,
        .card_border       = 0x00DCE2E8U,
        .accent            = 0x003DAEE9U,
        .text_dark         = 0x00232629U,
        .text_muted        = 0x004D555EU,
        .text_light        = 0x00FFFFFFU,
        .close_bg          = 0x00DA4453U,
        .min_bg            = 0x00DCE2E8U,
        .radius_win        = 10,
        .radius_ctrl       = 6
    };
    return t;
}

static inline int kgui_point_in(int px, int py, kgui_rect_t r) {
    return px >= r.x && py >= r.y && px < r.x + r.w && py < r.y + r.h;
}

static inline int kgui_pressed(const kgui_ctx_t *ctx, kgui_rect_t r) {
    const kgui_input_t *in = &ctx->input;
    int down = (in->buttons & 0x01) != 0;
    int was_down = (in->prev_buttons & 0x01) != 0;
    return down && !was_down && kgui_point_in(in->x, in->y, r);
}

static inline void kgui_mark_dirty(kgui_ctx_t *ctx, kgui_rect_t r) {
    if (r.w <= 0 || r.h <= 0) return;
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x + r.w > ctx->width) r.w = ctx->width - r.x;
    if (r.y + r.h > ctx->height) r.h = ctx->height - r.y;
    if (r.w <= 0 || r.h <= 0) return;

    if (!ctx->dirty_valid) {
        ctx->dirty = r;
        ctx->dirty_valid = 1;
        return;
    }
    int x0 = r.x < ctx->dirty.x ? r.x : ctx->dirty.x;
    int y0 = r.y < ctx->dirty.y ? r.y : ctx->dirty.y;
    int x1 = (r.x + r.w) > (ctx->dirty.x + ctx->dirty.w) ? (r.x + r.w) : (ctx->dirty.x + ctx->dirty.w);
    int y1 = (r.y + r.h) > (ctx->dirty.y + ctx->dirty.h) ? (r.y + r.h) : (ctx->dirty.y + ctx->dirty.h);
    ctx->dirty.x = x0;
    ctx->dirty.y = y0;
    ctx->dirty.w = x1 - x0;
    ctx->dirty.h = y1 - y0;
}

static inline kgui_rect_t kgui_current_clip(const kgui_ctx_t *ctx) {
    if (ctx->clip_depth <= 0) {
        kgui_rect_t full = { 0, 0, ctx->width, ctx->height };
        return full;
    }
    return ctx->clip_stack[ctx->clip_depth - 1];
}

static inline void kgui_push_clip(kgui_ctx_t *ctx, kgui_rect_t r) {
    if (ctx->clip_depth >= KGUI_CLIP_STACK_MAX) return;
    kgui_rect_t cur = kgui_current_clip(ctx);
    int x0 = r.x > cur.x ? r.x : cur.x;
    int y0 = r.y > cur.y ? r.y : cur.y;
    int x1 = (r.x + r.w) < (cur.x + cur.w) ? (r.x + r.w) : (cur.x + cur.w);
    int y1 = (r.y + r.h) < (cur.y + cur.h) ? (r.y + r.h) : (cur.y + cur.h);
    kgui_rect_t out = { x0, y0, x1 > x0 ? x1 - x0 : 0, y1 > y0 ? y1 - y0 : 0 };
    ctx->clip_stack[ctx->clip_depth++] = out;
}

static inline void kgui_pop_clip(kgui_ctx_t *ctx) {
    if (ctx->clip_depth > 0) ctx->clip_depth--;
}

static inline void kgui_fill_rect(kgui_ctx_t *ctx, kgui_rect_t r, uint32_t color) {
    if (!ctx->back || r.w <= 0 || r.h <= 0) return;
    kgui_rect_t clip = kgui_current_clip(ctx);
    int x0 = r.x > clip.x ? r.x : clip.x;
    int y0 = r.y > clip.y ? r.y : clip.y;
    int x1 = (r.x + r.w) < (clip.x + clip.w) ? (r.x + r.w) : (clip.x + clip.w);
    int y1 = (r.y + r.h) < (clip.y + clip.h) ? (r.y + r.h) : (clip.y + clip.h);
    if (x1 <= x0 || y1 <= y0) return;

    int span = x1 - x0;
    for (int y = y0; y < y1; y++) {
        uint32_t *row = ctx->back + y * ctx->stride + x0;
        for (int x = 0; x < span; x++) row[x] = color;
    }
    kgui_rect_t d = { x0, y0, span, y1 - y0 };
    kgui_mark_dirty(ctx, d);
}

static inline int kgui_isqrt(int v) {
    int r = 0, bit = 1 << 14;
    while (bit > v) bit >>= 2;
    while (bit != 0) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* Scanline rounded-rect fill (no per-pixel r*r checks) */
static inline void kgui_fill_rrect(kgui_ctx_t *ctx, kgui_rect_t r, int rad, uint32_t color) {
    if (!ctx->back || r.w <= 0 || r.h <= 0) return;
    if (rad * 2 > r.w) rad = r.w / 2;
    if (rad * 2 > r.h) rad = r.h / 2;
    if (rad <= 0) {
        kgui_fill_rect(ctx, r, color);
        return;
    }

    kgui_rect_t clip = kgui_current_clip(ctx);
    int y0 = r.y > clip.y ? r.y : clip.y;
    int y1 = (r.y + r.h) < (clip.y + clip.h) ? (r.y + r.h) : (clip.y + clip.h);
    if (y1 <= y0) return;

    int r2 = rad * rad;
    for (int y = y0; y < y1; y++) {
        int sx0 = r.x;
        int sx1 = r.x + r.w;
        int dy = -1;
        if (y < r.y + rad) dy = (r.y + rad - 1) - y;
        else if (y >= r.y + r.h - rad) dy = y - (r.y + r.h - rad);

        if (dy >= 0) {
            int dx = kgui_isqrt(r2 - dy * dy);
            int inset = rad - dx;
            sx0 += inset;
            sx1 -= inset;
        }

        if (sx0 < clip.x) sx0 = clip.x;
        if (sx1 > clip.x + clip.w) sx1 = clip.x + clip.w;
        if (sx1 > sx0) {
            uint32_t *row = ctx->back + y * ctx->stride;
            for (int x = sx0; x < sx1; x++) row[x] = color;
        }
    }
    kgui_mark_dirty(ctx, r);
}

static inline void kgui_stroke_rrect(kgui_ctx_t *ctx, kgui_rect_t r, int rad, uint32_t color) {
    if (!ctx->back || r.w < 2 || r.h < 2) return;
    if (rad <= 0) {
        kgui_rect_t top = { r.x, r.y, r.w, 1 };
        kgui_rect_t bot = { r.x, r.y + r.h - 1, r.w, 1 };
        kgui_rect_t lft = { r.x, r.y, 1, r.h };
        kgui_rect_t rgt = { r.x + r.w - 1, r.y, 1, r.h };
        kgui_fill_rect(ctx, top, color);
        kgui_fill_rect(ctx, bot, color);
        kgui_fill_rect(ctx, lft, color);
        kgui_fill_rect(ctx, rgt, color);
        return;
    }
    if (rad * 2 > r.w) rad = r.w / 2;
    if (rad * 2 > r.h) rad = r.h / 2;

    kgui_rect_t top = { r.x + rad, r.y, r.w - 2 * rad, 1 };
    kgui_rect_t bot = { r.x + rad, r.y + r.h - 1, r.w - 2 * rad, 1 };
    kgui_rect_t lft = { r.x, r.y + rad, 1, r.h - 2 * rad };
    kgui_rect_t rgt = { r.x + r.w - 1, r.y + rad, 1, r.h - 2 * rad };
    kgui_fill_rect(ctx, top, color);
    kgui_fill_rect(ctx, bot, color);
    kgui_fill_rect(ctx, lft, color);
    kgui_fill_rect(ctx, rgt, color);

    int r2 = rad * rad;
    int inner2 = (rad - 1) * (rad - 1);
    kgui_rect_t clip = kgui_current_clip(ctx);
    for (int dy = 0; dy < rad; dy++) {
        int py = rad - dy;
        for (int dx = 0; dx < rad; dx++) {
            int px = rad - dx;
            int d2 = px * px + py * py;
            if (d2 <= r2 && d2 >= inner2) {
                int pts[4][2] = {
                    { r.x + dx, r.y + dy },
                    { r.x + r.w - 1 - dx, r.y + dy },
                    { r.x + dx, r.y + r.h - 1 - dy },
                    { r.x + r.w - 1 - dx, r.y + r.h - 1 - dy }
                };
                for (int k = 0; k < 4; k++) {
                    int x = pts[k][0], y = pts[k][1];
                    if (x >= clip.x && y >= clip.y && x < clip.x + clip.w && y < clip.y + clip.h) {
                        ctx->back[y * ctx->stride + x] = color;
                    }
                }
            }
        }
    }
    kgui_mark_dirty(ctx, r);
}

static inline void kgui_icon16(kgui_ctx_t *ctx, int x, int y, const uint16_t rows[16], uint32_t color) {
    if (!ctx->back || !rows) return;
    kgui_rect_t clip = kgui_current_clip(ctx);
    for (int py = 0; py < 16; py++) {
        int sy = y + py;
        if (sy < clip.y || sy >= clip.y + clip.h) continue;
        uint16_t bits = rows[py];
        if (!bits) continue;
        for (int px = 0; px < 16; px++) {
            if (bits & (uint16_t)(0x8000U >> px)) {
                int sx = x + px;
                if (sx >= clip.x && sx < clip.x + clip.w) {
                    ctx->back[sy * ctx->stride + sx] = color;
                }
            }
        }
    }
    kgui_rect_t d = { x, y, 16, 16 };
    kgui_mark_dirty(ctx, d);
}

static inline void kgui_text(kgui_ctx_t *ctx, int x, int y, const char *s, uint32_t fg) {
    if (!ctx->back || !ctx->font8x8 || !s) return;
    kgui_rect_t clip = kgui_current_clip(ctx);
    int cx = x;
    for (int i = 0; s[i]; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch >= 128) ch = '?';
        const uint8_t *glyph = ctx->font8x8[ch];
        for (int row = 0; row < 8; row++) {
            int sy = y + row;
            if (sy < clip.y || sy >= clip.y + clip.h) continue;
            uint8_t bits = glyph[row];
            for (int col = 0; col < 8; col++) {
                if (bits & (uint8_t)(0x80U >> col)) {
                    int sx = cx + col;
                    if (sx >= clip.x && sx < clip.x + clip.w) {
                        ctx->back[sy * ctx->stride + sx] = fg;
                    }
                }
            }
        }
        cx += 8;
    }
    kgui_rect_t d = { x, y, cx - x, 8 };
    kgui_mark_dirty(ctx, d);
}

static inline void kgui_begin_frame(kgui_ctx_t *ctx, uint32_t *back, int w, int h, int stride,
                                    kgui_input_t input) {
    ctx->back = back;
    ctx->width = w;
    ctx->height = h;
    ctx->stride = stride;
    ctx->input = input;
    ctx->clip_depth = 0;
    ctx->dirty_valid = 0;

    kgui_rect_t full = { 0, 0, w, h };
    kgui_fill_rect(ctx, full, ctx->theme.bg);
    kgui_rect_t band1 = { 0, h / 3, w, h / 3 };
    kgui_rect_t band2 = { 0, (h * 2) / 3, w, h / 3 };
    kgui_fill_rect(ctx, band1, 0x003B7AD1U);
    kgui_fill_rect(ctx, band2, 0x00659AE0U);
}

static inline int kgui_button(kgui_ctx_t *ctx, kgui_rect_t r, const char *label, int active) {
    uint32_t bg = active ? ctx->theme.accent : ctx->theme.card_bg;
    uint32_t fg = active ? ctx->theme.text_light : ctx->theme.text_dark;
    uint32_t br = active ? ctx->theme.nav_active_fg : ctx->theme.card_border;
    kgui_fill_rrect(ctx, r, ctx->theme.radius_ctrl, bg);
    kgui_stroke_rrect(ctx, r, ctx->theme.radius_ctrl, br);
    kgui_text(ctx, r.x + 10, r.y + (r.h - 8) / 2, label, fg);
    return kgui_pressed(ctx, r);
}

/* Returns: 0 = none, 1 = focused, 2 = minimized, 3 = closed, 4 = drag_title */
static inline int kgui_window_frame(kgui_ctx_t *ctx, kgui_rect_t r, int title_h,
                                    const char *title, const uint16_t icon[16],
                                    int focused, kgui_rect_t *out_body) {
    const kgui_theme_t *t = &ctx->theme;
    uint32_t border = focused ? t->win_border_active : t->win_border_idle;
    uint32_t tbg = focused ? t->title_active : t->title_idle;

    kgui_fill_rrect(ctx, r, t->radius_win, t->win_bg);
    kgui_stroke_rrect(ctx, r, t->radius_win, border);

    kgui_rect_t tr = { r.x + 1, r.y + 1, r.w - 2, title_h };
    kgui_fill_rrect(ctx, tr, t->radius_win > 1 ? t->radius_win - 1 : 0, tbg);

    if (icon) kgui_icon16(ctx, r.x + 10, r.y + (title_h - 16) / 2, icon, t->accent);
    kgui_text(ctx, r.x + 32, r.y + (title_h - 8) / 2, title, t->text_dark);

    kgui_rect_t cls_r = { r.x + r.w - 28, r.y + 7, 20, title_h - 14 };
    kgui_rect_t min_r = { r.x + r.w - 52, r.y + 7, 20, title_h - 14 };
    kgui_fill_rrect(ctx, min_r, 4, t->min_bg);
    kgui_text(ctx, min_r.x + 6, min_r.y + (min_r.h - 8) / 2, "-", t->text_dark);
    kgui_fill_rrect(ctx, cls_r, 4, t->close_bg);
    kgui_text(ctx, cls_r.x + 6, cls_r.y + (cls_r.h - 8) / 2, "x", t->text_light);

    if (out_body) {
        kgui_rect_t body = { r.x + 1, r.y + title_h, r.w - 2, r.h - title_h - 1 };
        *out_body = body;
    }

    if (kgui_pressed(ctx, cls_r)) return 3;
    if (kgui_pressed(ctx, min_r)) return 2;

    kgui_rect_t drag_r = { r.x, r.y, r.w - 56, title_h };
    if (kgui_pressed(ctx, drag_r)) return 4;

    kgui_rect_t any = { r.x, r.y, r.w, r.h };
    return kgui_pressed(ctx, any) ? 1 : 0;
}

#endif