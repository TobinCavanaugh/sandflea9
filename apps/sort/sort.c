/* sort - sort lines of text files (GNU-compatible subset, C locale). */
#include "sfu.h"
#include <ctype.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char usage[] =
"Usage: sort [OPTION]... [FILE]...\n"
"Write sorted concatenation of all FILE(s) to standard output.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"Ordering options:\n"
"  -b, --ignore-leading-blanks  ignore leading blanks\n"
"  -f, --ignore-case            fold lower case to upper case characters\n"
"  -n, --numeric-sort           compare according to string numerical value\n"
"  -r, --reverse                reverse the result of comparisons\n\n"
"Other options:\n"
"  -c, --check                  check for sorted input; do not sort\n"
"  -k, --key=F1[,F2]            sort via a key: fields F1 through F2 (origin 1;\n"
"                               default F2 is end of line). Fields may carry\n"
"                               ordering letters, e.g. -k2,2n or -k3r\n"
"  -o, --output=FILE            write result to FILE instead of standard output\n"
"  -s, --stable                 stabilize sort by disabling last-resort comparison\n"
"  -t, --field-separator=SEP    use SEP instead of non-blank to blank transition\n"
"  -u, --unique                 output only the first of an equal run\n"
"      --help                   display this help and exit\n";

#define F_B 1
#define F_F 2
#define F_N 4
#define F_R 8
typedef struct { int f1, f2, flags; } key_t_;
static key_t_ keys[16]; static int nkeys;
static int gflags, stable, uniq;
static int tsep = -1;

static const char *skipblank(const char *s, const char *e) { while (s < e && (*s == ' ' || *s == '\t')) s++; return s; }

/* Locate field f (1-based) start/end in [s,e). */
static void field(const char *s, const char *e, int f, const char **fs, const char **fe)
{
    const char *p = s;
    for (int i = 1; i < f && p < e; i++) {
        if (tsep >= 0) { while (p < e && *p != tsep) p++; if (p < e) p++; }
        else { p = skipblank(p, e); while (p < e && *p != ' ' && *p != '\t') p++; }
    }
    *fs = p;
    if (tsep >= 0) { while (p < e && *p != tsep) p++; }
    else { p = skipblank(p, e); while (p < e && *p != ' ' && *p != '\t') p++; }
    *fe = p;
}

/* GNU -n: optional blanks, optional '-', digits, optional '.digits'.
 * Anything else (including an empty key) counts as zero. */
static double numval(const char *p, const char *e)
{
    p = skipblank(p, e);
    int neg = 0;
    if (p < e && *p == '-') { neg = 1; p++; }
    double v = 0, scale = 1;
    while (p < e && isdigit((unsigned char)*p)) v = v * 10 + (*p++ - '0');
    if (p < e && *p == '.')
        for (p++; p < e && isdigit((unsigned char)*p); p++) { scale /= 10; v += (*p - '0') * scale; }
    return neg ? -v : v;
}

static int numcmp(const char *a, const char *ae, const char *b, const char *be)
{
    double x = numval(a, ae), y = numval(b, be);
    return x < y ? -1 : x > y;
}

static int strcmp_range(const char *a, const char *ae, const char *b, const char *be, int fold)
{
    while (a < ae && b < be) {
        int x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (fold) { x = toupper(x); y = toupper(y); }
        if (x != y) return x - y;
    }
    return (a < ae) - (b < be);
}

static int cmp_key(const char *a, size_t an, const char *b, size_t bn, const key_t_ *k)
{
    const char *as = a, *ae = a + an, *bs = b, *be = b + bn;
    if (k->f1 > 0) {
        const char *x, *y;
        field(a, a + an, k->f1, &as, &x);
        field(b, b + bn, k->f1, &bs, &y);
        if (k->f2 > 0) {
            field(a, a + an, k->f2, &x, &ae);
            field(b, b + bn, k->f2, &y, &be);
            if (ae < as) ae = as;
            if (be < bs) be = bs;
        }
    }
    if (k->flags & F_B) { as = skipblank(as, ae); bs = skipblank(bs, be); }
    int r = (k->flags & F_N) ? numcmp(as, ae, bs, be) : strcmp_range(as, ae, bs, be, k->flags & F_F);
    return (k->flags & F_R) ? -r : r;
}

static int cmp_keys(const char *a, size_t an, const char *b, size_t bn)
{
    if (nkeys == 0) { key_t_ k = {0, 0, gflags}; return cmp_key(a, an, b, bn, &k); }
    for (int i = 0; i < nkeys; i++) { int r = cmp_key(a, an, b, bn, &keys[i]); if (r) return r; }
    return 0;
}

static int cmp_full(const char *a, size_t an, const char *b, size_t bn)
{
    int r = cmp_keys(a, an, b, bn);
    if (r || stable || uniq) return r;
    r = strcmp_range(a, a + an, b, b + bn, 0);   /* last resort */
    return (gflags & F_R) ? -r : r;
}

static sfu_lines L;
static void msort(size_t *idx, size_t *tmp, size_t n)
{
    if (n < 2) return;
    size_t h = n / 2;
    msort(idx, tmp, h); msort(idx + h, tmp, n - h);
    size_t i = 0, j = h, k = 0;
    while (i < h && j < n)
        tmp[k++] = cmp_full(L.v[idx[j]], L.n[idx[j]], L.v[idx[i]], L.n[idx[i]]) < 0 ? idx[j++] : idx[i++];
    while (i < h) tmp[k++] = idx[i++];
    while (j < n) tmp[k++] = idx[j++];
    memcpy(idx, tmp, n * sizeof *idx);
}

static int parse_flags(const char *p, int *fl)
{
    for (; *p; p++) {
        switch (*p) {
        case 'b': *fl |= F_B; break; case 'f': *fl |= F_F; break;
        case 'n': *fl |= F_N; break; case 'r': *fl |= F_R; break;
        default: return -1;
        }
    }
    return 0;
}

static void parse_key(const char *s)
{
    if (nkeys == 16) sfu_die("too many keys");
    key_t_ *k = &keys[nkeys++];
    char *end; int fl = 0;
    k->f1 = (int)strtol(s, &end, 10);
    if (end == s || k->f1 < 1) sfu_die("invalid number at field start: invalid count at start of '%s'", s);
    if (*end == '.') sfu_die("character positions in -k (N.C) are not supported yet: '%s'", s);
    const char *comma = strchr(end, ',');
    char lf[16] = {0};
    size_t ln = comma ? (size_t)(comma - end) : strlen(end);
    if (ln >= sizeof lf || (memcpy(lf, end, ln), parse_flags(lf, &fl))) sfu_die("invalid key: '%s'", s);
    if (comma) {
        k->f2 = (int)strtol(comma + 1, &end, 10);
        if (end == comma + 1 || k->f2 < 1) sfu_die("invalid key: '%s'", s);
        if (*end == '.') sfu_die("character positions in -k (N.C) are not supported yet: '%s'", s);
        if (parse_flags(end, &fl)) sfu_die("invalid key: '%s'", s);
    }
    k->flags = fl;
}

int main(int argc, char **argv)
{
    sfu_init("sort");
    static const struct option lo[] = {
        {"ignore-leading-blanks", no_argument, 0, 'b'}, {"ignore-case", no_argument, 0, 'f'},
        {"numeric-sort", no_argument, 0, 'n'}, {"reverse", no_argument, 0, 'r'},
        {"check", no_argument, 0, 'c'}, {"key", required_argument, 0, 'k'},
        {"output", required_argument, 0, 'o'}, {"stable", no_argument, 0, 's'},
        {"field-separator", required_argument, 0, 't'}, {"unique", no_argument, 0, 'u'},
        {"help", no_argument, 0, 1}, {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, check = 0, rc = 0;
    const char *out = NULL;
    while ((c = getopt_long(argc, argv, "bfnrck:o:st:u", lo, NULL)) != -1) {
        switch (c) {
        case 'b': gflags |= F_B; break; case 'f': gflags |= F_F; break;
        case 'n': gflags |= F_N; break; case 'r': gflags |= F_R; break;
        case 'c': check = 1; break;
        case 'k': parse_key(optarg); break;
        case 'o': out = optarg; break;
        case 's': stable = 1; break;
        case 't':
            if (!optarg[0] || optarg[1]) sfu_die("multi-character tab '%s'", optarg);
            tsep = (unsigned char)optarg[0]; break;
        case 'u': uniq = 1; break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("sort (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(2);
        }
    }
    /* keys without their own ordering letters inherit the global ones */
    for (int i = 0; i < nkeys; i++) if (!keys[i].flags) keys[i].flags = gflags;

    int i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) return sfu_finish(2);
        sfu_rd r; sfu_rd_init(&r, fd);
        if (sfu_lines_read(&L, &r) < 0) { sfu_warn_errno(path ? path : "-"); return sfu_finish(2); }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);

    if (check) {
        for (size_t k = 1; k < L.len; k++) {
            int r = cmp_full(L.v[k - 1], L.n[k - 1], L.v[k], L.n[k]);
            if (r > 0 || (uniq && r == 0)) {
                fprintf(stderr, "sort: %s:%zu: disorder: %s\n", optind < argc ? argv[optind] : "-", k + 1, L.v[k]);
                return sfu_finish(1);
            }
        }
        return sfu_finish(0);
    }
    size_t *idx = malloc((L.len + 1) * sizeof *idx), *tmp = malloc((L.len + 1) * sizeof *tmp);
    if (!idx || !tmp) sfu_die_code(2, "out of memory");
    for (size_t k = 0; k < L.len; k++) idx[k] = k;
    msort(idx, tmp, L.len);

    FILE *o = stdout;
    if (out && strcmp(out, "-")) {
        /* open only after reading, so `sort -o f f` works */
        int fd = sfu_open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) { sfu_warn_errno(out); return sfu_finish(2); }
        o = fdopen(fd, "w");
    }
    size_t prev = (size_t)-1;
    for (size_t k = 0; k < L.len; k++) {
        size_t j = idx[k];
        if (uniq && prev != (size_t)-1 && cmp_keys(L.v[prev], L.n[prev], L.v[j], L.n[j]) == 0) continue;
        fwrite(L.v[j], 1, L.n[j], o);
        fputc('\n', o);
        prev = j;
    }
    if (o != stdout && sfu_close_out(o, out) != 0) rc = 2;
    return sfu_finish(rc);
}
