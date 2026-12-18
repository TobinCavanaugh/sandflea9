/* sfu.h - small shared helpers for the sandflea coreutils-style apps.
 *
 * Linked into every app by apps/Makefile (every .c file in apps/lib). Plain wasi-libc C;
 * nothing here is sandflea-specific except the stdin note below.
 *
 * stdin on sandfleaOS: fd 0 is the foreground keyboard. The kernel echoes
 * what you type and returns one line per read; there are no pipes yet.
 * The kernel never reports EOF on fd 0, so when stdin is a terminal the
 * reader treats Ctrl-D (0x04) as end of input, like a Unix tty does.
 */
#ifndef SFU_H
#define SFU_H

#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>

extern const char *sfu_prog;

/* Set the program name used in messages. */
void sfu_init(const char *name);

/* "prog: message" on stderr. die() exits with status 1 (or `code`). */
void sfu_warn(const char *fmt, ...);
_Noreturn void sfu_die(const char *fmt, ...);
_Noreturn void sfu_die_code(int code, const char *fmt, ...);
/* "prog: path: strerror(errno)" */
void sfu_warn_errno(const char *path);

/* Print "Try 'prog --help'" and exit 1 (or the given code). */
_Noreturn void sfu_usage_error(int code);

/* Open a file for reading. NULL or "-" means stdin (fd 0).
 * Returns -1 (after printing a warning) on error. */
int sfu_open_in(const char *path);
void sfu_close_in(int fd);

/* Buffered reader over a raw fd. Uses read(2) directly (one iovec per call),
 * which matters on sandflea where a multi-iovec read of the keyboard blocks
 * once per iovec. */
typedef struct {
    int fd;
    int tty;          /* fd 0 and a terminal: honour Ctrl-D as EOF */
    int eof;
    int err;
    unsigned char *buf;
    size_t pos, len, cap;
    char *line;
    size_t linecap;
} sfu_rd;

void sfu_rd_init(sfu_rd *r, int fd);
void sfu_rd_free(sfu_rd *r);
/* Next line, including its trailing '\n' if present. Returns the length,
 * -1 at end of input, -2 on read error (errno set). The line buffer is owned
 * by the reader and NUL-terminated (lines may still contain NUL bytes). */
ssize_t sfu_rd_line(sfu_rd *r, char **line);
/* Read the rest of the input into the buffer now (then the fd can be closed
 * safely); later sfu_rd_* calls are served from memory. 0 ok, -1 error. */
int sfu_rd_preload(sfu_rd *r);
/* Up to n raw bytes. Returns count, 0 at end, -1 on error. */
ssize_t sfu_rd_bytes(sfu_rd *r, void *dst, size_t n);
/* Whole remaining stream into a malloc'd buffer (NUL-terminated). NULL on error. */
char *sfu_rd_all(sfu_rd *r, size_t *len);

/* Growable array of lines (for sort, tac, tail). */
typedef struct {
    char **v;     /* each line WITHOUT its '\n', NUL-terminated */
    size_t *n;    /* length of each line */
    size_t len, cap;
    int last_nl;  /* did the final line end with '\n'? */
} sfu_lines;

/* Append all lines of r to l. Returns 0, or -1 on read error. */
int sfu_lines_read(sfu_lines *l, sfu_rd *r);
void sfu_lines_free(sfu_lines *l);

/* Parse a non-negative decimal (optionally with K/M/G binary suffix if
 * `suffixes`). Returns 0 on success. */
int sfu_parse_count(const char *s, unsigned long long *out, int suffixes);

/* Flush stdout and exit with `code`, turning a write error into status 1. */
_Noreturn void sfu_exit(int code);
/* Use as `return sfu_finish(rc);` from main(): flushes stdout (write error
 * -> 1) and avoids proc_exit(0) on success; see sfu.c. */
int sfu_finish(int code);
/* open() that passes //DRIVE/... paths to the kernel unchanged (see sfu.c). */
int sfu_open(const char *path, int flags, int mode);
/* fclose() an O_TRUNC output file, warning if stale bytes survived (no
 * O_TRUNC in the kernel). 0 ok, 1 stale tail, -1 error. */
int sfu_close_out(FILE *o, const char *name);

#endif
