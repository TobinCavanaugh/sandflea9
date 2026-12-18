/* cut - remove sections from each line of files (GNU-compatible subset). */
#include "sfu.h"
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: cut OPTION... [FILE]...\n"
"Print selected parts of lines from each FILE to standard output.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -b, --bytes=LIST        select only these bytes\n"
"  -c, --characters=LIST   select only these characters (same as -b here)\n"
"  -d, --delimiter=DELIM   use DELIM instead of TAB for field delimiter\n"
"  -f, --fields=LIST       select only these fields; also print any line\n"
"                          that contains no delimiter character, unless\n"
"                          the -s option is specified\n"
"      --complement        complement the set of selected bytes or fields\n"
"  -s, --only-delimited    do not print lines not containing delimiters\n"
"      --output-delimiter=STRING  use STRING as the output delimiter\n"
"      --help              display this help and exit\n\n"
"LIST is one or more ranges separated by commas: N, N-, N-M, -M (1-based).\n";

typedef struct { unsigned long lo, hi; } range_t;
static range_t rg[256]; static int nrg;
static int complement;

static void parse_list(const char *s)
{
    const char *p = s;
    while (*p) {
        if (nrg == 256) sfu_die("too many ranges");
        unsigned long lo = 1, hi = ~0UL; char *e;
        if (*p == '-') { p++; hi = strtoul(p, &e, 10); if (e == p) sfu_die("invalid range with no endpoint: -"); p = e; }
        else {
            lo = strtoul(p, &e, 10);
            if (e == p) sfu_die("invalid field value '%s'", s);
            p = e;
            if (*p == '-') { p++; if (*p && *p != ',') { hi = strtoul(p, &e, 10); if (e == p) sfu_die("invalid field range"); p = e; } }
            else hi = lo;
        }
        if (lo == 0) sfu_die("fields and positions are numbered from 1");
        if (hi < lo) sfu_die("invalid decreasing range");
        rg[nrg].lo = lo; rg[nrg].hi = hi; nrg++;
        if (*p == ',') p++;
        else if (*p) sfu_die("invalid field value '%s'", s);
    }
    if (!nrg) sfu_die("missing list of fields");
}

static int selected(unsigned long i)
{
    int in = 0;
    for (int k = 0; k < nrg; k++) if (i >= rg[k].lo && i <= rg[k].hi) { in = 1; break; }
    return in != complement;
}

int main(int argc, char **argv)
{
    sfu_init("cut");
    static const struct option lo[] = {
        {"bytes", required_argument, 0, 'b'}, {"characters", required_argument, 0, 'c'},
        {"delimiter", required_argument, 0, 'd'}, {"fields", required_argument, 0, 'f'},
        {"only-delimited", no_argument, 0, 's'}, {"complement", no_argument, 0, 3},
        {"output-delimiter", required_argument, 0, 4}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, mode = 0, only = 0, rc = 0;
    char delim = '\t';
    const char *odelim = NULL;
    while ((c = getopt_long(argc, argv, "b:c:d:f:sn", lo, NULL)) != -1) {
        switch (c) {
        case 'b': case 'c': case 'f':
            if (mode) sfu_die("only one list may be specified");
            mode = c == 'f' ? 'f' : 'b'; parse_list(optarg); break;
        case 'd':
            if (strlen(optarg) > 1) sfu_die("the delimiter must be a single character");
            delim = optarg[0]; break;
        case 's': only = 1; break;
        case 'n': break;
        case 3: complement = 1; break;
        case 4: odelim = optarg; break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("cut (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    if (!mode) { sfu_warn("you must specify a list of bytes, characters, or fields"); sfu_usage_error(1); }
    char dbuf[2] = {delim, 0};
    if (!odelim) odelim = mode == 'f' ? dbuf : "";
    int i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) { rc = 1; continue; }
        sfu_rd r; sfu_rd_init(&r, fd);
        char *s; ssize_t n;
        while ((n = sfu_rd_line(&r, &s)) >= 0) {
            size_t len = (size_t)n;
            int nl = len && s[len - 1] == '\n';
            if (nl) len--;
            if (mode == 'b') {
                int first = 1; unsigned long prev = 0;
                for (size_t k = 0; k < len; k++) {
                    if (!selected(k + 1)) continue;
                    if (!first && *odelim && prev + 1 != k + 1) fputs(odelim, stdout);
                    putchar(s[k]); first = 0; prev = k + 1;
                }
            } else {
                if (!memchr(s, delim, len)) {
                    if (!only) fwrite(s, 1, len, stdout);
                    else continue;
                } else {
                    unsigned long f = 1; size_t st = 0; int first = 1;
                    for (size_t k = 0; k <= len; k++) {
                        if (k == len || s[k] == delim) {
                            if (selected(f)) {
                                if (!first) fputs(odelim, stdout);
                                fwrite(s + st, 1, k - st, stdout); first = 0;
                            }
                            f++; st = k + 1;
                        }
                    }
                }
            }
            putchar('\n');
        }
        if (n == -2) { sfu_warn_errno(path ? path : "-"); rc = 1; }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    return sfu_finish(rc);
}
