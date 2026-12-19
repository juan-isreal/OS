#ifndef FS_H
#define FS_H

#include <stddef.h>
#include <stdint.h>

#define FS_MAX_NODES 64
#define FS_NAME_MAX  32
#define FS_FILE_MAX  4096

typedef struct {
    int used;
    int is_dir;
    int parent; /* -1 for root '/' */
    char name[FS_NAME_MAX];
    size_t size;
    uint8_t data[FS_FILE_MAX];
} fs_node_t;

void fs_init(void);
int fs_cwd(void);
int fs_chdir(const char *path);
int fs_resolve_dir(const char *path, int *out_dir);
void fs_pwd(char *out, size_t max_len);
int fs_mkdir(const char *path);
int fs_touch(const char *path);
int fs_remove(const char *path);
int fs_write_file(const char *path, const uint8_t *buf, size_t len, int append);
int fs_read_file(const char *path, uint8_t *buf, size_t max_len, size_t *out_len);
size_t fs_max_nodes(void);
const fs_node_t *fs_get_node(size_t index);

#endif