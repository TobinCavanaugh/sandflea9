/* fstest - exercise the sandfleaOS file system through raw WASI calls.
 *
 *   wasm ostest/fstest.wasm [-d DIR] [-k] [ONLY]
 *
 * DIR is where scratch files go (default "//B/", the persistent data drive;
 * use "" for the current drive). Every run uses a fresh random tag in the
 * file names because the kernel cannot delete or truncate files yet.
 * ONLY limits the run to checks whose id starts with that prefix (e.g. "F3").
 * -k keeps going after a check that may have damaged state (default too).
 *
 * Raw __wasi_* calls are used on purpose so wasi-libc can't paper over
 * kernel behaviour. Output: one PASS/FAIL/KNOWN/SKIP line per check, exit 1
 * if anything FAILed. KNOWN = already filed upstream.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <wasi/api.h>
#include "sft.h"

#define DIRFD 3 /* the kernel ignores dir_fd; on a host runtime this is the preopen */
#define RIGHTS ((__wasi_rights_t)((1ull << 29) - 1)) /* all preview1 rights */
#pragma clang diagnostic ignored "-Wunused-result"

static char dir[200] = "//B/";
static char tag[16];

static void mkpath(char *out, size_t n, const char *name)
{
    snprintf(out, n, "%sft%s_%s", dir, tag, name);
}

static __wasi_errno_t popen_(const char *path, __wasi_oflags_t of, __wasi_fdflags_t ff, __wasi_fd_t *fd)
{
    return __wasi_path_open(DIRFD, 0, path, of, RIGHTS, RIGHTS, ff, fd);
}

static long wr(__wasi_fd_t fd, const void *p, size_t n)
{
    __wasi_ciovec_t iov = { p, n };
    __wasi_size_t done = 0;
    __wasi_errno_t e = __wasi_fd_write(fd, &iov, 1, &done);
    return e ? -(long)e : (long)done;
}

static long rd(__wasi_fd_t fd, void *p, size_t n)
{
    __wasi_iovec_t iov = { p, n };
    __wasi_size_t done = 0;
    __wasi_errno_t e = __wasi_fd_read(fd, &iov, 1, &done);
    return e ? -(long)e : (long)done;
}

/* read until n bytes or EOF/error */
static long rd_full(__wasi_fd_t fd, void *p, size_t n)
{
    size_t got = 0;
    while (got < n) {
        long r = rd(fd, (char *)p + got, n - got);
        if (r < 0) return got ? (long)got : r;
        if (r == 0) break;
        got += (size_t)r;
    }
    return (long)got;
}

static long long seek(__wasi_fd_t fd, long long off, int whence)
{
    __wasi_filesize_t pos = 0;
    __wasi_errno_t e = __wasi_fd_seek(fd, off, (__wasi_whence_t)whence, &pos);
    return e ? -(long long)e : (long long)pos;
}

static long long fsize(__wasi_fd_t fd)
{
    __wasi_filestat_t st;
    __wasi_errno_t e = __wasi_fd_filestat_get(fd, &st);
    return e ? -(long long)e : (long long)st.size;
}

/* create a file with exactly `content` (fresh name, so no truncation issues) */
static int make_file(const char *path, const void *content, size_t n)
{
    __wasi_fd_t fd;
    if (popen_(path, __WASI_OFLAGS_CREAT, 0, &fd)) return -1;
    long w = wr(fd, content, n);
    __wasi_fd_close(fd);
    return w == (long)n ? 0 : -1;
}

static int read_file(const char *path, void *buf, size_t cap, long *len)
{
    __wasi_fd_t fd;
    if (popen_(path, 0, 0, &fd)) return -1;
    *len = rd_full(fd, buf, cap);
    __wasi_fd_close(fd);
    return 0;
}

static uint8_t pat(size_t i) { return (uint8_t)((i * 131u + (i >> 9) * 7u + 0x5a) & 0xff); }

/* ---------------------------------------------------------------- checks */

static void t_basic(void)
{
    char p[300], buf[64];
    long n;
    mkpath(p, sizeof p, "basic");
    int ok = make_file(p, "hello sandflea\n", 15) == 0;
    sft_check(ok, "F1.1", "create + write 15 bytes", "path_open/write failed");
    ok = ok && read_file(p, buf, sizeof buf, &n) == 0;
    sft_check(ok && n == 15 && memcmp(buf, "hello sandflea\n", 15) == 0,
              "F1.2", "read back identical", "got %ld bytes", ok ? n : -1L);
    __wasi_fd_t fd;
    __wasi_errno_t e = popen_(p, 0, 0, &fd);
    if (!e) {
        sft_check(fsize(fd) == 15, "F1.3", "fd_filestat_get size", "size %lld", fsize(fd));
        __wasi_fd_close(fd);
        n = rd(fd, buf, 4);
        sft_check(n < 0, "F1.4", "read after close fails", "returned %ld", n);
        e = __wasi_fd_close(fd);
        sft_check(e != 0, "F1.5", "second close fails (EBADF)", "returned %d", e);
    }
    char nx[300];
    mkpath(nx, sizeof nx, "does_not_exist");
    e = popen_(nx, 0, 0, &fd);
    sft_check(e == __WASI_ERRNO_NOENT, "F1.6", "open missing file -> ENOENT", "errno %d", e);
}

static void t_seek(void)
{
    char p[300], buf[64];
    mkpath(p, sizeof p, "seek");
    if (make_file(p, "0123456789", 10)) { sft_check(0, "F2", "seek setup", "create failed"); return; }
    __wasi_fd_t fd;
    if (popen_(p, 0, 0, &fd)) { sft_check(0, "F2", "seek setup", "open failed"); return; }
    sft_check(seek(fd, 3, __WASI_WHENCE_SET) == 3, "F2.1", "seek SET 3", "");
    long n = rd(fd, buf, 2);
    sft_check(n == 2 && memcmp(buf, "34", 2) == 0, "F2.2", "read after SET", "n=%ld", n);
    sft_check(seek(fd, 0, __WASI_WHENCE_CUR) == 5, "F2.3", "seek CUR 0 reports 5", "got %lld", seek(fd, 0, __WASI_WHENCE_CUR));
    sft_check(seek(fd, 2, __WASI_WHENCE_CUR) == 7, "F2.4", "seek CUR +2", "");
    sft_check(seek(fd, -2, __WASI_WHENCE_END) == 8, "F2.5", "seek END -2", "got %lld", seek(fd, -2, __WASI_WHENCE_END));
    n = rd(fd, buf, 10);
    sft_check(n == 2 && memcmp(buf, "89", 2) == 0, "F2.6", "read to EOF after END-2", "n=%ld", n);
    n = rd(fd, buf, 10);
    sft_check(n == 0, "F2.7", "read at EOF returns 0", "n=%ld", n);
    long long r = seek(fd, -100, __WASI_WHENCE_SET);
    sft_check(r < 0, "F2.8", "seek to negative offset -> EINVAL", "got %lld", r);
    r = seek(fd, 5000000000LL, __WASI_WHENCE_SET);
    sft_check(r == 5000000000LL || r < 0, "F2.9", "seek beyond 4 GiB is exact or an error (no silent wrap)", "got %lld", r);
    __wasi_fd_close(fd);

    /* write past EOF: gap must read back as zeros */
    mkpath(p, sizeof p, "gap");
    if (popen_(p, __WASI_OFLAGS_CREAT, 0, &fd) == 0) {
        wr(fd, "AB", 2);
        seek(fd, 5000, __WASI_WHENCE_SET);
        wr(fd, "CD", 2);
        long long sz = fsize(fd);
        __wasi_fd_close(fd);
        static char g[5002];
        long len = 0;
        read_file(p, g, sizeof g, &len);
        int zeros = 1;
        for (int i = 2; i < 5000 && i < len; i++) if (g[i]) { zeros = 0; break; }
        sft_check(sz == 5002 && len == 5002 && zeros && memcmp(g + 5000, "CD", 2) == 0,
                  "F2.10", "write after seek past EOF leaves a zero gap", "size %lld, read %ld, zeros %d", sz, len, zeros);
    }
}

static void t_big(void)
{
    /* 1 MiB in odd-sized chunks: crosses direct, single- and double-indirect
     * blocks for 1 KiB ext2 blocks (12 KiB / 268 KiB boundaries). */
    const size_t N = 1u << 20;
    char p[300];
    mkpath(p, sizeof p, "big");
    uint8_t *b = malloc(N), *c = malloc(N);
    if (!b || !c) { sft_skipped("F3", "1 MiB file", "malloc failed"); return; }
    for (size_t i = 0; i < N; i++) b[i] = pat(i);
    __wasi_fd_t fd;
    if (popen_(p, __WASI_OFLAGS_CREAT, 0, &fd)) { sft_check(0, "F3.1", "create big file", ""); return; }
    size_t off = 0, chunk = 4093;
    int werr = 0;
    while (off < N) {
        size_t k = N - off < chunk ? N - off : chunk;
        long w = wr(fd, b + off, k);
        if (w != (long)k) { werr = 1; break; }
        off += k;
    }
    sft_check(!werr, "F3.1", "write 1 MiB in 4093-byte chunks", "short write at %zu", off);
    sft_check(fsize(fd) == (long long)N, "F3.2", "size is 1048576", "size %lld", fsize(fd));
    __wasi_fd_close(fd);
    if (popen_(p, 0, 0, &fd)) { sft_check(0, "F3.3", "reopen big file", ""); return; }
    memset(c, 0, N);
    off = 0; chunk = 7919;
    while (off < N) {
        long r = rd(fd, c + off, N - off < chunk ? N - off : chunk);
        if (r <= 0) break;
        off += (size_t)r;
    }
    size_t bad = N;
    for (size_t i = 0; i < N; i++) if (b[i] != c[i]) { bad = i; break; }
    sft_check(off == N && bad == N, "F3.3", "read back 1 MiB in 7919-byte chunks, identical",
              "read %zu, first mismatch at %zu", off, bad);
    /* random-access spot checks across block boundaries */
    static const long offs[] = { 0, 1023, 1024, 12287, 12288, 274431, 274432, 524287, 1048575 };
    int sbad = -1;
    for (unsigned i = 0; i < sizeof offs / sizeof offs[0]; i++) {
        uint8_t x = 0;
        if (seek(fd, offs[i], __WASI_WHENCE_SET) != offs[i] || rd(fd, &x, 1) != 1 || x != pat((size_t)offs[i])) { sbad = (int)offs[i]; break; }
    }
    sft_check(sbad < 0, "F3.4", "single-byte reads at block boundaries", "mismatch at %d", sbad);
    __wasi_fd_close(fd);
    /* overwrite in the middle across a block boundary */
    if (popen_(p, 0, 0, &fd) == 0) {
        seek(fd, 12280, __WASI_WHENCE_SET);
        wr(fd, "XXXXXXXXXXXXXXXX", 16);
        long long sz = fsize(fd);
        seek(fd, 12278, __WASI_WHENCE_SET);
        uint8_t m[20];
        long r = rd(fd, m, 20);
        int ok = r == 20 && m[0] == pat(12278) && m[1] == pat(12279) && memcmp(m + 2, "XXXXXXXXXXXXXXXX", 16) == 0
                 && m[18] == pat(12296) && m[19] == pat(12297);
        sft_check(ok && sz == (long long)N, "F3.5", "overwrite 16 bytes across a block boundary in place", "r=%ld size=%lld", r, sz);
        __wasi_fd_close(fd);
    }
    free(b); free(c);
}

static void t_oflags(void)
{
    char p[300], buf[64];
    long n = 0;
    __wasi_fd_t fd;
    mkpath(p, sizeof p, "trunc");
    make_file(p, "0123456789ABCDEF", 16);
    if (popen_(p, __WASI_OFLAGS_TRUNC, 0, &fd) == 0) {
        long long sz = fsize(fd);
        wr(fd, "xy", 2);
        __wasi_fd_close(fd);
        read_file(p, buf, sizeof buf, &n);
        sft_known_check(sz == 0 && n == 2, "path_open oflags issue", "F4.1", "O_TRUNC empties the file",
                        "size after open %lld, after writing 2 bytes %ld", sz, n);
    }
    __wasi_errno_t e = popen_(p, __WASI_OFLAGS_CREAT | __WASI_OFLAGS_EXCL, 0, &fd);
    if (!e) __wasi_fd_close(fd);
    sft_known_check(e == __WASI_ERRNO_EXIST, "path_open oflags issue", "F4.2", "O_CREAT|O_EXCL on existing file -> EEXIST", "errno %d", e);
    e = popen_(p, __WASI_OFLAGS_DIRECTORY, 0, &fd);
    if (!e) __wasi_fd_close(fd);
    sft_known_check(e == __WASI_ERRNO_NOTDIR, "path_open oflags issue", "F4.3", "O_DIRECTORY on regular file -> ENOTDIR", "errno %d", e);

    mkpath(p, sizeof p, "append");
    make_file(p, "one\n", 4);
    if (popen_(p, 0, __WASI_FDFLAGS_APPEND, &fd) == 0) {
        wr(fd, "two\n", 4);
        __wasi_fd_close(fd);
        n = 0;
        read_file(p, buf, sizeof buf, &n);
        buf[n > 0 ? n : 0] = 0;
        sft_known_check(n == 8 && memcmp(buf, "one\ntwo\n", 8) == 0, "APPEND fdflag issue", "F4.4",
                        "APPEND fdflag writes at end", "file is %ld bytes: \"%.*s\"", n, (int)(n > 0 ? n : 0), buf);
    }
    /* fd_fdstat_get should report the APPEND flag back */
    if (popen_(p, 0, __WASI_FDFLAGS_APPEND, &fd) == 0) {
        __wasi_fdstat_t st;
        e = __wasi_fd_fdstat_get(fd, &st);
        sft_known_check(!e && (st.fs_flags & __WASI_FDFLAGS_APPEND), "APPEND fdflag issue", "F4.5",
                        "fd_fdstat_get reports APPEND", "errno %d flags 0x%x", e, e ? 0 : st.fs_flags);
        __wasi_fd_close(fd);
    }
}

static void t_handles(void)
{
    char p[300], buf[64];
    mkpath(p, sizeof p, "two");
    make_file(p, "abcd", 4);
    __wasi_fd_t a, b;
    if (popen_(p, 0, 0, &a) || popen_(p, 0, 0, &b)) { sft_check(0, "F5", "two handles setup", ""); return; }
    seek(a, 0, __WASI_WHENCE_END);
    wr(a, "efgh", 4);
    long long sb = fsize(b);
    seek(b, 0, __WASI_WHENCE_SET);
    long n = rd_full(b, buf, sizeof buf);
    sft_check(sb == 8 && n == 8 && memcmp(buf, "abcdefgh", 8) == 0, "F5.1",
              "second handle sees data appended through the first", "size via b %lld, read %ld", sb, n);
    __wasi_fd_close(a);
    __wasi_fd_close(b);
    long len = 0;
    read_file(p, buf, sizeof buf, &len);
    sft_check(len == 8, "F5.2", "size persists after close/reopen", "read %ld", len);

    /* handle exhaustion: open until failure, then everything must recover */
    static __wasi_fd_t fds[600];
    int count = 0;
    __wasi_errno_t e = 0;
    while (count < 600) {
        e = popen_(p, 0, 0, &fds[count]);
        if (e) break;
        count++;
    }
    sft_note("opened %d handles before failure (errno %d)", count, e);
    sft_check(count < 600 ? (e == __WASI_ERRNO_MFILE || e == __WASI_ERRNO_NFILE) : 1, "F5.3",
              "handle exhaustion fails with EMFILE/ENFILE", "errno %d after %d", e, count);
    int bad = 0;
    for (int i = 0; i < count; i++) {
        if (seek(fds[i], 1, __WASI_WHENCE_SET) != 1) bad++;
        if (__wasi_fd_close(fds[i])) bad++;
    }
    sft_check(bad == 0, "F5.4", "every open handle usable and closable", "%d errors", bad);
    __wasi_fd_t x;
    e = popen_(p, 0, 0, &x);
    if (!e) __wasi_fd_close(x);
    sft_check(e == 0, "F5.5", "open works again after closing all", "errno %d", e);
}

static void t_names(void)
{
    char p[600], q[600];
    __wasi_fd_t fd;
    __wasi_errno_t e;
    /* ext2 allows 255-byte names; the kernel copies at most 250 path bytes */
    char name[300];
    memset(name, 'n', 270);
    name[270] = 0;
    snprintf(p, sizeof p, "%sft%s_%s", dir, tag, name);         /* > 250 bytes */
    size_t plen = strlen(p);
    e = popen_(p, __WASI_OFLAGS_CREAT, 0, &fd);
    if (!e) { wr(fd, "L", 1); __wasi_fd_close(fd); }
    snprintf(q, sizeof q, "%.250s", p);                          /* first 250 bytes */
    __wasi_errno_t e2 = popen_(q, 0, 0, &fd);
    if (!e2) __wasi_fd_close(fd);
    sft_check(!(e == 0 && e2 == 0), "F6.1", "a path over 250 bytes is not silently truncated",
              "creating a %zu-byte path succeeded and the 250-byte prefix opens the same file", plen);

    static const char *odd[] = { "with space", "dots..txt", ".hidden", "utf8_\xc3\xa9\xe2\x82\xac", "UPPER_lower", "x" };
    for (unsigned i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        char id[16];
        snprintf(id, sizeof id, "F6.%u", i + 2);
        mkpath(p, sizeof p, odd[i]);
        char c[32] = {0};
        long n = 0;
        int ok = make_file(p, odd[i], strlen(odd[i])) == 0 && read_file(p, c, sizeof c, &n) == 0
                 && n == (long)strlen(odd[i]) && memcmp(c, odd[i], (size_t)n) == 0;
        char what[64];
        snprintf(what, sizeof what, "odd name '%s' round-trips", odd[i]);
        sft_check(ok, id, what, "n=%ld", n);
    }
    snprintf(p, sizeof p, "%snodir_%s/f.txt", dir, tag);
    e = popen_(p, __WASI_OFLAGS_CREAT, 0, &fd);
    if (!e) __wasi_fd_close(fd);
    sft_check(e == __WASI_ERRNO_NOENT, "F6.8", "create in a missing directory -> ENOENT", "errno %d", e);
    e = popen_("", 0, 0, &fd);
    if (!e) __wasi_fd_close(fd);
    sft_check(e != 0, "F6.9", "empty path is rejected", "opened fd %d", e ? -1 : (int)fd);
}

/* F8: descriptor numbering. The preopened directory must keep its own fd;
 * a regular file must never share a number with it. */
static void t_fdnums(void)
{
    char p[300];
    mkpath(p, sizeof p, "fdn");
    make_file(p, "0123456789", 10);
    __wasi_fd_t fd;
    if (popen_(p, 0, 0, &fd)) { sft_check(0, "F8", "open", ""); return; }
    __wasi_prestat_t ps;
    __wasi_fdstat_t st;
    int is_pre = __wasi_fd_prestat_get(fd, &ps) == 0;
    __wasi_fd_fdstat_get(fd, &st);
    sft_note("opened file got fd %u", (unsigned)fd);
    sft_check(!is_pre, "F8.1", "an opened file's fd is not also reported as the preopen", "fd %u answers fd_prestat_get as a preopened dir", (unsigned)fd);
    sft_check(st.fs_filetype == __WASI_FILETYPE_REGULAR_FILE, "F8.2", "fd_fdstat_get on an opened file says REGULAR_FILE", "filetype %d on fd %u", st.fs_filetype, (unsigned)fd);
    sft_check(fsize(fd) == 10, "F8.3", "fd_filestat_get on it reports size 10", "size %lld on fd %u", fsize(fd), (unsigned)fd);
    __wasi_fd_close(fd);
    uint8_t b[4];
    __wasi_iovec_t iov = { b, 4 };
    __wasi_size_t n = 99;
    __wasi_errno_t e = __wasi_fd_read(fd, &iov, 1, &n);
    sft_check(e == __WASI_ERRNO_BADF, "F8.4", "fd_read on a closed fd -> EBADF", "errno %d nread %u", e, (unsigned)n);
    __wasi_ciovec_t ciov = { b, 4 };
    e = __wasi_fd_write(fd, &ciov, 1, &n);
    sft_check(e == __WASI_ERRNO_BADF, "F8.5", "fd_write on a closed fd -> EBADF", "errno %d", e);
    e = __wasi_fd_read(77, &iov, 1, &n);
    sft_check(e == __WASI_ERRNO_BADF, "F8.6", "fd_read on a never-opened fd 77 -> EBADF", "errno %d nread %u", e, (unsigned)n);
}

static void t_crossdrive(void)
{
    /* File on the current drive, then a file on drive B, then read the first. */
    if (strncmp(dir, "//", 2) != 0) { sft_skipped("F7", "cross-drive", "needs -d //X/"); return; }
    char pa[300], pb[300];
    snprintf(pa, sizeof pa, "ft%s_local.txt", tag);
    mkpath(pb, sizeof pb, "remote.txt");
    static char content[3000];
    for (int i = 0; i < 3000; i++) content[i] = (char)('a' + i % 26);
    if (make_file(pa, content, sizeof content) || make_file(pb, "remote", 6)) {
        sft_skipped("F7", "cross-drive", "setup failed (current drive read-only?)");
        return;
    }
    __wasi_fd_t a, b;
    popen_(pa, 0, 0, &a);
    popen_(pb, 0, 0, &b);
    static char got[3000];
    long n = rd_full(a, got, sizeof got);
    __wasi_fd_close(a);
    __wasi_fd_close(b);
    sft_known_check(n == 3000 && memcmp(got, content, 3000) == 0, "#2", "F7.1",
                    "read a current-drive file after opening a //B/ file", "read %ld bytes, %s", n,
                    n == 3000 ? "content differs" : "short");
}

static void usage(void)
{
    puts("usage: fstest [-d DIR] [ONLY]\n"
         "  Exercise the file system via raw WASI calls; PASS/FAIL/KNOWN per check.\n"
         "  -d DIR   scratch directory prefix (default //B/; \"\" = current drive)\n"
         "  ONLY     run only checks whose id starts with this (F1..F7)");
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc) snprintf(dir, sizeof dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(); return 0; }
        else sft_only = argv[i];
    }
    uint8_t r[3];
    __wasi_random_get(r, sizeof r);
    snprintf(tag, sizeof tag, "%02x%02x%02x", r[0], r[1], r[2]);
    printf("fstest: dir '%s', tag %s\n", dir, tag);
    if (sft_want("F1")) t_basic();
    if (sft_want("F2")) t_seek();
    if (sft_want("F3")) t_big();
    if (sft_want("F4")) t_oflags();
    if (sft_want("F5")) t_handles();
    if (sft_want("F6")) t_names();
    if (sft_want("F7")) t_crossdrive();
    if (sft_want("F8")) t_fdnums();
    return sft_done("fstest");
}
