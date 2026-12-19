#ifndef PKG_PKG_H
#define PKG_PKG_H

#include <stddef.h>

typedef void (*pkg_out_fn)(const char *s);

void pkg_init(void);
int pkg_is_installed(const char *name);
int pkg_install(const char *name, pkg_out_fn out);
int pkg_remove(const char *name, pkg_out_fn out);
void pkg_list(pkg_out_fn out);

#endif