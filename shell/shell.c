#include "shell/shell.h"
#include "fs/fs.h"
#include "ui/curses.h"
#include "ui/desktop.h"
#include "pkg/pkg.h"

#define SHELL_LINE_MAX 128
#define SHELL_ARGV_MAX 16
#define PIPE_BUF_MAX   2048
#define VI_MAX_LINES   64
#define VI_LINE_MAX    80

__attribute__((weak)) void custom_shell_run(void) {
    kputs("no custom shell linked (add shells/custom/custom.c + custom_shell_run)\n");
}

static char pipe_buf[PIPE_BUF_MAX];
static size_t pipe_len = 0;
static int pipe_capture = 0;
static int pipe_read_active = 0;
static size_t pipe_read_pos = 0;

static void out_putc(char c) {
    if (pipe_capture) {
        if (pipe_len + 1 < PIPE_BUF_MAX) {
            pipe_buf[pipe_len++] = c;
            pipe_buf[pipe_len] = '\0';
        }
        return;
    }
    kputc(c);
}

static void out_puts(const char *s) {
    while (*s) out_putc(*s++);
}

static int k_streq(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static size_t k_strlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static void k_strcpy(char *dst, const char *src, size_t max_len) {
    if (max_len == 0) return;
    size_t i = 0;
    while (src[i] && i + 1 < max_len) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int shell_split(char *line, char *argv[], int max_args) {
    int argc = 0;
    char *src = line;
    char *dst = line;

    while (*src && argc < max_args) {
        while (*src == ' ' || *src == '\t') src++;
        if (!*src) break;

        char *arg_start = dst;
        int in_single = 0;

        while (*src) {
            if (*src == '\'') {
                in_single = !in_single;
                src++;
                continue;
            }
            if (!in_single && (*src == ' ' || *src == '\t')) {
                src++;
                break;
            }
            *dst++ = *src++;
        }
        *dst++ = '\0';
        argv[argc++] = arg_start;
    }
    return argc;
}

static void vi_render(
    char lines[VI_MAX_LINES][VI_LINE_MAX],
    int line_count,
    int top_row,
    int cursor_row,
    int cursor_col,
    int insert_mode,
    int cmd_mode,
    const char *cmd_buf,
    const char *status_msg,
    const char *path
) {
    clear();

    int view_rows = CURSES_ROWS - 2;
    for (int r = 0; r < view_rows; r++) {
        int doc_row = top_row + r;
        move(r, 0);
        if (doc_row < line_count) {
            addstr(lines[doc_row]);
        } else {
            attron(A_BOLD);
            addch('~');
            attroff(A_BOLD);
        }
    }

    attron(A_REVERSE);
    for (int x = 0; x < CURSES_COLS; x++) {
        mvaddstr(CURSES_ROWS - 2, x, " ");
    }
    mvaddstr(CURSES_ROWS - 2, 0, path ? path : "[buffer]");
    if (insert_mode) {
        mvaddstr(CURSES_ROWS - 2, CURSES_COLS - 12, "-- INSERT --");
    } else if (cmd_mode) {
        mvaddstr(CURSES_ROWS - 2, CURSES_COLS - 11, "-- CMD --  ");
    } else {
        mvaddstr(CURSES_ROWS - 2, CURSES_COLS - 12, "-- NORMAL --");
    }
    attroff(A_REVERSE);

    move(CURSES_ROWS - 1, 0);
    if (cmd_mode) {
        size_t cmd_n = k_strlen(cmd_buf);
        addch(':');
        addstr(cmd_buf);
        int cx = 1 + (int)cmd_n;
        if (cx >= CURSES_COLS) cx = CURSES_COLS - 1;
        move(CURSES_ROWS - 1, cx);
    } else if (status_msg && status_msg[0]) {
        addstr(status_msg);
        move(cursor_row - top_row, cursor_col);
    } else {
        move(cursor_row - top_row, cursor_col);
    }

    refresh();
}

static void vi_editor(const char *path) {
    char lines[VI_MAX_LINES][VI_LINE_MAX];
    int line_count = 0;

    for (int i = 0; i < VI_MAX_LINES; i++) lines[i][0] = '\0';

    uint8_t raw[FS_FILE_MAX];
    size_t raw_len = 0;
    if (fs_read_file(path, raw, sizeof(raw) - 1, &raw_len) == 0) {
        raw[raw_len] = '\0';
        int row = 0, col = 0;
        for (size_t i = 0; i < raw_len && row < VI_MAX_LINES; i++) {
            char c = (char)raw[i];
            if (c == '\r') continue;
            if (c == '\n') {
                lines[row][col] = '\0';
                row++;
                col = 0;
            } else if (col + 1 < VI_LINE_MAX) {
                lines[row][col++] = c;
                lines[row][col] = '\0';
            }
        }
        line_count = (col > 0 || row == 0) ? (row + 1) : row;
    } else {
        line_count = 1;
    }

    int cursor_row = 0;
    int cursor_col = 0;
    int top_row = 0;
    int insert_mode = 0;
    int cmd_mode = 0;
    char cmd_buf[32];
    size_t cmd_len = 0;
    cmd_buf[0] = '\0';
    char status_msg[64] = "i:insert  h/j/k/l:move  dd:del  :w/:q/:wq";
    int prev_d = 0;

    initscr();
    vi_render(lines, line_count, top_row, cursor_row, cursor_col,
              insert_mode, cmd_mode, cmd_buf, status_msg, path);

    for (;;) {
        char c;
        if (!getch_nonblock(&c)) {
            __asm__ volatile ("pause");
            continue;
        }
        if (c == '\r') c = '\n';

        if (cmd_mode) {
            if (c == 27 || c == 3) {
                cmd_mode = 0;
                cmd_len = 0;
                cmd_buf[0] = '\0';
                k_strcpy(status_msg, "", sizeof(status_msg));
            } else if (c == '\n') {
                cmd_buf[cmd_len] = '\0';
                if (k_streq(cmd_buf, "q")) {
                    endwin();
                    return;
                }
                if (k_streq(cmd_buf, "w") || k_streq(cmd_buf, "wq")) {
                    char out[FS_FILE_MAX];
                    size_t pos = 0;
                    for (int i = 0; i < line_count; i++) {
                        for (size_t j = 0; lines[i][j] && pos + 1 < sizeof(out); j++) {
                            out[pos++] = lines[i][j];
                        }
                        if (pos + 1 < sizeof(out)) out[pos++] = '\n';
                    }
                    if (fs_write_file(path, (const uint8_t *)out, pos, 0) < 0) {
                        k_strcpy(status_msg, "vi: write failed", sizeof(status_msg));
                    } else {
                        k_strcpy(status_msg, "vi: saved", sizeof(status_msg));
                        if (k_streq(cmd_buf, "wq")) {
                            endwin();
                            return;
                        }
                    }
                } else {
                    k_strcpy(status_msg, "unknown command", sizeof(status_msg));
                }
                cmd_mode = 0;
                cmd_len = 0;
                cmd_buf[0] = '\0';
            } else if (c == '\b' || c == 0x7F) {
                if (cmd_len > 0) {
                    cmd_buf[--cmd_len] = '\0';
                }
            } else if (cmd_len + 1 < sizeof(cmd_buf)) {
                cmd_buf[cmd_len++] = c;
                cmd_buf[cmd_len] = '\0';
            }
        } else if (insert_mode) {
            if (c == 27 || c == 3) {
                insert_mode = 0;
                k_strcpy(status_msg, "", sizeof(status_msg));
            } else if (c == '\n') {
                if (line_count < VI_MAX_LINES) {
                    cursor_row++;
                    for (int i = line_count; i > cursor_row; i--) {
                        k_strcpy(lines[i], lines[i - 1], VI_LINE_MAX);
                    }
                    const char *src = lines[cursor_row - 1];
                    size_t old_len = k_strlen(src);
                    if ((size_t)cursor_col < old_len) {
                        k_strcpy(lines[cursor_row], src + cursor_col, VI_LINE_MAX);
                        lines[cursor_row - 1][cursor_col] = '\0';
                    } else {
                        lines[cursor_row][0] = '\0';
                    }
                    cursor_col = 0;
                    line_count++;
                }
            } else if (c == '\b' || c == 0x7F) {
                size_t len = k_strlen(lines[cursor_row]);
                if (cursor_col > 0 && (size_t)cursor_col <= len) {
                    for (size_t i = (size_t)cursor_col - 1; i < len; i++) {
                        lines[cursor_row][i] = lines[cursor_row][i + 1];
                    }
                    cursor_col--;
                }
            } else {
                size_t len = k_strlen(lines[cursor_row]);
                if (len + 1 < VI_LINE_MAX) {
                    for (size_t i = len + 1; i > (size_t)cursor_col; i--) {
                        lines[cursor_row][i] = lines[cursor_row][i - 1];
                    }
                    lines[cursor_row][cursor_col] = c;
                    cursor_col++;
                }
            }
        } else {
            if (c == 'i') {
                insert_mode = 1;
                prev_d = 0;
                k_strcpy(status_msg, "", sizeof(status_msg));
            } else if (c == ':') {
                cmd_mode = 1;
                cmd_len = 0;
                cmd_buf[0] = '\0';
                prev_d = 0;
                k_strcpy(status_msg, "", sizeof(status_msg));
            } else if (c == 'j') {
                if (cursor_row + 1 < line_count) cursor_row++;
                prev_d = 0;
            } else if (c == 'k') {
                if (cursor_row > 0) cursor_row--;
                prev_d = 0;
            } else if (c == 'l') {
                size_t len = k_strlen(lines[cursor_row]);
                if ((size_t)cursor_col < len) cursor_col++;
                prev_d = 0;
            } else if (c == 'h') {
                if (cursor_col > 0) cursor_col--;
                prev_d = 0;
            } else if (c == 'd') {
                if (prev_d) {
                    if (line_count > 1) {
                        for (int i = cursor_row; i + 1 < line_count; i++) {
                            k_strcpy(lines[i], lines[i + 1], VI_LINE_MAX);
                        }
                        line_count--;
                        if (cursor_row >= line_count) cursor_row = line_count - 1;
                    } else {
                        lines[0][0] = '\0';
                    }
                    cursor_col = 0;
                    prev_d = 0;
                    k_strcpy(status_msg, "line deleted", sizeof(status_msg));
                } else {
                    prev_d = 1;
                }
            }
        }

        size_t cur_len = k_strlen(lines[cursor_row]);
        if ((size_t)cursor_col > cur_len) cursor_col = (int)cur_len;

        int view_rows = CURSES_ROWS - 2;
        if (cursor_row < top_row) top_row = cursor_row;
        if (cursor_row >= top_row + view_rows) top_row = cursor_row - view_rows + 1;

        vi_render(lines, line_count, top_row, cursor_row, cursor_col,
                  insert_mode, cmd_mode, cmd_buf, status_msg, path);
    }
}

static int shell_exec_stage(char *stage, int *should_halt) {
    char *argv[SHELL_ARGV_MAX];
    int argc = shell_split(stage, argv, SHELL_ARGV_MAX);
    if (argc == 0) return 0;

    if (k_streq(argv[0], "help")) {
        out_puts("built-ins: help, clear, echo, cat, vi, pkg, desktop, about, halt, chsh, ls, touch, mkdir, cd, rm\n");
        return 0;
    }
    if (k_streq(argv[0], "pkg")) {
        if (argc < 2 || k_streq(argv[1], "list")) {
            pkg_list(out_puts);
            return 0;
        }
        if (k_streq(argv[1], "install")) {
            if (argc < 3) {
                out_puts("usage: pkg install <name>\n");
                return 1;
            }
            return pkg_install(argv[2], out_puts) == 0 ? 0 : 1;
        }
        if (k_streq(argv[1], "remove")) {
            if (argc < 3) {
                out_puts("usage: pkg remove <name>\n");
                return 1;
            }
            return pkg_remove(argv[2], out_puts) == 0 ? 0 : 1;
        }
        out_puts("usage: pkg <list|install|remove> [name]\n");
        return 1;
    }
    if (k_streq(argv[0], "desktop")) {
        if (!pkg_is_installed("desktop")) {
            out_puts("desktop not installed; run: pkg install desktop\n");
            return 1;
        }
        desktop_run();
        return 0;
    }
    if (k_streq(argv[0], "clear")) {
        vga_clear();
        return 0;
    }
    if (k_streq(argv[0], "echo")) {
        int redir_idx = -1;
        for (int i = 1; i < argc; i++) {
            if (k_streq(argv[i], ">")) {
                redir_idx = i;
                break;
            }
        }
        if (redir_idx >= 0) {
            if (redir_idx + 1 >= argc) {
                out_puts("echo: missing redirect target\n");
                return 1;
            }
            char out_buf[FS_FILE_MAX];
            size_t pos = 0;
            for (int i = 1; i < redir_idx; i++) {
                if (i > 1 && pos + 1 < sizeof(out_buf)) out_buf[pos++] = ' ';
                const char *s = argv[i];
                for (size_t j = 0; s[j] && pos + 1 < sizeof(out_buf); j++) out_buf[pos++] = s[j];
            }
            if (pos + 1 < sizeof(out_buf)) out_buf[pos++] = '\n';
            if (fs_write_file(argv[redir_idx + 1], (const uint8_t *)out_buf, pos, 0) < 0) {
                out_puts("echo: write failed\n");
                return 1;
            }
            return 0;
        }
        for (int i = 1; i < argc; i++) {
            if (i > 1) out_putc(' ');
            out_puts(argv[i]);
        }
        if (argc == 1 && pipe_read_active) {
            while (pipe_read_pos < pipe_len) out_putc(pipe_buf[pipe_read_pos++]);
        }
        out_putc('\n');
        return 0;
    }
    if (k_streq(argv[0], "cat")) {
        if (argc >= 2) {
            uint8_t buf[FS_FILE_MAX];
            size_t n = 0;
            if (fs_read_file(argv[1], buf, sizeof(buf) - 1, &n) < 0) {
                out_puts("cat: failed\n");
                return 1;
            }
            for (size_t i = 0; i < n; i++) out_putc((char)buf[i]);
            if (n == 0 || buf[n - 1] != '\n') out_putc('\n');
            return 0;
        }
        if (pipe_read_active) {
            while (pipe_read_pos < pipe_len) out_putc(pipe_buf[pipe_read_pos++]);
            return 0;
        }
        out_puts("usage: cat <file>\n");
        return 1;
    }
    if (k_streq(argv[0], "vi")) {
        if (argc < 2) {
            out_puts("usage: vi <file>\n");
            return 1;
        }
        vi_editor(argv[1]);
        return 0;
    }
    if (k_streq(argv[0], "about")) {
        out_puts("freestanding x86 multiboot kernel + shell/ REPL + ramfs\n");
        return 0;
    }
    if (k_streq(argv[0], "chsh")) {
        if (argc < 2) {
            out_puts("usage: chsh <default|custom>\n");
            return 1;
        }
        if (k_streq(argv[1], "default")) {
            out_puts("already in default shell\n");
            return 0;
        }
        if (k_streq(argv[1], "custom")) {
            custom_shell_run();
            return 0;
        }
        out_puts("unknown shell: ");
        out_puts(argv[1]);
        out_putc('\n');
        return 1;
    }
    if (k_streq(argv[0], "ls")) {
        int show_all = 0;
        const char *target_path = NULL;
        for (int i = 1; i < argc; i++) {
            if (k_streq(argv[i], "-a") || k_streq(argv[i], "--all")) {
                show_all = 1;
            } else if (!target_path) {
                target_path = argv[i];
            } else {
                out_puts("usage: ls [-a] [path]\n");
                return 1;
            }
        }
        int dir = -1;
        if (fs_resolve_dir(target_path, &dir) < 0) {
            out_puts("ls: no such directory\n");
            return 1;
        }
        if (show_all) out_puts("./\n../\n");
        for (size_t i = 0, nmax = fs_max_nodes(); i < nmax; i++) {
            const fs_node_t *n = fs_get_node(i);
            if (!n || !n->used || n->parent != dir) continue;
            if (!show_all && n->name[0] == '.') continue;
            out_puts(n->name);
            if (n->is_dir) out_putc('/');
            out_putc('\n');
        }
        return 0;
    }
    if (k_streq(argv[0], "touch")) {
        if (argc < 2 || fs_touch(argv[1]) < 0) {
            out_puts("touch: failed\n");
            return 1;
        }
        return 0;
    }
    if (k_streq(argv[0], "mkdir")) {
        if (argc < 2 || fs_mkdir(argv[1]) < 0) {
            out_puts("mkdir: failed\n");
            return 1;
        }
        return 0;
    }
    if (k_streq(argv[0], "cd")) {
        const char *target = (argc >= 2) ? argv[1] : "~";
        if (fs_chdir(target) < 0) {
            out_puts("cd: no such directory\n");
            return 1;
        }
        return 0;
    }
    if (k_streq(argv[0], "rm")) {
        if (argc < 2 || fs_remove(argv[1]) < 0) {
            out_puts("rm: failed (missing or non-empty dir)\n");
            return 1;
        }
        return 0;
    }
    if (k_streq(argv[0], "halt")) {
        out_puts("halting cpu.\n");
        __asm__ volatile ("cli");
        for (;;) __asm__ volatile ("hlt");
        *should_halt = 1;
        return 0;
    }

    out_puts("unknown command: ");
    out_puts(argv[0]);
    out_puts(" (try 'help')\n");
    return 1;
}

static int shell_exec_pipeline(char *chain_cmd, int *should_halt) {
    char *stages[8];
    int stage_count = 0;
    char *p = chain_cmd;
    int in_single = 0;

    stages[stage_count++] = p;
    while (*p && stage_count < 8) {
        if (*p == '\'') in_single = !in_single;
        if (!in_single && *p == '|') {
            *p = '\0';
            stages[stage_count++] = p + 1;
        }
        p++;
    }

    int status = 0;
    pipe_read_active = 0;
    pipe_read_pos = 0;

    for (int i = 0; i < stage_count; i++) {
        int has_next = (i + 1 < stage_count);
        pipe_capture = has_next;
        if (has_next) {
            pipe_len = 0;
            pipe_buf[0] = '\0';
        }

        status = shell_exec_stage(stages[i], should_halt);
        if (*should_halt) return status;

        if (has_next) {
            pipe_capture = 0;
            pipe_read_active = 1;
            pipe_read_pos = 0;
        } else {
            pipe_read_active = 0;
        }
    }
    return status;
}

static int shell_exec(char *line) {
    int should_halt = 0;
    char *p = line;
    int in_single = 0;
    int status = 0;

    for (;;) {
        char *seg_start = p;
        char *op = NULL;

        while (*p) {
            if (*p == '\'') in_single = !in_single;
            if (!in_single && p[0] == '&' && p[1] == '&') {
                op = p;
                *p = '\0';
                p += 2;
                break;
            }
            p++;
        }

        status = shell_exec_pipeline(seg_start, &should_halt);
        if (should_halt) return 1;
        if (!op) break;
        if (status != 0) break;
    }

    return 0;
}

static void print_prompt(void) {
    char cwd[128];
    fs_pwd(cwd, sizeof(cwd));
    kputs(cwd);
    kputs(" > ");
}

void shell_run(void) {
    char buf[SHELL_LINE_MAX];
    size_t len = 0;

    pkg_init();
    kputs("shell ready. type 'help'.\n");
    print_prompt();

    for (;;) {
        char c;
        if (!try_getc(&c)) {
            __asm__ volatile ("pause");
            continue;
        }
        if (c == '\r') c = '\n';

        if (c == '\b' || c == 0x7F) {
            if (len > 0) {
                len--;
                kputs("\b \b");
            }
            continue;
        }

        if (c == '\n') {
            kputc('\n');
            buf[len] = '\0';
            if (shell_exec(buf)) return;
            len = 0;
            print_prompt();
            continue;
        }

        if (len + 1 < SHELL_LINE_MAX) {
            buf[len++] = c;
            kputc(c);
        }
    }
}