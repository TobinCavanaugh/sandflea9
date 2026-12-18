/* grep - print lines that match patterns (GNU-compatible subset).
 * Regular expressions come from wasi-libc's POSIX regcomp (musl/TRE):
 * BRE by default, ERE with -E, fixed strings with -F. */
#include "sfu.h"
#include <ctype.h>
#include <fcntl.h>
#include <getopt.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: grep [OPTION]... PATTERNS [FILE]...\n"
"Search for PATTERNS in each FILE.\n"
"Example: grep -i 'hello world' menu.h main.c\n"
"PATTERNS can contain multiple patterns separated by newlines.\n\n"
"Pattern selection and interpretation:\n"
"  -E, --extended-regexp     PATTERNS are extended regular expressions\n"
"  -F, --fixed-strings       PATTERNS are strings\n"
"  -G, --basic-regexp        PATTERNS are basic regular expressions (default)\n"
"  -e, --regexp=PATTERNS     use PATTERNS for matching\n"
"  -f, --file=FILE           take PATTERNS from FILE\n"
"  -i, --ignore-case         ignore case distinctions in patterns and data\n"
"  -w, --word-regexp         match only whole words\n"
"  -x, --line-regexp         match only whole lines\n\n"
"Miscellaneous:\n"
"  -s, --no-messages         suppress error messages\n"
"  -v, --invert-match        select non-matching lines\n"
"      --help                display this help text and exit\n\n"
"Output control:\n"
"  -m, --max-count=NUM       stop after NUM selected lines\n"
"  -n, --line-number         print line number with output lines\n"
"  -H, --with-filename       print file name with output lines\n"
"  -h, --no-filename         suppress the file name prefix on output\n"
"  -o, --only-matching       show only nonempty parts of lines that match\n"
"  -q, --quiet, --silent     suppress all normal output\n"
"  -L, --files-without-match print only names of FILEs with no selected lines\n"
"  -l, --files-with-matches  print only names of FILEs with selected lines\n"
"  -c, --count               print only a count of selected lines per FILE\n\n"
"When FILE is '-', read standard input. With no FILE, read standard input\n"
"(on sandfleaOS that is the keyboard; end input with Ctrl-D).\n"
"Exit status is 0 if any line is selected, 1 otherwise;\n"
"if any error occurs and -q is not given, the exit status is 2.\n";

enum { M_BRE, M_ERE, M_FIXED };
static int mode = M_BRE, icase, wordm, linem, invert, quiet, nomsg, onlym, lnum, count, list = 0;
static int with_name = -1;
static unsigned long long maxc = ~0ULL;

static char **pats; static size_t npats;
static regex_t *res;

static void add_pats(const char *s)
{
    /* newline-separated list */
    for (;;) {
        const char *nl = strchr(s, '\n');
        size_t n = nl ? (size_t)(nl - s) : strlen(s);
        pats = realloc(pats, (npats + 1) * sizeof *pats);
        pats[npats] = strndup(s, n);
        npats++;
        if (!nl) break;
        s = nl + 1;
    }
}

static int is_word(int c) { return isalnum(c) || c == '_'; }

static int ci_eq(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    return 1;
}

/* Find the first acceptable match of pattern k in line[from..len). */
static int find(size_t k, const char *line, size_t len, size_t from, size_t *so, size_t *eo)
{
    for (size_t start = from; start <= len; ) {
        size_t s, e;
        if (mode == M_FIXED) {
            const char *p = pats[k]; size_t pl = strlen(p), i;
            int hit = 0;
            for (i = start; i + pl <= len; i++)
                if (icase ? ci_eq(line + i, p, pl) : memcmp(line + i, p, pl) == 0) { hit = 1; break; }
            if (!hit) return 0;
            s = i; e = i + pl;
        } else {
            regmatch_t m;
            int fl = start > 0 ? REG_NOTBOL : 0;
            if (regexec(&res[k], line + start, 1, &m, fl) != 0) return 0;
            s = start + (size_t)m.rm_so; e = start + (size_t)m.rm_eo;
        }
        int ok = 1;
        if (linem && !(s == 0 && e == len)) ok = 0;
        if (ok && wordm) {
            if ((s > 0 && is_word((unsigned char)line[s - 1])) || (e < len && is_word((unsigned char)line[e])) || e == s)
                ok = 0;
        }
        if (ok) { *so = s; *eo = e; return 1; }
        if (linem) return 0;
        start = s + 1;  /* try a later match */
    }
    return 0;
}

static int line_matches(const char *line, size_t len)
{
    size_t so, eo;
    for (size_t k = 0; k < npats; k++)
        if (find(k, line, len, 0, &so, &eo)) return 1;
    return 0;
}

static void prefix(const char *name, unsigned long long ln)
{
    if (with_name) printf("%s:", name);
    if (lnum) printf("%llu:", ln);
}

/* Returns number of selected lines, or -1 on read error. */
static long long grep_fd(int fd, const char *name)
{
    sfu_rd r; sfu_rd_init(&r, fd);
    char *s; ssize_t n;
    unsigned long long ln = 0, sel = 0;
    while (sel < maxc && (n = sfu_rd_line(&r, &s)) >= 0) {
        ln++;
        size_t len = (size_t)n;
        if (len && s[len - 1] == '\n') s[--len] = 0;
        int m = line_matches(s, len) != invert;
        if (!m) continue;
        sel++;
        if (quiet || list) break;
        if (count) continue;
        if (onlym) {
            if (invert) continue;
            size_t pos = 0;
            while (pos <= len) {
                size_t best_s = (size_t)-1, best_e = 0, so, eo;
                for (size_t k = 0; k < npats; k++)
                    if (find(k, s, len, pos, &so, &eo) && (so < best_s || (so == best_s && eo > best_e))) { best_s = so; best_e = eo; }
                if (best_s == (size_t)-1) break;
                if (best_e > best_s) { prefix(name, ln); fwrite(s + best_s, 1, best_e - best_s, stdout); putchar('\n'); }
                pos = best_e > best_s ? best_e : best_s + 1;
            }
            continue;
        }
        prefix(name, ln);
        fwrite(s, 1, len, stdout);
        putchar('\n');
    }
    int err = (n == -2) && sel < maxc && !quiet && !list;
    sfu_rd_free(&r);
    if (err) return -1;
    return (long long)sel;
}

int main(int argc, char **argv)
{
    sfu_init("grep");
    static const struct option lo[] = {
        {"extended-regexp", no_argument, 0, 'E'}, {"fixed-strings", no_argument, 0, 'F'},
        {"basic-regexp", no_argument, 0, 'G'}, {"regexp", required_argument, 0, 'e'},
        {"file", required_argument, 0, 'f'}, {"ignore-case", no_argument, 0, 'i'},
        {"word-regexp", no_argument, 0, 'w'}, {"line-regexp", no_argument, 0, 'x'},
        {"no-messages", no_argument, 0, 's'}, {"invert-match", no_argument, 0, 'v'},
        {"max-count", required_argument, 0, 'm'}, {"line-number", no_argument, 0, 'n'},
        {"with-filename", no_argument, 0, 'H'}, {"no-filename", no_argument, 0, 'h'},
        {"only-matching", no_argument, 0, 'o'}, {"quiet", no_argument, 0, 'q'},
        {"silent", no_argument, 0, 'q'}, {"files-without-match", no_argument, 0, 'L'},
        {"files-with-matches", no_argument, 0, 'l'}, {"count", no_argument, 0, 'c'},
        {"recursive", no_argument, 0, 'r'}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, have_e = 0;
    while ((c = getopt_long(argc, argv, "EFGe:f:iywxsvm:nHhoqLlcrR", lo, NULL)) != -1) {
        switch (c) {
        case 'E': mode = M_ERE; break;
        case 'F': mode = M_FIXED; break;
        case 'G': mode = M_BRE; break;
        case 'e': add_pats(optarg); have_e = 1; break;
        case 'f': {
            int fd = sfu_open_in(optarg);
            if (fd < 0) exit(2);
            sfu_rd r; sfu_rd_init(&r, fd); char *s; ssize_t n;
            while ((n = sfu_rd_line(&r, &s)) >= 0) { if (n && s[n - 1] == '\n') s[n - 1] = 0; add_pats(s); }
            sfu_rd_free(&r); sfu_close_in(fd); have_e = 1;
            break;
        }
        case 'i': case 'y': icase = 1; break;
        case 'w': wordm = 1; break;
        case 'x': linem = 1; break;
        case 's': nomsg = 1; break;
        case 'v': invert = 1; break;
        case 'm': if (sfu_parse_count(optarg, &maxc, 0)) sfu_die_code(2, "invalid max count"); break;
        case 'n': lnum = 1; break;
        case 'H': with_name = 1; break;
        case 'h': with_name = 0; break;
        case 'o': onlym = 1; break;
        case 'q': quiet = 1; break;
        case 'L': list = 2; break;
        case 'l': list = 1; break;
        case 'c': count = 1; break;
        case 'r': case 'R': sfu_die_code(2, "recursive search is not available on sandfleaOS yet (no directory listing in the kernel ABI)");
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("grep (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(2);
        }
    }
    if (!have_e) {
        if (optind >= argc) { fprintf(stderr, "Usage: grep [OPTION]... PATTERNS [FILE]...\n"); sfu_usage_error(2); }
        add_pats(argv[optind++]);
    }
    if (mode != M_FIXED) {
        res = calloc(npats, sizeof *res);
        for (size_t k = 0; k < npats; k++) {
            int fl = (mode == M_ERE ? REG_EXTENDED : 0) | (icase ? REG_ICASE : 0);
            int e = regcomp(&res[k], pats[k], fl);
            if (e) {
                char msg[128]; regerror(e, &res[k], msg, sizeof msg);
                sfu_die_code(2, "%s", msg);
            }
        }
    }
    int nfiles = argc - optind;
    if (with_name < 0) with_name = nfiles > 1;
    int any = 0, err = 0, i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        const char *name = path && strcmp(path, "-") ? path : "(standard input)";
        int fd;
        if (!path || !strcmp(path, "-")) fd = 0;
        else {
            fd = sfu_open(path, O_RDONLY, 0);
            if (fd < 0) { if (!nomsg) sfu_warn_errno(path); err = 1; continue; }
        }
        long long sel = grep_fd(fd, name);
        sfu_close_in(fd);
        if (sel < 0) { if (!nomsg) sfu_warn_errno(name); err = 1; continue; }
        if (sel > 0) any = 1;
        if (quiet && any) return sfu_finish(0);
        if (count) { if (with_name) printf("%s:", name); printf("%lld\n", sel); }
        if (list == 1 && sel > 0) puts(name);
        if (list == 2 && sel == 0) puts(name);
    } while (++i < argc);
    if (err && !(quiet && any)) return sfu_finish(2);
    return sfu_finish(any ? 0 : 1);
}
