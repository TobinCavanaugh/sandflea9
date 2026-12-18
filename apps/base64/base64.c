/* base64 - base64 encode/decode data (GNU-compatible). */
#include "sfu.h"
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: base64 [OPTION]... [FILE]\n"
"Base64 encode or decode FILE, or standard input, to standard output.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -d, --decode          decode data\n"
"  -i, --ignore-garbage  when decoding, ignore non-alphabet characters\n"
"  -w, --wrap=COLS       wrap encoded lines after COLS character (default 76).\n"
"                        Use 0 to disable line wrapping\n"
"      --help            display this help and exit\n";

static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static unsigned long long col, wrap = 76;
static void out(int c)
{
    putchar(c);
    if (wrap && ++col == wrap) { putchar('\n'); col = 0; }
}

static int encode(sfu_rd *r)
{
    unsigned char in[3 * 1024], *p; ssize_t n; size_t have = 0;
    for (;;) {
        n = sfu_rd_bytes(r, in + have, sizeof in - have);
        if (n < 0) return -1;
        have += (size_t)n;
        if (n > 0 && have < sizeof in) continue;
        size_t full = n == 0 ? have : have - have % 3;
        for (p = in; p + 3 <= in + full; p += 3) {
            out(A[p[0] >> 2]); out(A[((p[0] & 3) << 4) | (p[1] >> 4)]);
            out(A[((p[1] & 15) << 2) | (p[2] >> 6)]); out(A[p[2] & 63]);
        }
        size_t rest = full - (size_t)(p - in);
        if (n == 0) {
            if (rest == 1) { out(A[p[0] >> 2]); out(A[(p[0] & 3) << 4]); out('='); out('='); }
            if (rest == 2) { out(A[p[0] >> 2]); out(A[((p[0] & 3) << 4) | (p[1] >> 4)]); out(A[(p[1] & 15) << 2]); out('='); }
            if (wrap && col) putchar('\n');
            return 0;
        }
        memmove(in, in + full, have - full);
        have -= full;
    }
}

static int decode(sfu_rd *r, int garbage)
{
    signed char val[256];
    memset(val, -1, sizeof val);
    for (int i = 0; i < 64; i++) val[(unsigned char)A[i]] = (signed char)i;
    unsigned char buf[4096]; ssize_t n;
    unsigned acc = 0; int bits = 0, pad = 0;
    while ((n = sfu_rd_bytes(r, buf, sizeof buf)) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            int c = buf[i];
            if (c == '\n' || c == '\r') continue;
            if (c == '=') { pad++; continue; }
            if (val[c] < 0) { if (garbage) continue; sfu_warn("invalid input"); return -2; }
            if (pad) { sfu_warn("invalid input"); return -2; }
            acc = (acc << 6) | (unsigned)val[c]; bits += 6;
            if (bits >= 8) { bits -= 8; putchar((int)((acc >> bits) & 0xff)); }
        }
    }
    if (n < 0) return -1;
    /* leftover bits must be padding-sized */
    if (bits >= 6) { sfu_warn("invalid input"); return -2; }
    return 0;
}

int main(int argc, char **argv)
{
    sfu_init("base64");
    static const struct option lo[] = {
        {"decode", no_argument, 0, 'd'}, {"ignore-garbage", no_argument, 0, 'i'},
        {"wrap", required_argument, 0, 'w'}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, dec = 0, garbage = 0;
    while ((c = getopt_long(argc, argv, "diw:", lo, NULL)) != -1) {
        switch (c) {
        case 'd': dec = 1; break;
        case 'i': garbage = 1; break;
        case 'w': if (sfu_parse_count(optarg, &wrap, 0)) sfu_die("invalid wrap size: '%s'", optarg); break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("base64 (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    if (argc - optind > 1) { sfu_warn("extra operand '%s'", argv[optind + 1]); sfu_usage_error(1); }
    const char *path = optind < argc ? argv[optind] : NULL;
    int fd = sfu_open_in(path);
    if (fd < 0) return sfu_finish(1);
    sfu_rd r; sfu_rd_init(&r, fd);
    int e = dec ? decode(&r, garbage) : encode(&r);
    if (e == -1) sfu_warn_errno(path ? path : "-");
    return sfu_finish(e ? 1 : 0);
}
