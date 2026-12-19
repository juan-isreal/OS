#include "pkg/pkg.h"
#include "fs/fs.h"
#include <stdint.h>

typedef struct {
    const char *name;
    const char *version;
    const char *desc;
    const char *payload_path;
    const char *payload_data;
} pkg_spec_t;

static const pkg_spec_t PKG_REPO[] = {
    {
        "desktop",
        "0.1.0",
        "curses TUI desktop environment",
        "/etc/desktop.conf",
        "theme=classic\npanel=top\nshow_hidden=0\n"
    },
    {
        "motd",
        "1.0.0",
        "sample system welcome note",
        "/etc/motd",
        "Welcome to the ramfs hobby OS.\nRun 'pkg install desktop' then 'desktop'.\n"
    }
};

#define PKG_REPO_COUNT (sizeof(PKG_REPO) / sizeof(PKG_REPO[0]))
#define PKG_STATE_PATH "/var/lib/pkg/installed"

static int installed_mask = 0;

static int p_streq(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static size_t p_strlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static int pkg_index(const char *name) {
    for (size_t i = 0; i < PKG_REPO_COUNT; i++) {
        if (p_streq(PKG_REPO[i].name, name)) return (int)i;
    }
    return -1;
}

static void pkg_save_state(void) {
    char buf[256];
    size_t pos = 0;
    buf[0] = '\0';

    for (size_t i = 0; i < PKG_REPO_COUNT; i++) {
        if (!(installed_mask & (1 << i))) continue;
        const char *n = PKG_REPO[i].name;
        for (size_t j = 0; n[j] && pos + 2 < sizeof(buf); j++) {
            buf[pos++] = n[j];
        }
        buf[pos++] = '\n';
    }
    buf[pos] = '\0';

    fs_mkdir("/var");
    fs_mkdir("/var/lib");
    fs_mkdir("/var/lib/pkg");
    fs_write_file(PKG_STATE_PATH, (const uint8_t *)buf, pos, 0);
}

void pkg_init(void) {
    installed_mask = 0;
    uint8_t raw[256];
    size_t n = 0;
    if (fs_read_file(PKG_STATE_PATH, raw, sizeof(raw) - 1, &n) < 0) {
        return;
    }
    raw[n] = '\0';

    size_t i = 0;
    while (i < n) {
        char line[32];
        size_t l = 0;
        while (i < n && raw[i] != '\n' && raw[i] != '\r') {
            if (l + 1 < sizeof(line)) line[l++] = (char)raw[i];
            i++;
        }
        line[l] = '\0';
        while (i < n && (raw[i] == '\n' || raw[i] == '\r')) i++;

        int idx = pkg_index(line);
        if (idx >= 0) installed_mask |= (1 << idx);
    }
}

int pkg_is_installed(const char *name) {
    int idx = pkg_index(name);
    if (idx < 0) return 0;
    return (installed_mask & (1 << idx)) != 0;
}

int pkg_install(const char *name, pkg_out_fn out) {
    int idx = pkg_index(name);
    if (idx < 0) {
        if (out) out("pkg: unknown package\n");
        return -1;
    }

    const pkg_spec_t *spec = &PKG_REPO[idx];
    if (out) {
        out("installing ");
        out(spec->name);
        out(" ");
        out(spec->version);
        out("...\n");
    }

    if (spec->payload_path && spec->payload_data) {
        size_t len = p_strlen(spec->payload_data);
        if (fs_write_file(spec->payload_path, (const uint8_t *)spec->payload_data, len, 0) < 0) {
            if (out) out("pkg: failed to write payload\n");
            return -1;
        }
    }

    installed_mask |= (1 << idx);
    pkg_save_state();

    if (out) out("pkg: done\n");
    return 0;
}

int pkg_remove(const char *name, pkg_out_fn out) {
    int idx = pkg_index(name);
    if (idx < 0) {
        if (out) out("pkg: unknown package\n");
        return -1;
    }

    if (!(installed_mask & (1 << idx))) {
        if (out) out("pkg: not installed\n");
        return -1;
    }

    installed_mask &= ~(1 << idx);
    pkg_save_state();

    if (out) {
        out("removed ");
        out(PKG_REPO[idx].name);
        out("\n");
    }
    return 0;
}

void pkg_list(pkg_out_fn out) {
    if (!out) return;
    for (size_t i = 0; i < PKG_REPO_COUNT; i++) {
        int inst = (installed_mask & (1 << i)) != 0;
        out(inst ? "[installed] " : "[available] ");
        out(PKG_REPO[i].name);
        out(" (");
        out(PKG_REPO[i].version);
        out(") - ");
        out(PKG_REPO[i].desc);
        out("\n");
    }
}