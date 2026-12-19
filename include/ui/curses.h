#ifndef UI_CURSES_H
#define UI_CURSES_H

#include <stddef.h>
#include <stdint.h>

#define CURSES_COLS 80
#define CURSES_ROWS 25

#define A_NORMAL  0x07
#define A_REVERSE 0x70
#define A_BOLD    0x0F

void initscr(void);
void endwin(void);
void clear(void);
void move(int y, int x);
void addch(char c);
void addstr(const char *s);
void mvaddstr(int y, int x, const char *s);
void attron(uint8_t attr);
void attroff(uint8_t attr);
void refresh(void);
int  getch_nonblock(char *out);

#endif