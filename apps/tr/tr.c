/* tr - translate, squeeze and/or delete characters (GNU-compatible, bytes). */
#include "sfu.h"
#include <ctype.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: tr [OPTION]... STRING1 [STRING2]\n"
"Translate, squeeze, and/or delete characters from standard input,\n"
"writing to standard output.\n\n"
"  -c, -C, --complement    use the complement of STRING1\n"
"  -d, --delete            delete characters in STRING1, do not translate\n"
"  -s, --squeeze-repeats   replace each sequence of a repeated character\n"
"                          that is listed in the last specified SET\n"
"                          with a single occurrence of that character\n"
"  -t, --truncate-set1     first truncate STRING1 to length of STRING2\n"
"      --help              display this help and exit\n\n"
"SETs are specified as strings of characters. Interpreted sequences are:\n"
"  \\NNN  octal   \\\\  backslash   \\a \\b \\f \\n \\r \\t \\v\n"
"  CHAR1-CHAR2   all characters from CHAR1 to CHAR2 in ascending order\n"
"  [CHAR*]       in SET2, copies of CHAR until length of SET1\n"
"  [CHAR*REPEAT] REPEAT copies of CHAR\n"
"  [:alnum:] [:alpha:] [:blank:] [:cntrl:] [:digit:] [:graph:] [:lower:]\n"
"  [:print:] [:punct:] [:space:] [:upper:] [:xdigit:]\n\n"
"stdin on sandfleaOS is the keyboard (no pipes yet); end input with Ctrl-D.\n";

typedef struct { unsigned char c[4096]; size_t n; long fill_at; int fill_ch; int upper_at, lower_at; } set_t;

static int esc(const char **pp)
{
    const char *p = *pp;
    if (*p != '\\' || !p[1]) { *pp = p + 1; return (unsigned char)*p; }
    p++;
    int c;
    switch (*p) {
    case 'a': c = '\a'; break; case 'b': c = '\b'; break; case 'f': c = '\f'; break;
    case 'n': c = '\n'; break; case 'r': c = '\r'; break; case 't': c = '\t'; break;
    case 'v': c = '\v'; break; case '\\': c = '\\'; break;
    default:
        if (*p >= '0' && *p <= '7') {
            c = 0;
            for (int i = 0; i < 3 && *p >= '0' && *p <= '7'; i++) c = c * 8 + (*p++ - '0');
            *pp = p;
            return c & 0xff;
        }
        c = (unsigned char)*p;
    }
    *pp = p + 1;
    return c;
}

static const struct { const char *name; int (*fn)(int); } classes[] = {
    {"alnum", isalnum}, {"alpha", isalpha}, {"blank", isblank}, {"cntrl", iscntrl},
    {"digit", isdigit}, {"graph", isgraph}, {"lower", islower}, {"print", isprint},
    {"punct", ispunct}, {"space", isspace}, {"upper", isupper}, {"xdigit", isxdigit}};

static void push(set_t *s, int c) { if (s->n < sizeof s->c) s->c[s->n++] = (unsigned char)c; }

static void parse_set(const char *p, set_t *s, int is2)
{
    s->n = 0; s->fill_at = -1; s->upper_at = s->lower_at = -1;
    while (*p) {
        if (p[0] == '[' && p[1] == ':') {
            const char *e = strstr(p + 2, ":]");
            if (e) {
                size_t k, nl = (size_t)(e - p - 2);
                for (k = 0; k < sizeof classes / sizeof *classes; k++)
                    if (strlen(classes[k].name) == nl && !strncmp(classes[k].name, p + 2, nl)) break;
                if (k == sizeof classes / sizeof *classes) sfu_die("invalid character class '%.*s'", (int)nl, p + 2);
                if (!strcmp(classes[k].name, "upper")) s->upper_at = (int)s->n;
                if (!strcmp(classes[k].name, "lower")) s->lower_at = (int)s->n;
                for (int c = 0; c < 256; c++) if (classes[k].fn(c)) push(s, c);
                p = e + 2;
                continue;
            }
        }
        if (p[0] == '[' && p[1] && p[2] == '*') {
            const char *q = p + 1;
            int ch = esc(&q);
            if (*q == '*') {
                q++;
                char *end; long rep = strtol(q, &end, *q == '0' ? 8 : 10);
                if (*end == ']') {
                    if (end == q || rep == 0) {
                        if (!is2) sfu_die("the [c*] repeat construct may not appear in string1");
                        s->fill_at = (long)s->n; s->fill_ch = ch;
                    } else for (long i = 0; i < rep; i++) push(s, ch);
                    p = end + 1;
                    continue;
                }
            }
        }
        int a = esc(&p);
        if (*p == '-' && p[1]) {
            p++;
            int b = esc(&p);
            if (b < a) sfu_die("range-endpoints of '%c-%c' are in reverse collating sequence order", a, b);
            for (int c = a; c <= b; c++) push(s, c);
        } else push(s, a);
    }
}

int main(int argc, char **argv)
{
    sfu_init("tr");
    static const struct option lo[] = {
        {"complement", no_argument, 0, 'c'}, {"delete", no_argument, 0, 'd'},
        {"squeeze-repeats", no_argument, 0, 's'}, {"truncate-set1", no_argument, 0, 't'},
        {"help", no_argument, 0, 1}, {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, comp = 0, del = 0, sq = 0, trunc = 0;
    while ((c = getopt_long(argc, argv, "cCdst", lo, NULL)) != -1) {
        switch (c) {
        case 'c': case 'C': comp = 1; break;
        case 'd': del = 1; break;
        case 's': sq = 1; break;
        case 't': trunc = 1; break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("tr (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int nargs = argc - optind;
    int need2 = !del && !(sq && nargs == 1);
    if (nargs < 1) { sfu_warn("missing operand"); sfu_usage_error(1); }
    if (need2 && nargs < 2) { sfu_warn("missing operand after '%s'", argv[optind]); sfu_usage_error(1); }
    if (nargs > 2 || (del && !sq && nargs > 1)) { sfu_warn("extra operand '%s'", argv[optind + (del && !sq ? 1 : 2)]); sfu_usage_error(1); }

    static set_t s1, s2;
    parse_set(argv[optind], &s1, 0);
    int in1[256] = {0};
    for (size_t i = 0; i < s1.n; i++) in1[s1.c[i]] = 1;
    if (comp) {               /* complement: all bytes not in SET1, ascending */
        set_t t = {0};
        for (int b = 0; b < 256; b++) if (!in1[b]) push(&t, b);
        s1.n = t.n; memcpy(s1.c, t.c, t.n);
        for (int b = 0; b < 256; b++) in1[b] = !in1[b];
    }
    int map[256], sqset[256] = {0};
    for (int b = 0; b < 256; b++) map[b] = b;
    if (nargs == 2) {
        parse_set(argv[optind + 1], &s2, 1);
        if (s2.fill_at >= 0) {  /* expand [c*] so SET2 is as long as SET1 */
            long need = (long)s1.n - (long)s2.n;
            if (need > 0) {
                memmove(s2.c + s2.fill_at + need, s2.c + s2.fill_at, s2.n - (size_t)s2.fill_at);
                memset(s2.c + s2.fill_at, s2.fill_ch, (size_t)need);
                s2.n += (size_t)need;
            }
        }
        if (!del) {
            if (s2.n == 0) sfu_die("when not truncating set1, string2 must be non-empty");
            /* SET2 shorter than SET1: its last byte is repeated (GNU behaviour) */
            size_t n1 = trunc && s2.n < s1.n ? s2.n : s1.n;
            for (size_t i = 0; i < n1; i++) {
                int to = i < s2.n ? s2.c[i] : s2.c[s2.n - 1];
                map[s1.c[i]] = to;
            }
        }
        if (sq) for (size_t i = 0; i < s2.n; i++) sqset[s2.c[i]] = 1;
    } else if (sq) {
        for (int b = 0; b < 256; b++) if (in1[b]) sqset[b] = 1;
    }

    sfu_rd r; sfu_rd_init(&r, 0);
    unsigned char buf[4096];
    int last = -1;
    ssize_t n;
    while ((n = sfu_rd_bytes(&r, buf, sizeof buf)) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            int b = buf[i];
            if (del && in1[b]) continue;
            if (!del) b = map[b];
            if (sq && sqset[b] && b == last) continue;
            last = b;
            putchar(b);
        }
    }
    if (n < 0) { sfu_warn_errno("read error"); return sfu_finish(1); }
    return sfu_finish(0);
}
