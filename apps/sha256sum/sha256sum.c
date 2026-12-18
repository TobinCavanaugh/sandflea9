/* sha256sum - compute and check SHA-256 message digests (GNU-compatible). */
#include "sfu.h"
#include <getopt.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: sha256sum [OPTION]... [FILE]...\n"
"Print or check SHA256 (256-bit) checksums.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -b, --binary         read in binary mode ('*' marker; same data either way)\n"
"  -c, --check          read checksums from the FILEs and check them\n"
"      --tag            create a BSD-style checksum\n"
"  -t, --text           read in text mode (default)\n"
"  -z, --zero           end each output line with NUL, not newline\n\n"
"The following options are useful only when verifying checksums:\n"
"      --quiet          don't print OK for each successfully verified file\n"
"      --status         don't output anything, status code shows success\n"
"  -w, --warn           warn about improperly formatted checksum lines\n"
"      --help           display this help and exit\n";

typedef struct { uint32_t h[8]; uint64_t len; unsigned char buf[64]; size_t n; } sha_t;
static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void block(sha_t *s, const unsigned char *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha_init(sha_t *s)
{
    static const uint32_t iv[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(s->h, iv, sizeof iv); s->len = 0; s->n = 0;
}

static void sha_update(sha_t *s, const unsigned char *p, size_t n)
{
    s->len += n;
    while (n) {
        size_t k = 64 - s->n < n ? 64 - s->n : n;
        memcpy(s->buf + s->n, p, k); s->n += k; p += k; n -= k;
        if (s->n == 64) { block(s, s->buf); s->n = 0; }
    }
}

static void sha_final(sha_t *s, unsigned char out[32])
{
    uint64_t bits = s->len * 8;
    unsigned char pad = 0x80, z = 0;
    sha_update(s, &pad, 1);
    while (s->n != 56) sha_update(s, &z, 1);
    unsigned char L[8];
    for (int i = 0; i < 8; i++) L[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha_update(s, L, 8);
    for (int i = 0; i < 8; i++) { out[4*i] = (unsigned char)(s->h[i] >> 24); out[4*i+1] = (unsigned char)(s->h[i] >> 16); out[4*i+2] = (unsigned char)(s->h[i] >> 8); out[4*i+3] = (unsigned char)s->h[i]; }
}

/* hex digest of a file into hex[65]; returns 0, or -1 on error (warned). */
static int digest(const char *path, char hex[65])
{
    int fd = sfu_open_in(path);
    if (fd < 0) return -1;
    sfu_rd r; sfu_rd_init(&r, fd);
    sha_t s; sha_init(&s);
    unsigned char buf[8192]; ssize_t n;
    while ((n = sfu_rd_bytes(&r, buf, sizeof buf)) > 0) sha_update(&s, buf, (size_t)n);
    int err = n < 0;
    if (err) sfu_warn_errno(path ? path : "-");
    sfu_rd_free(&r); sfu_close_in(fd);
    if (err) return -1;
    unsigned char d[32]; sha_final(&s, d);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", d[i]);
    return 0;
}

static int quiet, status, warn;

static int check_file(const char *list)
{
    int fd = sfu_open_in(list);
    if (fd < 0) return 1;
    const char *lname = list && strcmp(list, "-") ? list : "standard input";
    sfu_rd r; sfu_rd_init(&r, fd);
    char *s; ssize_t n; unsigned long ln = 0, bad = 0, fail = 0, unread = 0, ok = 0;
    while ((n = sfu_rd_line(&r, &s)) >= 0) {
        ln++;
        size_t len = (size_t)n;
        while (len && (s[len - 1] == '\n' || s[len - 1] == '\r')) s[--len] = 0;
        char want[65], *name = NULL;
        if (!strncmp(s, "SHA256 (", 8)) {           /* BSD --tag format */
            char *eq = strstr(s, ") = ");
            if (eq && strlen(eq + 4) == 64) { *eq = 0; name = s + 8; memcpy(want, eq + 4, 65); }
        } else if (len > 66 && strspn(s, "0123456789abcdefABCDEF") == 64 && s[64] == ' ' && (s[65] == ' ' || s[65] == '*')) {
            memcpy(want, s, 64); want[64] = 0; name = s + 66;
        }
        if (!name) {
            bad++;
            if (warn) sfu_warn("%s: %lu: improperly formatted SHA256 checksum line", lname, ln);
            continue;
        }
        for (char *p = want; *p; p++) if (*p >= 'A' && *p <= 'F') *p += 32;
        char got[65];
        if (digest(name, got)) { unread++; if (!status) printf("%s: FAILED open or read\n", name); continue; }
        if (strcmp(got, want)) { fail++; if (!status) printf("%s: FAILED\n", name); }
        else { ok++; if (!status && !quiet) printf("%s: OK\n", name); }
    }
    sfu_rd_free(&r); sfu_close_in(fd);
    if (!status) {
        if (bad) sfu_warn("WARNING: %lu line%s improperly formatted", bad, bad == 1 ? " is" : "s are");
        if (unread) sfu_warn("WARNING: %lu listed file%s could not be read", unread, unread == 1 ? "" : "s");
        if (fail) sfu_warn("WARNING: %lu computed checksum%s did NOT match", fail, fail == 1 ? "" : "s");
    }
    if (!ok && !fail && !unread) { if (!status) sfu_warn("%s: no properly formatted SHA256 checksum lines found", lname); return 1; }
    return (fail || unread) ? 1 : 0;
}

int main(int argc, char **argv)
{
    sfu_init("sha256sum");
    static const struct option lo[] = {
        {"binary", no_argument, 0, 'b'}, {"check", no_argument, 0, 'c'}, {"tag", no_argument, 0, 3},
        {"text", no_argument, 0, 't'}, {"zero", no_argument, 0, 'z'}, {"quiet", no_argument, 0, 4},
        {"status", no_argument, 0, 5}, {"warn", no_argument, 0, 'w'}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, bin = 0, check = 0, tag = 0, z = 0, rc = 0;
    while ((c = getopt_long(argc, argv, "bctzw", lo, NULL)) != -1) {
        switch (c) {
        case 'b': bin = 1; break; case 't': bin = 0; break;
        case 'c': check = 1; break; case 'z': z = 1; break; case 'w': warn = 1; break;
        case 3: tag = 1; break; case 4: quiet = 1; break; case 5: status = 1; break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("sha256sum (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        if (check) { rc |= check_file(path); continue; }
        char hex[65];
        if (digest(path, hex)) { rc = 1; continue; }
        const char *name = path ? path : "-";
        if (tag) printf("SHA256 (%s) = %s", name, hex);
        else printf("%s %c%s", hex, bin ? '*' : ' ', name);
        putchar(z ? '\0' : '\n');
    } while (++i < argc);
    return sfu_finish(rc);
}
