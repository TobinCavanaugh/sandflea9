/* hexdump - canonical hex+ASCII display (util-linux `hexdump -C` format).
 * The canonical format is the only one implemented; -C is accepted. */
#include "sfu.h"
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: hexdump [-C] [-v] [-n LENGTH] [-s OFFSET] [FILE]...\n"
"Display file contents in hexadecimal + ASCII (canonical format).\n"
"With no FILE, or when FILE is -, read standard input. Multiple files are\n"
"dumped as one continuous stream, as util-linux hexdump does.\n\n"
"  -C, --canonical        canonical hex+ASCII display (the only format)\n"
"  -n, --length=LENGTH    interpret only LENGTH bytes of input\n"
"  -s, --skip=OFFSET      skip OFFSET bytes from the beginning of the input\n"
"  -v, --no-squeezing     output identical lines instead of a single '*'\n"
"      --help             display this help and exit\n\n"
"LENGTH and OFFSET accept 0x hex and K/M/G suffixes.\n";

static unsigned long long off, limit = ~0ULL, skip;
static unsigned char prev[16], line[16];
static size_t fill;
static int have_prev, starred, nosqueeze;

static void put_line(const unsigned char *b, size_t n)
{
    if (!nosqueeze && n == 16 && have_prev && !memcmp(b, prev, 16)) {
        if (!starred) { puts("*"); starred = 1; }
        off += n;
        return;
    }
    starred = 0;
    if (n == 16) { memcpy(prev, b, 16); have_prev = 1; } else have_prev = 0;
    printf("%08llx  ", off);
    for (size_t i = 0; i < 16; i++) {
        if (i == 8) putchar(' ');
        if (i < n) printf("%02x ", b[i]); else fputs("   ", stdout);
    }
    fputs(" |", stdout);
    for (size_t i = 0; i < n; i++) putchar(b[i] >= 0x20 && b[i] < 0x7f ? b[i] : '.');
    puts("|");
    off += n;
}

static int parse_num(const char *s, unsigned long long *out)
{
    char *e;
    unsigned long long v = strtoull(s, &e, 0);
    if (e == s) return -1;
    switch (*e) {
    case 0: break;
    case 'b': v *= 512; e++; break;
    case 'k': case 'K': v *= 1024; e++; break;
    case 'm': case 'M': v *= 1024ULL * 1024; e++; break;
    case 'g': case 'G': v *= 1024ULL * 1024 * 1024; e++; break;
    default: return -1;
    }
    if (*e) return -1;
    *out = v;
    return 0;
}

int main(int argc, char **argv)
{
    sfu_init("hexdump");
    static const struct option lo[] = {
        {"canonical", no_argument, 0, 'C'}, {"length", required_argument, 0, 'n'},
        {"skip", required_argument, 0, 's'}, {"no-squeezing", no_argument, 0, 'v'},
        {"help", no_argument, 0, 1}, {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, rc = 0;
    while ((c = getopt_long(argc, argv, "Cn:s:v", lo, NULL)) != -1) {
        switch (c) {
        case 'C': break;
        case 'n': if (parse_num(optarg, &limit)) sfu_die("invalid length argument: '%s'", optarg); break;
        case 's': if (parse_num(optarg, &skip)) sfu_die("invalid offset argument: '%s'", optarg); break;
        case 'v': nosqueeze = 1; break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("hexdump (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    off = skip;
    unsigned long long toskip = skip, left = limit;
    int i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) { rc = 1; continue; }
        sfu_rd r; sfu_rd_init(&r, fd);
        unsigned char buf[4096]; ssize_t n;
        while (left && (n = sfu_rd_bytes(&r, buf, sizeof buf)) > 0) {
            size_t p = 0;
            if (toskip) { size_t s = toskip < (unsigned long long)n ? (size_t)toskip : (size_t)n; p = s; toskip -= s; }
            for (; p < (size_t)n && left; p++, left--) {
                line[fill++] = buf[p];
                if (fill == 16) { put_line(line, 16); fill = 0; }
            }
        }
        if (left && n < 0) { sfu_warn_errno(path ? path : "-"); rc = 1; }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    if (fill) put_line(line, fill);
    printf("%08llx\n", off);
    return sfu_finish(rc);
}
