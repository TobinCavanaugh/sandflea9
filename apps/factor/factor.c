/* factor - print the prime factors of each number (up to 2^64-1). */
#include "sfu.h"
#include <ctype.h>
#include <getopt.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: factor [NUMBER]...\n"
"Print the prime factors of each NUMBER (0 .. 18446744073709551615).\n"
"With no operands, read numbers from standard input.\n";

typedef unsigned __int128 u128;
static uint64_t mulmod(uint64_t a, uint64_t b, uint64_t m) { return (uint64_t)((u128)a * b % m); }
static uint64_t powmod(uint64_t a, uint64_t e, uint64_t m)
{
    uint64_t r = 1; a %= m;
    while (e) { if (e & 1) r = mulmod(r, a, m); a = mulmod(a, a, m); e >>= 1; }
    return r;
}
static int is_prime(uint64_t n)
{
    if (n < 2) return 0;
    static const uint64_t sp[] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37};
    for (int i = 0; i < 12; i++) { if (n % sp[i] == 0) return n == sp[i]; }
    uint64_t d = n - 1; int s = 0;
    while (!(d & 1)) { d >>= 1; s++; }
    for (int i = 0; i < 12; i++) {
        uint64_t x = powmod(sp[i], d, n);
        if (x == 1 || x == n - 1) continue;
        int ok = 0;
        for (int r = 1; r < s; r++) { x = mulmod(x, x, n); if (x == n - 1) { ok = 1; break; } }
        if (!ok) return 0;
    }
    return 1;
}
static uint64_t gcd(uint64_t a, uint64_t b) { while (b) { uint64_t t = a % b; a = b; b = t; } return a; }
static uint64_t rho(uint64_t n)
{
    for (uint64_t c = 1;; c++) {
        uint64_t x = 2, y = 2, d = 1;
        while (d == 1) {
            x = (mulmod(x, x, n) + c) % n;
            y = (mulmod(y, y, n) + c) % n; y = (mulmod(y, y, n) + c) % n;
            d = gcd(x > y ? x - y : y - x, n);
        }
        if (d != n) return d;
    }
}
static uint64_t fac[128]; static int nf;
static void split(uint64_t n)
{
    if (n == 1) return;
    if (is_prime(n)) { fac[nf++] = n; return; }
    uint64_t d = rho(n);
    split(d); split(n / d);
}
static int cmpu(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }

static int do_num(const char *s)
{
    const char *p = s;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '+') p++;
    if (!isdigit((unsigned char)*p)) { sfu_warn("'%s' is not a valid positive integer", s); return 1; }
    uint64_t n = 0;
    for (; isdigit((unsigned char)*p); p++) {
        unsigned d = (unsigned)(*p - '0');
        if (n > (UINT64_MAX - d) / 10) { sfu_warn("'%s' is too large", s); return 1; }
        n = n * 10 + d;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p) { sfu_warn("'%s' is not a valid positive integer", s); return 1; }
    printf("%llu:", (unsigned long long)n);
    nf = 0;
    uint64_t m = n;
    if (m > 1) {
        while (!(m & 1)) { fac[nf++] = 2; m >>= 1; }
        for (uint64_t q = 3; q < 1000 && q * q <= m; q += 2) while (m % q == 0) { fac[nf++] = q; m /= q; }
        split(m);
        qsort(fac, (size_t)nf, sizeof fac[0], cmpu);
    }
    for (int i = 0; i < nf; i++) printf(" %llu", (unsigned long long)fac[i]);
    putchar('\n');
    return 0;
}

int main(int argc, char **argv)
{
    sfu_init("factor");
    static const struct option lo[] = {{"help", no_argument, 0, 'h'}, {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    int c, rc = 0;
    while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
        if (c == 'h') { fputs(usage, stdout); return sfu_finish(0); }
        if (c == 'V') { puts("factor (sandflea apps) 0.1.0"); return sfu_finish(0); }
        sfu_usage_error(1);
    }
    if (optind < argc) {
        for (int i = optind; i < argc; i++) rc |= do_num(argv[i]);
        return sfu_finish(rc);
    }
    int fd = sfu_open_in(NULL);
    sfu_rd r; sfu_rd_init(&r, fd);
    char *s; ssize_t n;
    while ((n = sfu_rd_line(&r, &s)) >= 0) {
        char *tok = strtok(s, " \t\n");
        while (tok) { rc |= do_num(tok); tok = strtok(NULL, " \t\n"); }
    }
    sfu_rd_free(&r);
    return sfu_finish(rc);
}
