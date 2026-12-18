/* wc - print newline, word, and byte counts for each file (GNU-compatible). */
#include "sfu.h"
#include <ctype.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char usage[] =
"Usage: wc [OPTION]... [FILE]...\n"
"Print newline, word, and byte counts for each FILE, and a total line if\n"
"more than one FILE is specified. A word is a non-zero-length sequence of\n"
"printable characters delimited by white space.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -c, --bytes            print the byte counts\n"
"  -m, --chars            print the character counts (UTF-8)\n"
"  -l, --lines            print the newline counts\n"
"  -L, --max-line-length  print the maximum display width\n"
"  -w, --words            print the word counts\n"
"      --help             display this help and exit\n\n"
"Counts are printed in the order: newline, word, character, byte, max line length.\n";

typedef struct { unsigned long long l, w, m, c, L; } cnt_t;
static int sl, sw, sm, sc, sL, width;

static int count(int fd, cnt_t *k)
{
    sfu_rd r; sfu_rd_init(&r, fd);
    unsigned char buf[8192]; ssize_t n;
    int inw = 0; unsigned long long col = 0;
    memset(k, 0, sizeof *k);
    while ((n = sfu_rd_bytes(&r, buf, sizeof buf)) > 0) {
        k->c += (unsigned long long)n;
        for (ssize_t i = 0; i < n; i++) {
            unsigned char ch = buf[i];
            if ((ch & 0xC0) != 0x80) k->m++;
            if (ch == '\n') { k->l++; if (col > k->L) k->L = col; col = 0; }
            else if (ch == '\t') col = (col + 8) & ~7ULL;
            else if (ch == '\r' || ch == '\f') { if (col > k->L) k->L = col; col = 0; }
            else if (isprint(ch)) col++;
            if (isspace(ch)) inw = 0;
            else if (!inw && (isprint(ch) || ch >= 0x80)) { inw = 1; k->w++; }
        }
    }
    if (col > k->L) k->L = col;
    sfu_rd_free(&r);
    return n < 0 ? -1 : 0;
}

static void show(const cnt_t *k, const char *name)
{
    const char *sp = "";
    if (sl) { printf("%s%*llu", sp, width, k->l); sp = " "; }
    if (sw) { printf("%s%*llu", sp, width, k->w); sp = " "; }
    if (sm) { printf("%s%*llu", sp, width, k->m); sp = " "; }
    if (sc) { printf("%s%*llu", sp, width, k->c); sp = " "; }
    if (sL) { printf("%s%*llu", sp, width, k->L); sp = " "; }
    if (name) printf(" %s", name);
    putchar('\n');
}

int main(int argc, char **argv)
{
    sfu_init("wc");
    static const struct option lo[] = {
        {"bytes", no_argument, 0, 'c'}, {"chars", no_argument, 0, 'm'},
        {"lines", no_argument, 0, 'l'}, {"max-line-length", no_argument, 0, 'L'},
        {"words", no_argument, 0, 'w'}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, rc = 0;
    while ((c = getopt_long(argc, argv, "cmlLw", lo, NULL)) != -1) {
        switch (c) {
        case 'c': sc = 1; break; case 'm': sm = 1; break; case 'l': sl = 1; break;
        case 'L': sL = 1; break; case 'w': sw = 1; break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("wc (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    if (!(sc || sm || sl || sL || sw)) sl = sw = sc = 1;
    int nf = argc - optind, nopen = nf ? nf : 1;
    int *fds = calloc((size_t)nopen, sizeof *fds);
    /* GNU width rule: digits of the total size of regular files, at least 7
     * if any input is not a regular file; 1 for a single count of one file. */
    unsigned long long total_size = 0; int irregular = 0;
    for (int i = 0; i < nopen; i++) {
        const char *p = nf ? argv[optind + i] : NULL;
        fds[i] = sfu_open_in(p);
        if (fds[i] < 0) { rc = 1; continue; }
        struct stat st;
        if (fstat(fds[i], &st) == 0 && S_ISREG(st.st_mode)) total_size += (unsigned long long)st.st_size;
        else irregular = 1;
    }
    width = 1;
    for (unsigned long long t = total_size; t >= 10; t /= 10) width++;
    if (irregular && width < 7) width = 7;
    if ((sc + sm + sl + sL + sw) == 1 && nopen == 1) width = 1;

    cnt_t tot = {0, 0, 0, 0, 0};
    for (int i = 0; i < nopen; i++) {
        const char *p = nf ? argv[optind + i] : NULL;
        if (fds[i] < 0) continue;
        cnt_t k;
        if (count(fds[i], &k)) { sfu_warn_errno(p ? p : "-"); rc = 1; }
        sfu_close_in(fds[i]);
        show(&k, p);
        tot.l += k.l; tot.w += k.w; tot.m += k.m; tot.c += k.c;
        if (k.L > tot.L) tot.L = k.L;
    }
    if (nf > 1) show(&tot, "total");
    return sfu_finish(rc);
}
