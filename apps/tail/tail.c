/* tail - output the last part of files (GNU-compatible subset, no -f). */
#include "sfu.h"
#include <ctype.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: tail [OPTION]... [FILE]...\n"
"Print the last 10 lines of each FILE to standard output.\n"
"With more than one FILE, precede each with a header giving the file name.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -c, --bytes=[+]NUM   output the last NUM bytes; or use -c +NUM to output\n"
"                       starting with byte NUM of each file\n"
"  -n, --lines=[+]NUM   output the last NUM lines, instead of the last 10;\n"
"                       or use -n +NUM to output starting with line NUM\n"
"  -NUM                 same as -n NUM\n"
"  -q, --quiet          never output headers giving file names\n"
"  -v, --verbose        always output headers giving file names\n"
"      --help           display this help and exit\n\n"
"NUM may have a multiplier suffix: b 512, K 1024, M 1024*1024, G.\n"
"-f/--follow is not available on sandfleaOS yet (no poll/sleep in the kernel).\n";

static int tail_lines(sfu_rd *r, unsigned long long n, int from)
{
    char *s; ssize_t len;
    if (from) {                     /* +N: skip N-1 lines */
        unsigned long long skip = n ? n - 1 : 0;
        while ((len = sfu_rd_line(r, &s)) >= 0) {
            if (skip) { skip--; continue; }
            fwrite(s, 1, (size_t)len, stdout);
        }
        return len == -2 ? -1 : 0;
    }
    if (n == 0) { while ((len = sfu_rd_line(r, &s)) >= 0) continue; return len == -2 ? -1 : 0; }
    /* ring buffer of the last n lines */
    size_t cap = n < 65536 ? (size_t)n : 65536;
    char **ring = calloc(cap, sizeof *ring);
    size_t *rl = calloc(cap, sizeof *rl);
    unsigned long long seen = 0;
    if (!ring || !rl) { free(ring); free(rl); return -1; }
    if (n > cap) {                  /* huge N: just keep everything */
        sfu_lines l = {0};
        int e = sfu_lines_read(&l, r);
        unsigned long long start = l.len > n ? l.len - n : 0;
        for (size_t i = (size_t)start; i < l.len; i++) {
            fwrite(l.v[i], 1, l.n[i], stdout);
            if (i + 1 < l.len || l.last_nl) putchar('\n');
        }
        sfu_lines_free(&l); free(ring); free(rl);
        return e;
    }
    while ((len = sfu_rd_line(r, &s)) >= 0) {
        size_t k = (size_t)(seen % cap);
        free(ring[k]);
        ring[k] = malloc((size_t)len + 1);
        if (!ring[k]) { len = -2; break; }
        memcpy(ring[k], s, (size_t)len);
        rl[k] = (size_t)len;
        seen++;
    }
    unsigned long long start = seen > cap ? seen - cap : 0;
    for (unsigned long long i = start; i < seen; i++) fwrite(ring[i % cap], 1, rl[i % cap], stdout);
    for (size_t k = 0; k < cap; k++) free(ring[k]);
    free(ring); free(rl);
    return len == -2 ? -1 : 0;
}

static int tail_bytes(sfu_rd *r, unsigned long long n, int from)
{
    size_t len; char *all = sfu_rd_all(r, &len);
    if (!all) return -1;
    if (from) { size_t st = n ? (size_t)(n - 1) : 0; if (st < len) fwrite(all + st, 1, len - st, stdout); }
    else { size_t st = n < len ? len - (size_t)n : 0; fwrite(all + st, 1, len - st, stdout); }
    free(all);
    return 0;
}

int main(int argc, char **argv)
{
    sfu_init("tail");
    static const struct option lo[] = {
        {"bytes", required_argument, 0, 'c'}, {"lines", required_argument, 0, 'n'},
        {"quiet", no_argument, 0, 'q'}, {"silent", no_argument, 0, 'q'},
        {"verbose", no_argument, 0, 'v'}, {"follow", optional_argument, 0, 'f'},
        {"help", no_argument, 0, 'h'}, {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    unsigned long long count = 10;
    int bytes = 0, from = 0, hdr = -1, c, rc = 0;
    if (argc > 1 && (argv[1][0] == '-' || argv[1][0] == '+') && isdigit((unsigned char)argv[1][1])) {
        from = argv[1][0] == '+';
        if (sfu_parse_count(argv[1] + 1, &count, 1)) sfu_die("invalid number of lines: '%s'", argv[1] + 1);
        argv[1] = argv[0]; argv++; argc--;
    }
    while ((c = getopt_long(argc, argv, "c:n:qvf", lo, NULL)) != -1) {
        switch (c) {
        case 'c': case 'n': {
            const char *a = optarg;
            from = 0;
            if (*a == '+') { from = 1; a++; } else if (*a == '-') a++;
            if (sfu_parse_count(a, &count, 1))
                sfu_die("invalid number of %s: '%s'", c == 'c' ? "bytes" : "lines", optarg);
            bytes = (c == 'c');
            break;
        }
        case 'q': hdr = 0; break;
        case 'v': hdr = 1; break;
        case 'f': sfu_die("--follow is not supported on sandfleaOS yet (no poll/sleep)");
        case 'h': fputs(usage, stdout); return sfu_finish(0);
        case 'V': puts("tail (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int nfiles = argc - optind;
    if (hdr < 0) hdr = nfiles > 1;
    int i = optind, first = 1;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) { rc = 1; continue; }
        if (hdr) printf("%s==> %s <==\n", first ? "" : "\n", path && strcmp(path, "-") ? path : "standard input");
        first = 0;
        sfu_rd r; sfu_rd_init(&r, fd);
        int e = bytes ? tail_bytes(&r, count, from) : tail_lines(&r, count, from);
        if (e) { sfu_warn_errno(path ? path : "standard input"); rc = 1; }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    return sfu_finish(rc);
}
