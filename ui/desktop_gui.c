#include "ui/desktop.h"
#include "ui/fb.h"
#include "ui/mouse.h"
#include "ui/kgui.h"
#include "fs/fs.h"
#include "pkg/pkg.h"

extern int try_getc(char *out);
extern void kputs(const char *s);
extern void vga_clear(void);

/* Optional 128x8 font table; if absent, falls back to fb_draw_text(). */
__attribute__((weak)) const uint8_t (*fb_font8x8_table(void))[8] { return 0; }

#define PANEL_H 44
#define TITLE_H 32
#define TERM_ROWS 22
#define TERM_LINE_LEN 96

#define WIN_COUNT 5
#define APP_SYSTEM   0
#define APP_FILES    1
#define APP_PKG      2
#define APP_TERMINAL 3
#define APP_DISPLAY  4

typedef struct {
    uint16_t w;
    uint16_t h;
    const char *label;
} display_mode_t;

static const display_mode_t DISPLAY_MODES[] = {
    { 800,  600,  "800x600" },
    { 1024, 768,  "1024x768" },
    { 1280, 800,  "1280x800" },
    { 1920, 1080, "1920x1080" },
    { 2048, 1330, "2048x1330" }
};
#define DISPLAY_MODE_COUNT (int)(sizeof(DISPLAY_MODES) / sizeof(DISPLAY_MODES[0]))

typedef struct {
    int id;
    const char *title;
    const char *panel_label;
    uint32_t accent;
    int x;
    int y;
    int w;
    int h;
    int open;
    int minimized;
    int settings_tab; /* 0=Home, 1=Installed, 2=Display, 3=About */
} gui_win_t;

typedef struct {
    char lines[TERM_ROWS][TERM_LINE_LEN];
    int line_count;
    char input[TERM_LINE_LEN];
    int input_len;
} term_state_t;

static const uint16_t CURSOR_ROWS[16] = {
    0x8000U, 0xC000U, 0xA000U, 0x9000U, 0x8800U, 0x8400U, 0x8200U, 0x8100U,
    0x8080U, 0x8780U, 0x9080U, 0xA880U, 0xC480U, 0x8480U, 0x0480U, 0x0300U
};

static const uint16_t ICON_GEAR_ROWS[16] = {
    0x03C0U, 0x03C0U, 0x33CCU, 0x3FFCU, 0x1FF8U, 0x0E70U, 0xF24FU, 0xF24FU,
    0xF24FU, 0xF24FU, 0x0E70U, 0x1FF8U, 0x3FFCU, 0x33CCU, 0x03C0U, 0x03C0U
};

static const uint16_t ICON_FOLDER_ROWS[16] = {
    0x0000U, 0x7E00U, 0x8180U, 0xBFFFU, 0x8001U, 0x8001U, 0x8001U, 0x8001U,
    0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x7FFEU, 0x0000U
};

static const uint16_t ICON_STORE_ROWS[16] = {
    0x0FF0U, 0x1008U, 0x1008U, 0xFFFFU, 0x8001U, 0x9C71U, 0x9C71U, 0x8001U,
    0x9C71U, 0x9C71U, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x7FFEU, 0x0000U
};

static const uint16_t ICON_TERM_ROWS[16] = {
    0x7FFEU, 0x8001U, 0xA001U, 0x9001U, 0x8801U, 0x84F1U, 0x8801U, 0x9001U,
    0xA001U, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x7FFEU, 0x0000U
};

static const uint16_t ICON_DISPLAY_ROWS[16] = {
    0x7FFEU, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x8001U, 0x8001U,
    0x8001U, 0x8001U, 0x7FFEU, 0x0180U, 0x0180U, 0x0FF0U, 0x0000U, 0x0000U
};

static const uint16_t *app_icon_rows(int id) {
    if (id == APP_FILES) return ICON_FOLDER_ROWS;
    if (id == APP_PKG) return ICON_STORE_ROWS;
    if (id == APP_TERMINAL) return ICON_TERM_ROWS;
    if (id == APP_DISPLAY) return ICON_DISPLAY_ROWS;
    return ICON_GEAR_ROWS;
}

static int str_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static int str_starts_with(const char *s, const char *prefix) {
    while (*prefix) {
        if (*s != *prefix) return 0;
        s++;
        prefix++;
    }
    return 1;
}

static void str_copy(char *dst, int dst_cap, const char *src) {
    if (dst_cap <= 0) return;
    int i = 0;
    while (src[i] && i < dst_cap - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int is_visible_win(const gui_win_t *w) {
    return w->open && !w->minimized;
}

static void draw_label(kgui_ctx_t *ctx, int x, int y, const char *s, uint32_t fg, uint32_t bg) {
    if (ctx->font8x8) {
        kgui_text(ctx, x, y, s, fg);
    } else {
        fb_draw_text(x, y, s, fg, bg, 1);
    }
}

static void draw_cursor_outlined(kgui_ctx_t *ctx, int x, int y) {
    kgui_icon16(ctx, x + 1, y + 1, CURSOR_ROWS, 0x00111827U);
    kgui_icon16(ctx, x, y, CURSOR_ROWS, 0x00FFFFFFU);
}

static void term_push_line(term_state_t *t, const char *s) {
    if (t->line_count < TERM_ROWS) {
        str_copy(t->lines[t->line_count], TERM_LINE_LEN, s);
        t->line_count++;
        return;
    }
    for (int i = 1; i < TERM_ROWS; i++) {
        str_copy(t->lines[i - 1], TERM_LINE_LEN, t->lines[i]);
    }
    str_copy(t->lines[TERM_ROWS - 1], TERM_LINE_LEN, s);
}

static void term_init(term_state_t *t) {
    t->line_count = 0;
    t->input_len = 0;
    t->input[0] = '\0';
    term_push_line(t, "Konsole (RAMFS)");
    term_push_line(t, "Commands: help, clear, pwd, ls, pkg, open <app>, echo <msg>");
}

static void focus_win(gui_win_t *wins, int z_order[WIN_COUNT], int target) {
    wins[target].open = 1;
    wins[target].minimized = 0;
    int next[WIN_COUNT];
    int idx = 0;
    for (int i = 0; i < WIN_COUNT; i++) {
        if (z_order[i] != target) next[idx++] = z_order[i];
    }
    next[WIN_COUNT - 1] = target;
    for (int i = 0; i < WIN_COUNT; i++) z_order[i] = next[i];
}

static void clamp_window(gui_win_t *win, int screen_w, int screen_h) {
    int max_x = screen_w - win->w - 8;
    int max_y = screen_h - PANEL_H - win->h - 8;
    if (max_x < 8) max_x = 8;
    if (max_y < 8) max_y = 8;
    if (win->x < 8) win->x = 8;
    if (win->x > max_x) win->x = max_x;
    if (win->y < 8) win->y = 8;
    if (win->y > max_y) win->y = max_y;
}

static void apply_display_mode(int mode_idx, gui_win_t wins[WIN_COUNT],
                               int *active_mode_idx, const char **status_msg) {
    if (mode_idx < 0 || mode_idx >= DISPLAY_MODE_COUNT) return;
    display_mode_t mode = DISPLAY_MODES[mode_idx];
    if (!fb_init_bga(mode.w, mode.h, 32)) {
        *status_msg = "BGA rejected mode (VRAM)";
        return;
    }
    int sw = (int)fb_width();
    int sh = (int)fb_height();
    mouse_set_bounds(sw, sh);
    for (int i = 0; i < WIN_COUNT; i++) clamp_window(&wins[i], sw, sh);
    *active_mode_idx = mode_idx;
    *status_msg = (sw == mode.w && sh == mode.h) ? "Applied resolution" : "Clamped to BGA max";
}

static void term_exec(term_state_t *t, gui_win_t *wins, int z_order[WIN_COUNT]) {
    char prompt_line[TERM_LINE_LEN];
    prompt_line[0] = '>';
    prompt_line[1] = ' ';
    str_copy(prompt_line + 2, TERM_LINE_LEN - 2, t->input);
    term_push_line(t, prompt_line);

    const char *cmd = t->input;
    while (*cmd == ' ') cmd++;

    if (cmd[0] == '\0') {
    } else if (str_eq(cmd, "help")) {
        term_push_line(t, "help clear pwd ls pkg open <sys|files|pkg|disp|term> echo <msg>");
    } else if (str_eq(cmd, "clear")) {
        t->line_count = 0;
    } else if (str_eq(cmd, "pwd")) {
        char cwd[128];
        fs_pwd(cwd, sizeof(cwd));
        term_push_line(t, cwd);
    } else if (str_eq(cmd, "ls")) {
        int dir = -1;
        if (fs_resolve_dir(NULL, &dir) == 0) {
            for (size_t i = 0, nmax = fs_max_nodes(); i < nmax; i++) {
                const fs_node_t *n = fs_get_node(i);
                if (!n || !n->used || n->parent != dir) continue;
                term_push_line(t, n->name);
            }
        }
    } else if (str_eq(cmd, "pkg")) {
        term_push_line(t, pkg_is_installed("desktop") ? "desktop: installed" : "desktop: missing");
        term_push_line(t, pkg_is_installed("motd")    ? "motd: installed"    : "motd: missing");
    } else if (str_starts_with(cmd, "open ")) {
        const char *arg = cmd + 5;
        while (*arg == ' ') arg++;
        if (str_eq(arg, "sys") || str_eq(arg, "system")) focus_win(wins, z_order, APP_SYSTEM);
        else if (str_eq(arg, "files")) focus_win(wins, z_order, APP_FILES);
        else if (str_eq(arg, "pkg")) focus_win(wins, z_order, APP_PKG);
        else if (str_eq(arg, "disp") || str_eq(arg, "display")) focus_win(wins, z_order, APP_DISPLAY);
        else if (str_eq(arg, "term") || str_eq(arg, "terminal")) focus_win(wins, z_order, APP_TERMINAL);
        else term_push_line(t, "unknown app");
    } else if (str_starts_with(cmd, "echo ")) {
        term_push_line(t, cmd + 5);
    } else {
        term_push_line(t, "unknown command");
    }

    t->input_len = 0;
    t->input[0] = '\0';
}

static int win_sidebar_width(const gui_win_t *win) {
    int body_w = win->w - 2;
    return (body_w > 280) ? 124 : 96;
}

static kgui_rect_t win_nav_rect(const gui_win_t *win, int tab_idx) {
    int side_w = win_sidebar_width(win);
    kgui_rect_t r = { win->x + 6, win->y + TITLE_H + 10 + tab_idx * 28, side_w - 10, 22 };
    return r;
}

static kgui_rect_t win_mode_rect(const gui_win_t *win, int mode_idx) {
    int side_w = win_sidebar_width(win);
    int cx = win->x + 1 + side_w + 14;
    int cw = (win->w - 2) - side_w - 28;
    int cy = win->y + TITLE_H + 36 + mode_idx * 30;
    kgui_rect_t r = { cx, cy, cw, 24 };
    return r;
}

static kgui_rect_t panel_launcher_rect(int h) {
    kgui_rect_t r = { 8, h - PANEL_H + 6, 36, PANEL_H - 12 };
    return r;
}

static kgui_rect_t panel_task_rect(int h, int idx) {
    kgui_rect_t r = { 52 + idx * 94, h - PANEL_H + 7, 86, PANEL_H - 14 };
    return r;
}

static void draw_plasma_panel(kgui_ctx_t *ctx, int w, int h,
                               const gui_win_t wins[WIN_COUNT], int focused_id,
                               int *out_launcher_clicked, int *out_task_clicked) {
    const kgui_theme_t *t = &ctx->theme;
    int py = h - PANEL_H;
    kgui_rect_t pr = { 4, py + 2, w - 8, PANEL_H - 4 };
    kgui_fill_rrect(ctx, pr, 8, t->panel_bg);
    kgui_stroke_rrect(ctx, pr, 8, t->panel_border);

    kgui_rect_t lr = panel_launcher_rect(h);
    kgui_fill_rrect(ctx, lr, 6, t->accent);
    kgui_icon16(ctx, lr.x + 10, lr.y + 8, ICON_GEAR_ROWS, t->text_light);
    if (kgui_pressed(ctx, lr)) *out_launcher_clicked = 1;

    for (int i = 0; i < WIN_COUNT; i++) {
        kgui_rect_t tr = panel_task_rect(h, i);
        int active = (i == focused_id && is_visible_win(&wins[i]));
        uint32_t bg = active ? t->card_bg : t->sidebar_sep;
        kgui_fill_rrect(ctx, tr, 6, bg);
        kgui_icon16(ctx, tr.x + 6, tr.y + 7, app_icon_rows(wins[i].id), wins[i].accent);
        draw_label(ctx, tr.x + 26, tr.y + 11, wins[i].panel_label, t->text_dark, bg);
        if (active) {
            kgui_rect_t bar = { tr.x + 10, tr.y + tr.h - 4, tr.w - 20, 3 };
            kgui_fill_rrect(ctx, bar, 2, t->accent);
        }
        if (kgui_pressed(ctx, tr)) *out_task_clicked = i;
    }

    draw_label(ctx, w - 102, py + 9,  "23:37",      t->text_dark,  t->panel_bg);
    draw_label(ctx, w - 102, py + 23, "2026-12-19", t->text_muted, t->panel_bg);
}

static void render_and_handle_gui(kgui_ctx_t *ctx, gui_win_t wins[WIN_COUNT],
                                  int z_order[WIN_COUNT], const term_state_t *term,
                                  const mouse_state_t *m, int *active_mode_idx,
                                  const char **display_status, int *dragging_id,
                                  int *drag_off_x, int *drag_off_y, int *out_dirty,
                                  int force_full) {
    int w = (int)fb_width();
    int h = (int)fb_height();

    kgui_input_t in = {
        .x = m ? m->x : 0,
        .y = m ? m->y : 0,
        .buttons = m ? m->buttons : 0,
        .prev_buttons = m ? m->prev_buttons : 0,
        .ready = m ? m->ready : 0
    };

    uint32_t *back = fb_backbuffer();
    int stride = fb_stride_pixels();
    kgui_begin_frame(ctx, back, w, h, stride, in);

    int focused_id = -1;
    for (int i = WIN_COUNT - 1; i >= 0; i--) {
        if (is_visible_win(&wins[z_order[i]])) {
            focused_id = z_order[i];
            break;
        }
    }

    int launcher_clicked = 0;
    int task_clicked = -1;
    draw_plasma_panel(ctx, w, h, wins, focused_id, &launcher_clicked, &task_clicked);

    int top_action_win = -1;
    int top_action_code = 0;

    for (int i = 0; i < WIN_COUNT; i++) {
        int id = z_order[i];
        gui_win_t *win = &wins[id];
        if (!is_visible_win(win)) continue;

        kgui_rect_t wr = { win->x, win->y, win->w, win->h };
        kgui_rect_t body = { 0, 0, 0, 0 };
        int code = kgui_window_frame(ctx, wr, TITLE_H, win->title, app_icon_rows(id),
                                     id == focused_id, &body);

        kgui_push_clip(ctx, body);

        if (id != APP_TERMINAL) {
            int side_w = win_sidebar_width(win);
            kgui_rect_t sr = { body.x, body.y, side_w, body.h };
            kgui_fill_rect(ctx, sr, ctx->theme.sidebar_bg);
            kgui_rect_t sep = { body.x + side_w, body.y, 1, body.h };
            kgui_fill_rect(ctx, sep, ctx->theme.sidebar_sep);

            const char *nav[4] = { "Home", "Installed", "Display", "About" };
            int active_tab = (id == APP_DISPLAY) ? 2 : win->settings_tab;
            for (int t = 0; t < 4; t++) {
                kgui_rect_t nr = win_nav_rect(win, t);
                int sel = (t == active_tab);
                uint32_t bg = sel ? ctx->theme.nav_active_bg : ctx->theme.sidebar_bg;
                uint32_t fg = sel ? ctx->theme.nav_active_fg : ctx->theme.text_dark;
                if (sel) kgui_fill_rrect(ctx, nr, 6, bg);
                draw_label(ctx, nr.x + 8, nr.y + 7, nav[t], fg, bg);
                if (kgui_pressed(ctx, nr)) {
                    win->settings_tab = t;
                    focus_win(wins, z_order, id);
                    *out_dirty = 1;
                }
            }

            int cx = body.x + side_w + 14;
            int cy = body.y + 14;
            int cw = body.w - side_w - 28;

            if (active_tab == 2 || id == APP_DISPLAY) {
                draw_label(ctx, cx, cy, "Display & Monitor", ctx->theme.text_dark, ctx->theme.win_bg);
                for (int r = 0; r < DISPLAY_MODE_COUNT; r++) {
                    kgui_rect_t mr = win_mode_rect(win, r);
                    int sel = (r == *active_mode_idx);
                    if (kgui_button(ctx, mr, DISPLAY_MODES[r].label, sel)) {
                        apply_display_mode(r, wins, active_mode_idx, display_status);
                        *out_dirty = 1;
                    }
                }
                draw_label(ctx, cx, body.y + body.h - 20,
                           *display_status ? *display_status : "Ready",
                           ctx->theme.text_muted, ctx->theme.win_bg);
            } else if (active_tab == 1 || id == APP_PKG) {
                const char *pkgs[2] = { "desktop", "motd" };
                for (int p = 0; p < 2; p++) {
                    kgui_rect_t card = { cx, cy + p * 54, cw, 44 };
                    kgui_fill_rrect(ctx, card, 8, ctx->theme.card_bg);
                    kgui_stroke_rrect(ctx, card, 8, ctx->theme.card_border);
                    draw_label(ctx, card.x + 10, card.y + 10, pkgs[p],
                               ctx->theme.text_dark, ctx->theme.card_bg);
                    draw_label(ctx, card.x + 10, card.y + 26,
                               pkg_is_installed(pkgs[p]) ? "Installed" : "Available",
                               pkg_is_installed(pkgs[p]) ? 0x001F8A5BU : 0x009C6500U,
                               ctx->theme.card_bg);
                }
            } else if (active_tab == 3) {
                kgui_rect_t card = { cx, cy, cw, 72 };
                kgui_fill_rrect(ctx, card, 8, ctx->theme.card_bg);
                kgui_stroke_rrect(ctx, card, 8, ctx->theme.card_border);
                draw_label(ctx, card.x + 10, card.y + 12, "Plasma-ish kgui Desktop",
                           ctx->theme.text_dark, ctx->theme.card_bg);
                draw_label(ctx, card.x + 10, card.y + 32, "BGA 32-bit Software Compositor",
                           ctx->theme.text_muted, ctx->theme.card_bg);
            } else if (id == APP_FILES) {
                int dir = -1;
                int ry = cy;
                if (fs_resolve_dir(NULL, &dir) == 0) {
                    for (size_t k = 0, nmax = fs_max_nodes(); k < nmax && ry < body.y + body.h - 14; k++) {
                        const fs_node_t *n = fs_get_node(k);
                        if (!n || !n->used || n->parent != dir) continue;
                        draw_label(ctx, cx, ry, n->name,
                                   n->is_dir ? ctx->theme.nav_active_fg : ctx->theme.text_dark,
                                   ctx->theme.win_bg);
                        ry += 14;
                    }
                }
            } else {
                char cwd[128];
                fs_pwd(cwd, sizeof(cwd));
                kgui_rect_t card = { cx, cy, cw, 76 };
                kgui_fill_rrect(ctx, card, 8, ctx->theme.card_bg);
                kgui_stroke_rrect(ctx, card, 8, ctx->theme.card_border);
                draw_label(ctx, card.x + 10, card.y + 10, "Quick Settings",
                           ctx->theme.text_dark, ctx->theme.card_bg);
                draw_label(ctx, card.x + 10, card.y + 28, "Theme: Breeze Light",
                           ctx->theme.nav_active_fg, ctx->theme.card_bg);
                draw_label(ctx, card.x + 10, card.y + 46, cwd,
                           ctx->theme.text_muted, ctx->theme.card_bg);
            }
        } else {
            kgui_rect_t tr = { body.x + 4, body.y + 4, body.w - 8, body.h - 8 };
            kgui_fill_rrect(ctx, tr, 8, 0x00181C22U);
            int max_rows = (tr.h - 24) / 12;
            if (max_rows < 1) max_rows = 1;
            if (max_rows > TERM_ROWS) max_rows = TERM_ROWS;
            int vis = term->line_count;
            int off = 0;
            if (vis > max_rows - 1) {
                off = vis - (max_rows - 1);
                vis = max_rows - 1;
            }
            for (int r = 0; r < vis; r++) {
                draw_label(ctx, tr.x + 8, tr.y + 8 + r * 12, term->lines[off + r],
                           0x00E5E9F0U, 0x00181C22U);
            }
            int py = tr.y + 8 + vis * 12;
            draw_label(ctx, tr.x + 8,  py, "> ", 0x003DAEE9U, 0x00181C22U);
            draw_label(ctx, tr.x + 24, py, term->input, 0x00FFFFFFU, 0x00181C22U);
        }

        kgui_pop_clip(ctx);

        if (code != 0 && kgui_point_in(in.x, in.y, wr)) {
            top_action_win = id;
            top_action_code = code;
        }
    }

    if (launcher_clicked) {
        focus_win(wins, z_order, APP_SYSTEM);
        *out_dirty = 1;
    } else if (task_clicked >= 0) {
        if (is_visible_win(&wins[task_clicked]) && z_order[WIN_COUNT - 1] == task_clicked) {
            wins[task_clicked].minimized = 1;
        } else {
            focus_win(wins, z_order, task_clicked);
        }
        *out_dirty = 1;
    } else if (top_action_win >= 0) {
        gui_win_t *win = &wins[top_action_win];
        if (top_action_code == 3) {
            win->open = 0;
            win->minimized = 0;
        } else if (top_action_code == 2) {
            win->minimized = 1;
        } else {
            focus_win(wins, z_order, top_action_win);
            if (top_action_code == 4) {
                *dragging_id = top_action_win;
                *drag_off_x = in.x - win->x;
                *drag_off_y = in.y - win->y;
            }
        }
        *out_dirty = 1;
    }

    if (in.ready) {
        draw_cursor_outlined(ctx, in.x, in.y);
    }

    if (force_full || !ctx->dirty_valid) {
        fb_present();
    } else {
        fb_present_rect(ctx->dirty.x, ctx->dirty.y, ctx->dirty.w, ctx->dirty.h);
    }
}

void desktop_run(void) {
    if (!fb_ready() && !fb_init_bga(800, 600, 32)) {
        kputs("desktop: no framebuffer available; returning to shell\n");
        return;
    }

    mouse_init((int)fb_width(), (int)fb_height());

    kgui_ctx_t ctx;
    ctx.theme = kgui_theme_breeze_light();
    ctx.font8x8 = fb_font8x8_table();

    term_state_t term;
    term_init(&term);

    gui_win_t wins[WIN_COUNT] = {
        { APP_SYSTEM,   "System Settings", "Settings", 0x003DAEE9U,  360,  70, 460, 310, 1, 0, 0 },
        { APP_FILES,    "Dolphin",         "Files",    0x001D6FA5U,  140, 120, 380, 270, 0, 0, 0 },
        { APP_PKG,      "Home - Discover", "Discover", 0x001F8A5BU,   56,  36, 460, 340, 1, 0, 1 },
        { APP_TERMINAL, "Konsole",         "Konsole",  0x00232629U,  240, 160, 520, 300, 0, 0, 0 },
        { APP_DISPLAY,  "Display Config",  "Display",  0x003DAEE9U,  420,  90, 420, 300, 0, 0, 2 }
    };
    int z_order[WIN_COUNT] = { APP_FILES, APP_PKG, APP_DISPLAY, APP_TERMINAL, APP_SYSTEM };

    int active_mode_idx = 0;
    const char *display_status = "800x600 active";

    int w = (int)fb_width();
    int h = (int)fb_height();
    for (int i = 0; i < WIN_COUNT; i++) clamp_window(&wins[i], w, h);

    int dragging_id = -1;
    int drag_off_x = 0;
    int drag_off_y = 0;
    uint32_t frame_ticks = 0;

    mouse_state_t prev;
    mouse_get_state(&prev);
    int dummy_dirty = 0;
    render_and_handle_gui(&ctx, wins, z_order, &term, &prev, &active_mode_idx,
                          &display_status, &dragging_id, &drag_off_x, &drag_off_y,
                          &dummy_dirty, 1);

    for (;;) {
        int dirty = 0;

        char c;
        if (try_getc(&c)) {
            int top_visible = -1;
            for (int i = WIN_COUNT - 1; i >= 0; i--) {
                if (is_visible_win(&wins[z_order[i]])) {
                    top_visible = z_order[i];
                    break;
                }
            }
            if (top_visible == APP_TERMINAL) {
                if (c == '\n' || c == '\r') {
                    term_exec(&term, wins, z_order);
                    dirty = 1;
                } else if (c == '\b' || c == 127) {
                    if (term.input_len > 0) {
                        term.input_len--;
                        term.input[term.input_len] = '\0';
                        dirty = 1;
                    }
                } else if ((unsigned char)c >= 32 && (unsigned char)c < 127) {
                    if (term.input_len < TERM_LINE_LEN - 1) {
                        term.input[term.input_len++] = c;
                        term.input[term.input_len] = '\0';
                        dirty = 1;
                    }
                }
            }
        }

        mouse_poll();
        mouse_state_t m;
        mouse_get_state(&m);

        int left_down = (m.buttons & 0x01U) != 0;
        w = (int)fb_width();
        h = (int)fb_height();

        if (!left_down) {
            dragging_id = -1;
        } else if (dragging_id >= 0) {
            wins[dragging_id].x = m.x - drag_off_x;
            wins[dragging_id].y = m.y - drag_off_y;
            clamp_window(&wins[dragging_id], w, h);
            dirty = 1;
        }

        int moved = (m.x != prev.x || m.y != prev.y);
        int btns_changed = (m.buttons != prev.buttons);

        if (dirty || btns_changed || (moved && (frame_ticks % 2U == 0U))) {
            int action_dirty = 0;
            render_and_handle_gui(&ctx, wins, z_order, &term, &m, &active_mode_idx,
                                  &display_status, &dragging_id, &drag_off_x, &drag_off_y,
                                  &action_dirty, 0);
            prev = m;
            (void)action_dirty;
        } else {
            for (volatile int spin = 0; spin < 2000; spin++) {
                __asm__ volatile ("pause");
            }
        }
        frame_ticks++;
    }
}