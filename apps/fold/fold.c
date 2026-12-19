/* fold - wrap each input line to fit in specified width (GNU subset). */
#include "sfu.h"
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: fold [OPTION]... [FILE]...\n"
"Wrap input lines in each FILE, writing to standard output.\n"
"  -b, --bytes         count bytes rather than columns\n"
"  -s, --spaces        break at spaces\n"
"  -w, --width=WIDTH   use WIDTH columns instead of 80\n";

static int bytes_mode, spaces;
static size_t width = 80;

static size_t adv(size_t col, unsigned char c)
{
    if (bytes_mode) return col + 1;
    if (c == '\b') return col ? col - 1 : 0;
    if (c == '\r') return 0;
    if (c == '\t') return col + 8 - col % 8;
    return col + 1;
}

static void fold_line(const char *s, size_t n)
{
    static char *buf; static size_t cap;
    if (cap < n + 1) { cap = n + 1; buf = realloc(buf, cap); }
    size_t len = 0, col = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n') { fwrite(buf, 1, len, stdout); putchar('\n'); len = col = 0; continue; }
    again:
        if (adv(col, c) > width) {
            if (spaces) {
                size_t k = len;
                while (k > 0 && buf[k - 1] != ' ' && buf[k - 1] != '\t') k--;
                if (k > 0) {
                    fwrite(buf, 1, k, stdout); putchar('\n');
                    memmove(buf, buf + k, len - k); len -= k;
                    col = 0;
                    for (size_t j = 0; j < len; j++) col = adv(col, (unsigned char)buf[j]);
                    goto again;
                }
            }
            if (len == 0) { buf[len++] = (char)c; col = adv(col, c); continue; }
            fwrite(buf, 1, len, stdout); putchar('\n'); len = col = 0;
            goto again;
        }
        buf[len++] = (char)c;
        col = adv(col, c);
    }
    fwrite(buf, 1, len, stdout);
}

int main(int argc, char **argv)
{
    sfu_init("fold");
    static const struct option lo[] = {{"bytes", no_argument, 0, 'b'}, {"spaces", no_argument, 0, 's'},
        {"width", required_argument, 0, 'w'}, {"help", no_argument, 0, 'h'}, {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    /* accept the obsolete -NUM form */
    for (int i = 1; i < argc && argv[i][0] == '-' && argv[i][1] >= '0' && argv[i][1] <= '9'; i++) {
        static char w[32]; snprintf(w, sizeof w, "-w%s", argv[i] + 1); argv[i] = w;
    }
    int c, rc = 0;
    unsigned long long w;
    while ((c = getopt_long(argc, argv, "bsw:", lo, NULL)) != -1) {
        switch (c) {
        case 'b': bytes_mode = 1; break;
        case 's': spaces = 1; break;
        case 'w': if (sfu_parse_count(optarg, &w, 0) || w == 0) sfu_die("invalid number of columns: '%s'", optarg); width = (size_t)w; break;
        case 'h': fputs(usage, stdout); return sfu_finish(0);
        case 'V': puts("fold (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) { rc = 1; continue; }
        sfu_rd r; sfu_rd_init(&r, fd);
        char *s; ssize_t n;
        while ((n = sfu_rd_line(&r, &s)) >= 0) fold_line(s, (size_t)n);
        if (n == -2) { sfu_warn_errno(path ? path : "-"); rc = 1; }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    return sfu_finish(rc);
}
