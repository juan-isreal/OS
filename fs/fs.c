#include "fs/fs.h"

static fs_node_t nodes[FS_MAX_NODES];
static int cwd_id = -1;  /* -1 = root '/' */
static int home_id = -1; /* /home/user */

static int fs_streq(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int fs_has_slash(const char *s) {
    for (size_t i = 0; s[i]; i++) {
        if (s[i] == '/') return 1;
    }
    return 0;
}

static void fs_copy_name(char *dst, const char *src) {
    size_t i = 0;
    while (src[i] && i + 1 < FS_NAME_MAX) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int find_in_dir(int dir, const char *name) {
    for (size_t i = 0; i < FS_MAX_NODES; i++) {
        if (nodes[i].used && nodes[i].parent == dir && fs_streq(nodes[i].name, name)) {
            return (int)i;
        }
    }
    return -1;
}

static int alloc_node(int parent, const char *name, int is_dir) {
    if (!name || !name[0] || fs_has_slash(name)) return -1;
    if (fs_streq(name, ".") || fs_streq(name, "..")) return -1;
    if (find_in_dir(parent, name) >= 0) return -1;

    for (size_t i = 0; i < FS_MAX_NODES; i++) {
        if (!nodes[i].used) {
            nodes[i].used = 1;
            nodes[i].is_dir = is_dir;
            nodes[i].parent = parent;
            nodes[i].size = 0;
            fs_copy_name(nodes[i].name, name);
            return (int)i;
        }
    }
    return -1;
}

static int fs_walk_segments(
    const char *path,
    int create_missing_dirs,
    int *out_dir,
    char *out_leaf,
    size_t leaf_max
) {
    if (!path || !path[0]) return -1;

    int dir;
    const char *p = path;

    if (path[0] == '~' && (path[1] == '\0' || path[1] == '/')) {
        dir = home_id;
        p = path + 1;
    } else if (path[0] == '/') {
        dir = -1;
    } else {
        dir = cwd_id;
    }

    int last_dir = dir;

    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;

        const char *start = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - start);

        const char *next = p;
        while (*next == '/') next++;
        int is_last = (*next == '\0');

        char seg[FS_NAME_MAX];
        if (len == 0 || len >= FS_NAME_MAX) return -1;
        for (size_t i = 0; i < len; i++) seg[i] = start[i];
        seg[len] = '\0';

        if (is_last && out_leaf && leaf_max > 0) {
            size_t copy_len = len < (leaf_max - 1) ? len : (leaf_max - 1);
            for (size_t i = 0; i < copy_len; i++) out_leaf[i] = seg[i];
            out_leaf[copy_len] = '\0';
            if (out_dir) *out_dir = dir;
            return 0;
        }

        if (fs_streq(seg, ".")) {
            continue;
        }
        if (fs_streq(seg, "..")) {
            if (dir >= 0) dir = nodes[dir].parent;
            last_dir = dir;
            continue;
        }

        int child = find_in_dir(dir, seg);
        if (child < 0) {
            if (!create_missing_dirs) return -1;
            child = alloc_node(dir, seg, 1);
            if (child < 0) return -1;
        } else if (!nodes[child].is_dir) {
            return -1;
        }
        dir = child;
        last_dir = dir;
    }

    if (out_dir) *out_dir = last_dir;
    if (out_leaf && leaf_max > 0) out_leaf[0] = '\0';
    return 0;
}

void fs_init(void) {
    for (size_t i = 0; i < FS_MAX_NODES; i++) {
        nodes[i].used = 0;
        nodes[i].is_dir = 0;
        nodes[i].parent = -1;
        nodes[i].name[0] = '\0';
        nodes[i].size = 0;
    }
    cwd_id = -1;
    home_id = -1;

    fs_mkdir("/usr/bin");
    fs_mkdir("/usr/local/bin");
    fs_mkdir("/etc");
    fs_mkdir("/home/user");
    fs_mkdir("/tmp");
    fs_mkdir("/var");

    home_id = find_in_dir(find_in_dir(-1, "home"), "user");
    cwd_id = (home_id >= 0) ? home_id : -1;
}

int fs_cwd(void) {
    return cwd_id;
}

int fs_chdir(const char *path) {
    if (!path || !path[0]) return -1;

    int target = -1;
    if (fs_walk_segments(path, 0, &target, NULL, 0) < 0) return -1;
    if (target >= 0 && !nodes[target].is_dir) return -1;

    cwd_id = target;
    return 0;
}

int fs_resolve_dir(const char *path, int *out_dir) {
    if (!out_dir) return -1;
    if (!path || !path[0]) {
        *out_dir = cwd_id;
        return 0;
    }

    int target = -1;
    if (fs_walk_segments(path, 0, &target, NULL, 0) < 0) return -1;
    if (target >= 0 && !nodes[target].is_dir) return -1;

    *out_dir = target;
    return 0;
}

void fs_pwd(char *out, size_t max_len) {
    if (max_len == 0) return;
    if (cwd_id < 0) {
        out[0] = '/';
        out[1] = '\0';
        return;
    }

    int chain[FS_MAX_NODES];
    int depth = 0;
    for (int cur = cwd_id; cur >= 0 && depth < FS_MAX_NODES; cur = nodes[cur].parent) {
        chain[depth++] = cur;
    }

    size_t pos = 0;
    for (int i = depth - 1; i >= 0; i--) {
        if (pos + 1 < max_len) out[pos++] = '/';
        const char *name = nodes[chain[i]].name;
        for (size_t j = 0; name[j] && pos + 1 < max_len; j++) {
            out[pos++] = name[j];
        }
    }
    out[pos] = '\0';
}

int fs_mkdir(const char *path) {
    return fs_walk_segments(path, 1, NULL, NULL, 0);
}

int fs_touch(const char *path) {
    int parent = -1;
    char leaf[FS_NAME_MAX];
    if (fs_walk_segments(path, 0, &parent, leaf, sizeof(leaf)) < 0) return -1;
    if (!leaf[0]) return -1;

    int existing = find_in_dir(parent, leaf);
    if (existing >= 0) return nodes[existing].is_dir ? -1 : 0;
    return alloc_node(parent, leaf, 0) >= 0 ? 0 : -1;
}

int fs_remove(const char *path) {
    int parent = -1;
    char leaf[FS_NAME_MAX];
    if (fs_walk_segments(path, 0, &parent, leaf, sizeof(leaf)) < 0) return -1;
    if (!leaf[0]) return -1;

    int idx = find_in_dir(parent, leaf);
    if (idx < 0) return -1;

    if (nodes[idx].is_dir) {
        for (size_t i = 0; i < FS_MAX_NODES; i++) {
            if (nodes[i].used && nodes[i].parent == idx) return -1;
        }
    }

    nodes[idx].used = 0;
    nodes[idx].name[0] = '\0';
    nodes[idx].size = 0;
    return 0;
}

int fs_write_file(const char *path, const uint8_t *buf, size_t len, int append) {
    int parent = -1;
    char leaf[FS_NAME_MAX];
    if (fs_walk_segments(path, 0, &parent, leaf, sizeof(leaf)) < 0) return -1;
    if (!leaf[0]) return -1;

    int idx = find_in_dir(parent, leaf);
    if (idx < 0) {
        idx = alloc_node(parent, leaf, 0);
        if (idx < 0) return -1;
    } else if (nodes[idx].is_dir) {
        return -1;
    }

    fs_node_t *f = &nodes[idx];
    size_t offset = append ? f->size : 0;
    if (offset >= FS_FILE_MAX) return -1;

    size_t avail = FS_FILE_MAX - offset;
    size_t to_write = len < avail ? len : avail;
    for (size_t i = 0; i < to_write; i++) {
        f->data[offset + i] = buf[i];
    }
    f->size = offset + to_write;
    return (int)to_write;
}

int fs_read_file(const char *path, uint8_t *buf, size_t max_len, size_t *out_len) {
    int parent = -1;
    char leaf[FS_NAME_MAX];
    if (fs_walk_segments(path, 0, &parent, leaf, sizeof(leaf)) < 0) return -1;
    if (!leaf[0]) return -1;

    int idx = find_in_dir(parent, leaf);
    if (idx < 0 || nodes[idx].is_dir) return -1;

    const fs_node_t *f = &nodes[idx];
    size_t to_read = f->size < max_len ? f->size : max_len;
    for (size_t i = 0; i < to_read; i++) {
        buf[i] = f->data[i];
    }
    if (out_len) *out_len = to_read;
    return 0;
}

size_t fs_max_nodes(void) {
    return FS_MAX_NODES;
}

const fs_node_t *fs_get_node(size_t index) {
    if (index >= FS_MAX_NODES) return NULL;
    return &nodes[index];
}