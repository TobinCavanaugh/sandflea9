#include "sfu.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <wasi/api.h>

const char *sfu_prog = "app";

void sfu_init(const char *name) { sfu_prog = name; }

static void vmsg(const char *fmt, va_list ap)
{
    fflush(stdout);
    fprintf(stderr, "%s: ", sfu_prog);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
}

void sfu_warn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vmsg(fmt, ap);
    va_end(ap);
}

_Noreturn void sfu_die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vmsg(fmt, ap);
    va_end(ap);
    exit(1);
}

_Noreturn void sfu_die_code(int code, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vmsg(fmt, ap);
    va_end(ap);
    exit(code);
}

void sfu_warn_errno(const char *path)
{
    sfu_warn("%s: %s", path, strerror(errno));
}

_Noreturn void sfu_usage_error(int code)
{
    fprintf(stderr, "Try '%s --help' for more information.\n", sfu_prog);
    exit(code);
}

int sfu_open_in(const char *path)
{
    if (!path || strcmp(path, "-") == 0)
        return 0;
    int fd = sfu_open(path, O_RDONLY, 0);
    if (fd < 0)
        sfu_warn_errno(path);
    return fd;
}

void sfu_close_in(int fd)
{
    if (fd > 2)
        close(fd);
}

/* Is fd 0 the interactive keyboard? isatty() is not enough on sandfleaOS:
 * the kernel reports stdin with WASI filetype 5 (SOCKET_DGRAM) instead of 2
 * (CHARACTER_DEVICE), so wasi-libc sees a socket. Treat a character device
 * or a socket as the keyboard; regular files and pipes are not. */
static int stdin_is_keyboard(void)
{
    struct stat st;
    if (isatty(0))
        return 1;
    if (fstat(0, &st) != 0)
        return 0;
    return S_ISCHR(st.st_mode) || S_ISSOCK(st.st_mode);
}

void sfu_rd_init(sfu_rd *r, int fd)
{
    memset(r, 0, sizeof *r);
    r->fd = fd;
    r->tty = (fd == 0 && stdin_is_keyboard());
}

void sfu_rd_free(sfu_rd *r)
{
    free(r->buf);
    free(r->line);
    r->buf = NULL;
    r->line = NULL;
}

/* Refill the buffer. Returns bytes added, 0 at EOF, -1 on error. */
static ssize_t fill(sfu_rd *r)
{
    if (r->eof)
        return 0;
    if (r->pos > 0 && r->pos == r->len)
        r->pos = r->len = 0;
    if (!r->buf) {
        r->cap = 8192;
        r->buf = malloc(r->cap);
        if (!r->buf) {
            errno = ENOMEM;
            r->err = 1;
            return -1;
        }
    }
    if (r->len == r->cap) {
        if (r->pos > 0) {
            memmove(r->buf, r->buf + r->pos, r->len - r->pos);
            r->len -= r->pos;
            r->pos = 0;
        } else {
            unsigned char *nb = realloc(r->buf, r->cap * 2);
            if (!nb) {
                errno = ENOMEM;
                r->err = 1;
                return -1;
            }
            r->buf = nb;
            r->cap *= 2;
        }
    }
    ssize_t n;
    do {
        n = read(r->fd, r->buf + r->len, r->cap - r->len);
    } while (n < 0 && errno == EINTR);
    if (n < 0) {
        r->err = 1;
        return -1;
    }
    if (n == 0) {
        r->eof = 1;
        return 0;
    }
    if (r->tty) {
        unsigned char *eot = memchr(r->buf + r->len, 0x04, (size_t)n);
        if (eot) {
            n = eot - (r->buf + r->len);
            r->eof = 1;
        }
    }
    r->len += (size_t)n;
    return n;
}

static ssize_t take(sfu_rd *r, size_t n, char **line)
{
    if (n + 1 > r->linecap) {
        size_t c = r->linecap ? r->linecap : 256;
        while (c < n + 1)
            c *= 2;
        char *nb = realloc(r->line, c);
        if (!nb) {
            errno = ENOMEM;
            return -2;
        }
        r->line = nb;
        r->linecap = c;
    }
    memcpy(r->line, r->buf + r->pos, n);
    r->line[n] = 0;
    r->pos += n;
    *line = r->line;
    return (ssize_t)n;
}

int sfu_rd_preload(sfu_rd *r)
{
    ssize_t g;
    while ((g = fill(r)) > 0)
        ;
    return g < 0 ? -1 : 0;
}

ssize_t sfu_rd_line(sfu_rd *r, char **line)
{
    size_t scanned = 0; /* bytes after pos already known to hold no '\n' */
    for (;;) {
        if (r->buf) {
            unsigned char *start = r->buf + r->pos;
            unsigned char *nl = memchr(start + scanned, '\n', r->len - r->pos - scanned);
            if (nl)
                return take(r, (size_t)(nl - start) + 1, line);
            scanned = r->len - r->pos;
        }
        ssize_t got = fill(r); /* may move data so pos becomes 0 */
        if (got < 0)
            return -2;
        if (got == 0) {
            if (r->len == r->pos)
                return -1;
            return take(r, r->len - r->pos, line); /* last line, no '\n' */
        }
    }
}

ssize_t sfu_rd_bytes(sfu_rd *r, void *dst, size_t n)
{
    if (r->pos == r->len) {
        ssize_t got = fill(r);
        if (got < 0)
            return -1;
        if (got == 0)
            return 0;
    }
    size_t avail = r->len - r->pos;
    if (n > avail)
        n = avail;
    memcpy(dst, r->buf + r->pos, n);
    r->pos += n;
    return (ssize_t)n;
}

char *sfu_rd_all(sfu_rd *r, size_t *len)
{
    size_t cap = 4096, n = 0;
    char *out = malloc(cap);
    if (!out)
        return NULL;
    for (;;) {
        if (cap - n < 4096) {
            char *nb = realloc(out, cap * 2);
            if (!nb) {
                free(out);
                errno = ENOMEM;
                return NULL;
            }
            out = nb;
            cap *= 2;
        }
        ssize_t got = sfu_rd_bytes(r, out + n, cap - n - 1);
        if (got < 0) {
            free(out);
            return NULL;
        }
        if (got == 0)
            break;
        n += (size_t)got;
    }
    out[n] = 0;
    *len = n;
    return out;
}

int sfu_lines_read(sfu_lines *l, sfu_rd *r)
{
    char *s;
    ssize_t n;
    while ((n = sfu_rd_line(r, &s)) >= 0) {
        int nl = n > 0 && s[n - 1] == '\n';
        size_t len = (size_t)n - (nl ? 1 : 0);
        if (l->len == l->cap) {
            size_t c = l->cap ? l->cap * 2 : 256;
            char **nv = realloc(l->v, c * sizeof *nv);
            size_t *nn = realloc(l->n, c * sizeof *nn);
            if (!nv || !nn) {
                if (nv) l->v = nv;
                if (nn) l->n = nn;
                errno = ENOMEM;
                return -1;
            }
            l->v = nv;
            l->n = nn;
            l->cap = c;
        }
        char *copy = malloc(len + 1);
        if (!copy) {
            errno = ENOMEM;
            return -1;
        }
        memcpy(copy, s, len);
        copy[len] = 0;
        l->v[l->len] = copy;
        l->n[l->len] = len;
        l->len++;
        l->last_nl = nl;
    }
    return n == -2 ? -1 : 0;
}

void sfu_lines_free(sfu_lines *l)
{
    for (size_t i = 0; i < l->len; i++)
        free(l->v[i]);
    free(l->v);
    free(l->n);
    memset(l, 0, sizeof *l);
}

int sfu_parse_count(const char *s, unsigned long long *out, int suffixes)
{
    if (!s || !*s)
        return -1;
    unsigned long long v = 0;
    const char *p = s;
    if (*p < '0' || *p > '9')
        return -1;
    while (*p >= '0' && *p <= '9') {
        unsigned long long d = (unsigned long long)(*p - '0');
        if (v > (~0ULL - d) / 10)
            return -1;
        v = v * 10 + d;
        p++;
    }
    if (*p && suffixes) {
        unsigned long long m = 1;
        switch (*p) {
        case 'b': m = 512; break;
        case 'K': case 'k': m = 1024ULL; break;
        case 'M': m = 1024ULL * 1024; break;
        case 'G': m = 1024ULL * 1024 * 1024; break;
        default: return -1;
        }
        p++;
        if (*p == 'B' && m != 512) /* KB, MB = powers of 1000 */
            return -1;
        if (*p)
            return -1;
        v *= m;
    } else if (*p) {
        return -1;
    }
    *out = v;
    return 0;
}

_Noreturn void sfu_exit(int code)
{
    if (fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "%s: write error: %s\n", sfu_prog, strerror(errno));
        exit(1);
    }
    exit(code);
}

/* Flush stdout and return the exit status for main() to return. Returning
 * (instead of exit()) matters on sandfleaOS: with status 0, wasi-libc's
 * _start then returns normally without calling proc_exit, which the kernel
 * currently reports as "WASM: Call error: proc_exit" even for exit(0). */
int sfu_finish(int code)
{
    if (fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "%s: write error: %s\n", sfu_prog, strerror(errno));
        return 1;
    }
    return code;
}

/* Close an output FILE opened with O_TRUNC. The sandfleaOS kernel ignores
 * O_TRUNC, so if the file used to be longer its old tail survives; detect
 * that (end of file beyond what we wrote) and warn. Returns 0 if OK, -1 on a
 * write/close error (warned), 1 if stale bytes remain (warned). */
int sfu_close_out(FILE *o, const char *name)
{
    if (fflush(o) != 0) { sfu_warn_errno(name); fclose(o); return -1; }
    int fd = fileno(o);
    /* fd_seek(CUR) directly: lseek(fd, 0, SEEK_CUR) lowers to fd_tell,
     * which the kernel does not provide. */
    __wasi_filesize_t pos = 0, end = 0;
    int rc = 0;
    if (__wasi_fd_seek(fd, 0, __WASI_WHENCE_CUR, &pos) == 0 &&
        __wasi_fd_seek(fd, 0, __WASI_WHENCE_END, &end) == 0 && end > pos) {
        sfu_warn("%s: %lld stale bytes remain past the new end (the kernel cannot truncate files yet)",
                 name, (long long)(end - pos));
        rc = 1;
    }
    if (fclose(o) != 0) { sfu_warn_errno(name); return -1; }
    return rc;
}

/* open() that also understands sandfleaOS drive paths. wasi-libc resolves
 * paths against the "/" preopen and strips leading slashes, so libc open()
 * turns "//B/notes.txt" into "B/notes.txt" relative to the current drive.
 * The kernel's path_open resolves "//DRIVE/..." itself (and ignores the dir
 * fd), so pass such paths through to path_open on preopen fd 3 unchanged.
 * Anything else, or if that fails (e.g. on a host runtime), uses open(). */
int sfu_open(const char *path, int flags, int mode)
{
    if (path[0] == '/' && path[1] == '/' && path[2] && path[2] != '/') {
        __wasi_oflags_t of = 0;
        __wasi_fdflags_t ff = 0;
        if (flags & O_CREAT) of |= __WASI_OFLAGS_CREAT;
        if (flags & O_TRUNC) of |= __WASI_OFLAGS_TRUNC;
        if (flags & O_EXCL) of |= __WASI_OFLAGS_EXCL;
        if (flags & O_APPEND) ff |= __WASI_FDFLAGS_APPEND;
        __wasi_fd_t fd;
        if (__wasi_path_open(3, 0, path, of, (__wasi_rights_t)-1, (__wasi_rights_t)-1, ff, &fd) == 0)
            return (int)fd;
    }
    return open(path, flags, mode);
}
