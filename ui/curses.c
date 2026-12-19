#include "ui/curses.h"

extern void vga_clear(void);
extern void kputc(char c);
extern int  try_getc(char *out);

static volatile uint16_t *const VGA_MEM = (volatile uint16_t *)0xB8000;

static char     back_ch[CURSES_ROWS][CURSES_COLS];
static uint8_t  back_attr[CURSES_ROWS][CURSES_COLS];
static int      cur_y = 0;
static int      cur_x = 0;
static uint8_t  cur_attr = A_NORMAL;

void initscr(void) {
    cur_attr = A_NORMAL;
    clear();
    refresh();
}

void endwin(void) {
    cur_attr = A_NORMAL;
    vga_clear();
}

void clear(void) {
    for (int y = 0; y < CURSES_ROWS; y++) {
        for (int x = 0; x < CURSES_COLS; x++) {
            back_ch[y][x] = ' ';
            back_attr[y][x] = A_NORMAL;
        }
    }
    cur_y = 0;
    cur_x = 0;
}

void move(int y, int x) {
    if (y < 0) y = 0;
    if (y >= CURSES_ROWS) y = CURSES_ROWS - 1;
    if (x < 0) x = 0;
    if (x >= CURSES_COLS) x = CURSES_COLS - 1;
    cur_y = y;
    cur_x = x;
}

void addch(char c) {
    if (c == '\n') {
        cur_x = 0;
        if (cur_y + 1 < CURSES_ROWS) cur_y++;
        return;
    }
    if (c == '\r') {
        cur_x = 0;
        return;
    }
    if (cur_y < CURSES_ROWS && cur_x < CURSES_COLS) {
        back_ch[cur_y][cur_x] = c;
        back_attr[cur_y][cur_x] = cur_attr;
        cur_x++;
        if (cur_x >= CURSES_COLS) {
            cur_x = 0;
            if (cur_y + 1 < CURSES_ROWS) cur_y++;
        }
    }
}

void addstr(const char *s) {
    while (*s) addch(*s++);
}

void mvaddstr(int y, int x, const char *s) {
    move(y, x);
    addstr(s);
}

void attron(uint8_t attr) {
    cur_attr = attr;
}

void attroff(uint8_t attr) {
    (void)attr;
    cur_attr = A_NORMAL;
}

void refresh(void) {
    for (int y = 0; y < CURSES_ROWS; y++) {
        for (int x = 0; x < CURSES_COLS; x++) {
            uint8_t ch = (uint8_t)back_ch[y][x];
            uint8_t at = back_attr[y][x];
            VGA_MEM[y * CURSES_COLS + x] = (uint16_t)at << 8 | ch;
        }
    }
    (void)kputc;
}

int getch_nonblock(char *out) {
    return try_getc(out);
}