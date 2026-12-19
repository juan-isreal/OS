#ifndef SHELL_H
#define SHELL_H

#include <stddef.h>
#include <stdint.h>

/* I/O hooks provided by kernel.c */
void kputc(char c);
void kputs(const char *s);
void vga_clear(void);
int try_getc(char *out);

/* Shell entry point */
void shell_run(void);

#endif