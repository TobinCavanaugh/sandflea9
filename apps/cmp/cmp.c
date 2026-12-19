/* cmp - compare two files byte by byte (GNU diffutils subset). */
#include "sfu.h"
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: cmp [OPTION]... FILE1 [FILE2 [SKIP1 [SKIP2]]]\n"
"Compare two files byte by byte. FILE2 defaults to stdin ('-').\n"
"  -b, --print-bytes        print differing bytes\n"
"  -i, --ignore-initial=SKIP1[:SKIP2]  skip first bytes of input\n"
"  -l, --verbose            output byte numbers and differing byte values\n"
"  -n, --bytes=LIMIT        compare at most LIMIT bytes\n"
"  -s, --quiet, --silent    suppress all normal output\n"
"Exit status: 0 same, 1 different, 2 trouble.\n";

static void pbyte(int c)
{
    /* GNU cat -v style */
    if (c >= 128) { fputs("M-", stdout); c -= 128; }
    if (c < 32) printf("^%c", c + 64);
    else if (c == 127) fputs("^?", stdout);
    else putchar(c);
}

static int skipn(sfu_rd *r, unsigned long long n)
{
    char tmp[4096];
    while (n) {
        size_t k = n < sizeof tmp ? (size_t)n : sizeof tmp;
        ssize_t g = sfu_rd_bytes(r, tmp, k);
        if (g < 0) return -1;
        if (g == 0) break;
        n -= (unsigned long long)g;
    }
    return 0;
}

static int parse_skip(const char *s, unsigned long long *v)
{
    return sfu_parse_count(s, v, 1);
}

int main(int argc, char **argv)
{
    sfu_init("cmp");
    static const struct option lo[] = {
        {"print-bytes", no_argument, 0, 'b'}, {"ignore-initial", required_argument, 0, 'i'},
        {"verbose", no_argument, 0, 'l'}, {"bytes", required_argument, 0, 'n'},
        {"quiet", no_argument, 0, 's'}, {"silent", no_argument, 0, 's'},
        {"help", no_argument, 0, 'h'}, {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    int c, pb = 0, verbose = 0, quiet = 0, haslimit = 0;
    unsigned long long sk[2] = {0, 0}, limit = 0;
    while ((c = getopt_long(argc, argv, "bi:ln:s", lo, NULL)) != -1) {
        switch (c) {
        case 'b': pb = 1; break;
        case 'l': verbose = 1; break;
        case 's': quiet = 1; break;
        case 'n': if (sfu_parse_count(optarg, &limit, 1)) sfu_die_code(2, "invalid --bytes value '%s'", optarg); haslimit = 1; break;
        case 'i': {
            char *colon = strchr(optarg, ':');
            if (colon) *colon = 0;
            if (parse_skip(optarg, &sk[0]) || (colon && parse_skip(colon + 1, &sk[1])))
                sfu_die_code(2, "invalid --ignore-initial value '%s'", optarg);
            if (!colon) sk[1] = sk[0];
            break; }
        case 'h': fputs(usage, stdout); return sfu_finish(0);
        case 'V': puts("cmp (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(2);
        }
    }
    int nargs = argc - optind;
    if (nargs < 1) { sfu_warn("missing operand after 'cmp'"); sfu_usage_error(2); }
    if (nargs > 4) { sfu_warn("extra operand '%s'", argv[optind + 4]); sfu_usage_error(2); }
    const char *name[2] = { argv[optind], nargs >= 2 ? argv[optind + 1] : "-" };
    for (int k = 0; k < 2; k++)
        if (nargs >= 3 + k && parse_skip(argv[optind + 2 + k], &sk[k]))
            sfu_die_code(2, "invalid --ignore-initial value '%s'", argv[optind + 2 + k]);
    int fd[2]; sfu_rd r[2];
    for (int k = 0; k < 2; k++) {
        fd[k] = sfu_open_in(strcmp(name[k], "-") ? name[k] : NULL);
        if (fd[k] < 0) return sfu_finish(2);
        sfu_rd_init(&r[k], fd[k]);
        if (skipn(&r[k], sk[k])) { sfu_warn_errno(name[k]); return sfu_finish(2); }
    }
    unsigned long long byte = 1, line = 1;
    int diff = 0;
    for (;;) {
        if (haslimit && byte > limit) break;
        unsigned char a, b;
        ssize_t ga = sfu_rd_bytes(&r[0], &a, 1), gb = sfu_rd_bytes(&r[1], &b, 1);
        if (ga < 0 || gb < 0) { sfu_warn_errno(name[ga < 0 ? 0 : 1]); return sfu_finish(2); }
        if (ga == 0 || gb == 0) {
            if (ga == 0 && gb == 0) break;
            if (!quiet) {
                fflush(stdout);
                const char *shorter = ga == 0 ? name[0] : name[1];
                if (byte == 1) fprintf(stderr, "cmp: EOF on %s which is empty\n", shorter);
                else if (verbose) fprintf(stderr, "cmp: EOF on %s after byte %llu\n", shorter, byte - 1);
                else fprintf(stderr, "cmp: EOF on %s after byte %llu, line %llu\n", shorter, byte - 1, line);
            }
            diff = 1;
            break;
        }
        if (a != b) {
            diff = 1;
            if (quiet) break;
            if (verbose) {
                if (pb) { printf("%llu %3o ", byte, a); pbyte(a); printf(" %3o ", b); pbyte(b); putchar('\n'); }
                else printf("%llu %3o %3o\n", byte, a, b);
            } else {
                /* GNU diffutils 3.8 wording: "char" unless -b */
                printf("%s %s differ: %s %llu, line %llu", name[0], name[1], pb ? "byte" : "char", byte, line);
                if (pb) { printf(" is %3o ", a); pbyte(a); printf(" %3o ", b); pbyte(b); }
                putchar('\n');
                break;
            }
        }
        if (a == '\n') line++;
        byte++;
    }
    for (int k = 0; k < 2; k++) { sfu_rd_free(&r[k]); sfu_close_in(fd[k]); }
    return sfu_finish(diff);
}
