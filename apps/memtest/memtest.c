/* memtest - check that host imports validate guest pointers.
 *
 *   wasm ostest/memtest.wasm [ONLY]          safe checks (M1..M6)
 *   wasm ostest/memtest.wasm --overflow CASE  one deliberately hostile call
 *
 * Safe checks pass pointers/lengths that are out of bounds but don't wrap
 * 32-bit arithmetic; a correct kernel returns an error and keeps running.
 *
 * --overflow cases pass ptr+len pairs whose 32-bit sum wraps around, which
 * a naive `ptr + len > mem_size` check accepts. They demonstrate the bug
 * with the smallest possible effect, but the kernel may crash afterwards:
 *   read-wrap    WASI fd_read of a 20-byte file into the last 4 bytes of
 *                linear memory with a wrapped length (writes 16 bytes past
 *                the end if accepted)
 *   envread-wrap legacy env.fd_read, same idea
 *   iovs-wrap    WASI fd_write with iovs_len = 0x20000001 (len*8 wraps to 8)
 *   path-unterm  env.fd_open with a path that runs off the end of memory
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wasi/api.h>
#include "sft.h"
#pragma clang diagnostic ignored "-Wunused-result"

#define IMP(m, n) __attribute__((import_module(m), import_name(n)))
IMP("env", "fd_open") int env_fd_open(uint32_t path);
IMP("env", "fd_read") int env_fd_read(int fd, uint32_t buf, uint32_t count);
IMP("env", "fd_close") int env_fd_close(int fd);

/* raw preview1 imports with integer pointers, so we can pass anything */
IMP("wasi_snapshot_preview1", "fd_write") int w_fd_write(int fd, uint32_t iovs, int n, uint32_t nw);
IMP("wasi_snapshot_preview1", "fd_read") int w_fd_read(int fd, uint32_t iovs, int n, uint32_t nr);
IMP("wasi_snapshot_preview1", "path_open") int w_path_open(int dfd, int dflags, uint32_t path, int plen, int of,
                                                           int64_t rb, int64_t ri, int ff, uint32_t retfd);
IMP("wasi_snapshot_preview1", "args_sizes_get") int w_args_sizes_get(uint32_t argc, uint32_t bufsz);
IMP("wasi_snapshot_preview1", "args_get") int w_args_get(uint32_t argv, uint32_t buf);
IMP("wasi_snapshot_preview1", "random_get") int w_random_get(uint32_t buf, int len);
IMP("wasi_snapshot_preview1", "clock_time_get") int w_clock_time_get(int id, int64_t prec, uint32_t out);
IMP("wasi_snapshot_preview1", "fd_filestat_get") int w_fd_filestat_get(int fd, uint32_t out);
IMP("wasi_snapshot_preview1", "fd_close") int w_fd_close(int fd);

#define P(x) ((uint32_t)(uintptr_t)(x))
static uint32_t memsize(void) { return (uint32_t)__builtin_wasm_memory_size(0) * 65536u; }

static const char *testfile = "a.txt"; /* any readable file on the current drive */

static int open_ro(const char *path)
{
    static uint32_t fd;
    int e = w_path_open(3, 0, P(path), (int)strlen(path), 0, (1ll << 29) - 1, (1ll << 29) - 1, 0, P(&fd));
    return e ? -1 : (int)fd;
}

static void t_grow(void)
{
    uint32_t before = (uint32_t)__builtin_wasm_memory_size(0);
    /* grow to 64 MiB in 1 MiB steps */
    int ok = 1;
    uint32_t pages = before;
    while (pages < 1024) {
        if (__builtin_wasm_memory_grow(0, 16) == (size_t)-1) { ok = 0; break; }
        pages = (uint32_t)__builtin_wasm_memory_size(0);
    }
    sft_check(ok, "M1.1", "memory.grow to 64 MiB", "stopped at %u pages", pages);
    /* new memory must be zero and writable at the very end */
    volatile uint8_t *end = (uint8_t *)(uintptr_t)(memsize() - 1);
    int zero = *end == 0;
    *end = 0xA5;
    sft_check(zero && *end == 0xA5, "M1.2", "last byte of grown memory is zero and writable", "");
    sft_note("memory %u -> %u pages", before, pages);
}

static void t_write(void)
{
    uint32_t M = memsize();
    static __wasi_ciovec_t iov;
    static uint32_t nw;
    iov.buf = (const uint8_t *)(uintptr_t)(M - 4);
    iov.buf_len = 64; /* runs 60 bytes past the end, no wrap */
    nw = 0xdeadbeef;
    int e = w_fd_write(1, P(&iov), 1, P(&nw));
    sft_check(e != 0 || nw == 0, "M2.1", "fd_write iovec past end of memory is rejected", "errno %d, nwritten %u", e, nw);
    e = w_fd_write(1, M - 4, 1, P(&nw));
    sft_check(e != 0, "M2.2", "fd_write iovs array past end -> error", "errno %d", e);
    iov.buf = (const uint8_t *)"";
    iov.buf_len = 0;
    e = w_fd_write(1, P(&iov), 1, M - 2);
    sft_check(e != 0, "M2.3", "fd_write nwritten pointer past end -> error", "errno %d", e);
    e = w_fd_write(1, P(&iov), -1, P(&nw));
    sft_check(1, "M2.4", "fd_write with iovs_len = -1 returns", "errno %d", e);
}

static void t_read(void)
{
    uint32_t M = memsize();
    int fd = open_ro(testfile);
    if (fd < 0) { sft_skipped("M3", "fd_read bounds", "cannot open a.txt (run from drive A root)"); return; }
    static __wasi_iovec_t iov;
    static uint32_t nr;
    iov.buf = (uint8_t *)(uintptr_t)(M - 4);
    iov.buf_len = 64;
    nr = 0xdeadbeef;
    int e = w_fd_read(fd, P(&iov), 1, P(&nr));
    sft_check(e != 0 || nr == 0, "M3.1", "fd_read into buffer past end of memory is rejected", "errno %d, nread %u", e, nr);
    e = env_fd_read(fd, M - 4, 64);
    sft_check(e < 0, "M3.2", "env.fd_read into buffer past end -> -1", "returned %d", e);
    w_fd_close(fd);
}

static void t_misc(void)
{
    uint32_t M = memsize();
    static uint32_t fd;
    int e = w_path_open(3, 0, M - 3, 16, 0, 0, 0, 0, P(&fd));
    sft_check(e != 0, "M4.1", "path_open with path past end -> error", "errno %d", e);
    e = w_path_open(3, 0, P("a.txt"), 5, 0, 0, 0, 0, M - 2);
    sft_check(e != 0, "M4.2", "path_open with fd pointer past end -> error", "errno %d", e);
    static uint32_t argc, bufsz;
    w_args_sizes_get(P(&argc), P(&bufsz));
    e = w_args_get(M - 2, P(malloc(bufsz + 1)));  /* even 1 entry (4 bytes) overhangs */
    sft_check(e != 0 || argc == 0, "M4.3", "args_get argv table past end -> error", "errno %d", e);
    e = w_args_get(P(malloc(4 * (argc + 1))), M - 2);
    sft_check(e != 0 || bufsz == 0, "M4.4", "args_get string buffer past end -> error", "errno %d", e);
    e = w_clock_time_get(1, 0, M - 4);
    sft_check(e != 0, "M4.5", "clock_time_get result past end -> error", "errno %d", e);
    e = w_fd_filestat_get(1, M - 8);
    sft_check(e != 0, "M4.6", "fd_filestat_get result past end -> error", "errno %d", e);
}

static void t_random(void)
{
    uint32_t M = memsize();
    int e = w_random_get(M - 8, 64);
    sft_check(e != 0, "M5.1", "random_get past end -> error", "errno %d", e);
    e = w_random_get(0x100, -16);
    sft_check(1, "M5.2", "random_get with negative length returns", "errno %d", e);
    size_t n = 1 << 20;
    uint8_t *b = malloc(n);
    e = w_random_get(P(b), (int)n);
    int hist[256] = {0};
    for (size_t i = 0; i < n; i++) hist[b[i]]++;
    int mn = n, mx = 0;
    for (int i = 0; i < 256; i++) { if (hist[i] < mn) mn = hist[i]; if (hist[i] > mx) mx = hist[i]; }
    sft_check(e == 0 && mn > 3500 && mx < 4700, "M5.3", "random_get 1 MiB: every byte value roughly uniform", "errno %d, min %d max %d (expect ~4096)", e, mn, mx);
    uint8_t x[16], y[16];
    w_random_get(P(x), 16);
    w_random_get(P(y), 16);
    sft_check(memcmp(x, y, 16) != 0, "M5.4", "two random_get calls differ", "");
    free(b);
}

static void t_envopen(void)
{
    int fd = env_fd_open(P(testfile));
    sft_check(fd >= 0, "M6.1", "env.fd_open(a.txt) works", "fd %d", fd);
    if (fd >= 0) env_fd_close(fd);
    fd = env_fd_open(memsize() + 16);
    sft_check(fd < 0, "M6.2", "env.fd_open with path beyond memory -> -1", "fd %d", fd);
}

static int overflow(const char *which)
{
    uint32_t M = memsize();
    printf("memtest: overflow case '%s', memory %u bytes\n", which, M);
    fflush(stdout);
    if (!strcmp(which, "read-wrap") || !strcmp(which, "envread-wrap")) {
        int fd = open_ro(testfile);
        if (fd < 0) { puts("cannot open a.txt"); return 2; }
        uint32_t off = M - 4;
        uint32_t len = (uint32_t)(0u - off) + 4; /* off + len == 4 (mod 2^32) */
        if (which[0] == 'r') {
            static __wasi_iovec_t iov;
            static uint32_t nr;
            iov.buf = (uint8_t *)(uintptr_t)off;
            iov.buf_len = len;
            int e = w_fd_read(fd, P(&iov), 1, P(&nr));
            printf("fd_read(buf=0x%x, len=0x%x) -> errno %d, nread %u\n", off, len, e, nr);
            int bad = e == 0 && nr > 4;
            printf("%s M7.1  wrapped fd_read length is rejected%s\n", bad ? "FAIL " : "PASS ",
                   bad ? ": kernel wrote bytes past the end of linear memory" : "");
            return bad;
        } else {
            int r = env_fd_read(fd, off, len);
            printf("env.fd_read(buf=0x%x, count=0x%x) -> %d\n", off, len, r);
            int bad = r > 4;
            printf("%s M7.2  wrapped env.fd_read count is rejected%s\n", bad ? "FAIL " : "PASS ",
                   bad ? ": kernel wrote bytes past the end of linear memory" : "");
            return bad;
        }
    }
    if (!strcmp(which, "iovs-wrap")) {
        static __wasi_ciovec_t iov = { (const uint8_t *)"x\n", 2 };
        static uint32_t nw;
        int e = w_fd_write(1, P(&iov), 0x20000001, P(&nw));
        printf("fd_write(iovs_len=0x20000001) -> errno %d nwritten %u\n", e, nw);
        printf("%s M7.3  iovs_len*8 overflow is rejected\n", e ? "PASS " : "FAIL ");
        return e ? 0 : 1;
    }
    if (!strcmp(which, "path-unterm")) {
        uint8_t *end = (uint8_t *)(uintptr_t)(M - 8);
        memset(end, 'A', 8); /* no NUL before the end of memory */
        int fd = env_fd_open(M - 8);
        printf("env.fd_open(unterminated path at end of memory) -> %d\n", fd);
        printf("INFO  M7.4  kernel survived reading past the end (it reads until a NUL)\n");
        return 0;
    }
    printf("unknown case; use read-wrap, envread-wrap, iovs-wrap, path-unterm\n");
    return 2;
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help")) {
            puts("usage: memtest [ONLY] | memtest --overflow CASE\n"
                 "  Pass out-of-bounds pointers to host imports; PASS = rejected cleanly.\n"
                 "  Run from the root of drive A (uses a.txt).\n"
                 "  CASE: read-wrap envread-wrap iovs-wrap path-unterm (may crash the kernel)");
            return 0;
        }
        if (!strcmp(argv[i], "--overflow") && i + 1 < argc) return overflow(argv[i + 1]);
        if (!strcmp(argv[i], "-f") && i + 1 < argc) testfile = argv[++i];
        else sft_only = argv[i];
    }
    if (sft_want("M1")) t_grow();
    if (sft_want("M2")) t_write();
    if (sft_want("M3")) t_read();
    if (sft_want("M4")) t_misc();
    if (sft_want("M5")) t_random();
    if (sft_want("M6")) t_envopen();
    return sft_done("memtest");
}
