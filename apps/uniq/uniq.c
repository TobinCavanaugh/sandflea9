/* uniq - report or omit repeated lines (GNU-compatible subset). */
#include "sfu.h"
#include <ctype.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: uniq [OPTION]... [INPUT [OUTPUT]]\n"
"Filter adjacent matching lines from INPUT (or standard input),\n"
"writing to OUTPUT (or standard output).\n\n"
"  -c, --count           prefix lines by the number of occurrences\n"
"  -d, --repeated        only print duplicate lines, one for each group\n"
"  -f, --skip-fields=N   avoid comparing the first N fields\n"
"  -i, --ignore-case     ignore differences in case when comparing\n"
"  -s, --skip-chars=N    avoid comparing the first N characters\n"
"  -u, --unique          only print unique lines\n"
"  -w, --check-chars=N   compare no more than N characters in lines\n"
"      --help            display this help and exit\n\n"
"A field is a run of blanks, then non-blank characters.\n"
"Note: 'uniq' does not detect repeated lines unless they are adjacent;\n"
"you may want to sort the input first.\n";

static unsigned long long skipf, skipc, checkc = ~0ULL;
static int icase;

static const char *keyp(const char *s, size_t n, size_t *kn)
{
    const char *p = s, *e = s + n;
    for (unsigned long long f = 0; f < skipf; f++) {
        while (p < e && (*p == ' ' || *p == '\t')) p++;
        while (p < e && *p != ' ' && *p != '\t') p++;
    }
    for (unsigned long long c = 0; c < skipc && p < e; c++) p++;
    size_t len = (size_t)(e - p);
    if (len > checkc) len = (size_t)checkc;
    *kn = len;
    return p;
}

static int same(const char *a, size_t an, const char *b, size_t bn)
{
    size_t ka, kb;
    const char *x = keyp(a, an, &ka), *y = keyp(b, bn, &kb);
    if (ka != kb) return 0;
    if (!icase) return memcmp(x, y, ka) == 0;
    for (size_t i = 0; i < ka; i++) if (tolower((unsigned char)x[i]) != tolower((unsigned char)y[i])) return 0;
    return 1;
}

int main(int argc, char **argv)
{
    sfu_init("uniq");
    static const struct option lo[] = {
        {"count", no_argument, 0, 'c'}, {"repeated", no_argument, 0, 'd'},
        {"skip-fields", required_argument, 0, 'f'}, {"ignore-case", no_argument, 0, 'i'},
        {"skip-chars", required_argument, 0, 's'}, {"unique", no_argument, 0, 'u'},
        {"check-chars", required_argument, 0, 'w'}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, cnt = 0, rep = 0, uni = 0;
    while ((c = getopt_long(argc, argv, "cdf:is:uw:", lo, NULL)) != -1) {
        switch (c) {
        case 'c': cnt = 1; break;
        case 'd': rep = 1; break;
        case 'u': uni = 1; break;
        case 'i': icase = 1; break;
        case 'f': if (sfu_parse_count(optarg, &skipf, 0)) sfu_die("%s: invalid number of fields to skip", optarg); break;
        case 's': if (sfu_parse_count(optarg, &skipc, 0)) sfu_die("%s: invalid number of bytes to skip", optarg); break;
        case 'w': if (sfu_parse_count(optarg, &checkc, 0)) sfu_die("%s: invalid number of bytes to compare", optarg); break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("uniq (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    if (argc - optind > 2) { sfu_warn("extra operand '%s'", argv[optind + 2]); sfu_usage_error(1); }
    const char *in = optind < argc ? argv[optind] : NULL;
    const char *outp = optind + 1 < argc ? argv[optind + 1] : NULL;
    int fd = sfu_open_in(in);
    if (fd < 0) return sfu_finish(1);
    sfu_rd r; sfu_rd_init(&r, fd);
    FILE *o = stdout;
    if (outp && strcmp(outp, "-")) {
        /* Slurp the input before opening OUTPUT: opening a //DRIVE/ path
         * switches the kernel's global active drive, which would break
         * further reads of an input file on another drive. */
        if (sfu_rd_preload(&r)) { sfu_warn_errno(in ? in : "-"); return sfu_finish(1); }
        int ofd = sfu_open(outp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (ofd < 0) { sfu_warn_errno(outp); return sfu_finish(1); }
        o = fdopen(ofd, "w");
    }
    char *prev = NULL; size_t pn = 0; unsigned long long run = 0;
    char *s; ssize_t n;
    for (;;) {
        n = sfu_rd_line(&r, &s);
        size_t len = 0;
        if (n >= 0) { len = (size_t)n; if (len && s[len - 1] == '\n') len--; }
        if (n >= 0 && prev && same(prev, pn, s, len)) { run++; continue; }
        if (prev) {
            if ((!rep || run > 1) && (!uni || run == 1)) {
                if (cnt) fprintf(o, "%7llu ", run);
                fwrite(prev, 1, pn, o);
                fputc('\n', o);
            }
            free(prev);
            prev = NULL;
        }
        if (n < 0) break;
        prev = malloc(len + 1);
        if (!prev) sfu_die("out of memory");
        memcpy(prev, s, len); prev[len] = 0; pn = len; run = 1;
    }
    int rc = 0;
    if (n == -2) { sfu_warn_errno(in ? in : "-"); rc = 1; }
    if (o != stdout && sfu_close_out(o, outp) != 0) rc = 1;
    return sfu_finish(rc);
}
