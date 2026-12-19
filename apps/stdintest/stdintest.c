/* stdintest - keyboard stdin semantics (interactive).
 *
 *   wasm ostest/stdintest.wasm
 *
 * Then follow the prompts:
 *   1. type one line + Enter   -> readv with 2 iovecs must return after that line
 *   2. press Ctrl-D             -> read must return 0 (EOF)
 * S0 (no typing) checks how fd 0 describes itself.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wasi/api.h>
#include "sft.h"

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--help")) {
        puts("usage: stdintest   (interactive: type a line, then press Ctrl-D)");
        return 0;
    }
    __wasi_fdstat_t st;
    __wasi_errno_t e = __wasi_fd_fdstat_get(0, &st);
    sft_known_check(e == 0 && st.fs_filetype == __WASI_FILETYPE_CHARACTER_DEVICE, "stdio filetype issue", "S0.1",
                    "fd 0 filetype is CHARACTER_DEVICE (2)", "errno %d filetype %d", e, e ? -1 : st.fs_filetype);
    sft_known_check(isatty(0) == 1, "stdio filetype issue", "S0.2", "isatty(0)", "0");

    printf("S1: type a line and press Enter: ");
    fflush(stdout);
    static uint8_t b1[64], b2[64];
    __wasi_iovec_t iov[2] = { { b1, sizeof b1 }, { b2, sizeof b2 } };
    __wasi_size_t n = 0;
    e = __wasi_fd_read(0, iov, 2, &n);
    uint8_t *nl = n ? memchr(b1, '\n', n < sizeof b1 ? n : sizeof b1) : NULL;
    sft_check(e == 0 && nl && (__wasi_size_t)(nl - b1 + 1) == n, "S1.1",
              "2-iovec read returns exactly the first line", "errno %d, %u bytes; first line is %d bytes (the read waited for more input)",
              e, (unsigned)n, nl ? (int)(nl - b1 + 1) : -1);

    printf("S2: press Ctrl-D: ");
    fflush(stdout);
    __wasi_iovec_t one = { b1, sizeof b1 };
    n = 99;
    e = __wasi_fd_read(0, &one, 1, &n);
    sft_known_check(e == 0 && n == 0, "stdin EOF issue", "S2.1", "Ctrl-D gives EOF (read returns 0)",
                    "errno %d, %u bytes, first byte 0x%02x", e, (unsigned)n, n ? b1[0] : 0);
    return sft_done("stdintest");
}
