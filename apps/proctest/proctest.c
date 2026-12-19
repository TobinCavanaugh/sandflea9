/* proctest - process lifecycle, traps and exit status from userspace.
 *
 *   wasm ostest/proctest.wasm                     safe self-checks (P1..P3)
 *   wasm ostest/proctest.wasm trap KIND           die on purpose; the kernel must
 *                                                 survive and print the next prompt
 *        KIND: unreachable div0 oob stack indirect abort
 *   wasm ostest/proctest.wasm exit N              exit(N) (proc_exit)
 *   wasm ostest/proctest.wasm deepexit N          exit(N) from 2000 frames deep
 *   wasm ostest/proctest.wasm spawn N CMD...      run CMD N times via env.shell_exec
 *   wasm ostest/proctest.wasm ftell               ftell() on an open file (needs fd_tell)
 *
 * The trap/exit modes can't check themselves; run them from the shell and
 * then run any other command to confirm the kernel is still alive.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "sft.h"
#pragma clang diagnostic ignored "-Winfinite-recursion"

__attribute__((import_module("env"), import_name("shell_exec")))
int shell_exec(const char *cmd, uint32_t len, char *out, uint32_t max);

static volatile int zero = 0;
static int deep(int n, int code)
{
    volatile char pad[64];
    pad[0] = (char)n;
    if (n == 0) exit(code);
    return deep(n - 1, code) + pad[0];
}

static int recurse(int n)
{
    volatile char big[4096];
    big[n & 4095] = (char)n;
    return recurse(n + 1) + big[(n * 7) & 4095];
}

typedef int (*fn_t)(int);
static fn_t volatile null_fn = 0;

static int trap(const char *k)
{
    printf("proctest: trap %s\n", k);
    fflush(stdout);
    if (!strcmp(k, "unreachable")) __builtin_trap();
    if (!strcmp(k, "div0")) return 10 / zero;
    if (!strcmp(k, "oob")) return *(volatile int *)(uintptr_t)0xFFFFFFF0u;
    if (!strcmp(k, "stack")) return recurse(0);
    if (!strcmp(k, "indirect")) return null_fn(1);
    if (!strcmp(k, "abort")) abort();
    printf("unknown trap kind\n");
    return 2;
}

static void selfcheck(void)
{
    /* P1: deep (but bounded) recursion works */
    sft_check(1, "P1.1", "process starts, stdout works", "");
    char *p = malloc(8 << 20);
    sft_check(p != NULL, "P1.2", "malloc 8 MiB", "");
    if (p) { memset(p, 1, 8 << 20); free(p); }
    /* P2: argv */
    /* P3: shell_exec of a harmless built-in returns without blocking */
    static char out[512];
    int r = shell_exec("help", 4, out, sizeof out);
    sft_check(r >= 0, "P3.1", "env.shell_exec(\"help\") returns", "returned %d", r);
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "--help")) {
        puts("usage: proctest [trap KIND | exit N | deepexit N | spawn N CMD... | ftell]\n"
             "  KIND: unreachable div0 oob stack indirect abort");
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "trap")) return trap(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "exit")) { printf("proctest: exit(%d)\n", atoi(argv[2])); fflush(stdout); exit(atoi(argv[2])); }
    if (argc >= 3 && !strcmp(argv[1], "deepexit")) { printf("proctest: exit(%d) from depth 2000\n", atoi(argv[2])); fflush(stdout); return deep(2000, atoi(argv[2])); }
    if (argc >= 2 && !strcmp(argv[1], "ftell")) {
        const char *path = argc >= 3 ? argv[2] : "a.txt";
        FILE *f = fopen(path, "r");
        if (!f) { perror(path); return 1; }
        fgetc(f); fgetc(f); fgetc(f);
        printf("proctest: calling ftell after 3 bytes\n");
        fflush(stdout);
        long t = ftell(f);
        printf("%s P4.1  ftell after reading 3 bytes = %ld\n", t == 3 ? "PASS " : "FAIL ", t);
        /* lseek(fd, 0, SEEK_CUR) is how wasi-libc spells fd_tell */
        int fd = fileno(f);
        lseek(fd, 5, SEEK_SET);
        printf("proctest: calling lseek(fd, 0, SEEK_CUR)\n");
        fflush(stdout);
        off_t c = lseek(fd, 0, SEEK_CUR);
        printf("%s P4.2  lseek(fd, 0, SEEK_CUR) after seeking to 5 = %lld\n", c == 5 ? "PASS " : "FAIL ", (long long)c);
        return (t == 3 && c == 5) ? 0 : 1;
    }
    if (argc >= 4 && !strcmp(argv[1], "spawn")) {
        int n = atoi(argv[2]);
        char cmd[256] = "";
        for (int i = 3; i < argc; i++) {
            if (i > 3) strncat(cmd, " ", sizeof cmd - strlen(cmd) - 1);
            strncat(cmd, argv[i], sizeof cmd - strlen(cmd) - 1);
        }
        static char out[256];
        int fails = 0;
        for (int i = 0; i < n; i++) {
            int r = shell_exec(cmd, (uint32_t)strlen(cmd), out, sizeof out);
            if (r < 0) fails++;
            if ((i + 1) % 10 == 0) { printf("proctest: %d/%d spawned\n", i + 1, n); fflush(stdout); }
        }
        printf("%s P5.1  shell_exec('%s') x%d: %d errors\n", fails ? "FAIL " : "PASS ", cmd, n, fails);
        return fails ? 1 : 0;
    }
    for (int i = 1; i < argc; i++) sft_only = argv[i];
    selfcheck();
    return sft_done("proctest");
}
