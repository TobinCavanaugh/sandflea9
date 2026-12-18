/* rev - reverse the characters of each line (util-linux compatible, bytes). */
#include "sfu.h"
#include <getopt.h>
#include <string.h>

static const char usage[] =
"Usage: rev [FILE]...\n"
"Reverse lines characterwise. With no FILE, or when FILE is -, read stdin.\n"
"(Bytes are reversed; multi-byte UTF-8 sequences are kept intact.)\n";

/* Reverse UTF-8 aware: keep each code point's bytes in order. */
static void put_rev(const char *s, size_t n)
{
    size_t i = n;
    while (i > 0) {
        size_t end = i;
        i--;
        while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80 && end - i < 4) i--;
        if (((unsigned char)s[i] & 0xC0) == 0x80) { i = end - 1; } /* stray byte */
        fwrite(s + i, 1, end - i, stdout);
    }
}

int main(int argc, char **argv)
{
    sfu_init("rev");
    static const struct option lo[] = {{"help", no_argument, 0, 'h'},
        {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    int c, rc = 0;
    while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
        if (c == 'h') { fputs(usage, stdout); return sfu_finish(0); }
        if (c == 'V') { puts("rev (sandflea apps) 0.1.0"); return sfu_finish(0); }
        sfu_usage_error(1);
    }
    int i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) { rc = 1; continue; }
        sfu_rd r; sfu_rd_init(&r, fd);
        char *s; ssize_t n;
        while ((n = sfu_rd_line(&r, &s)) >= 0) {
            int nl = n > 0 && s[n - 1] == '\n';
            put_rev(s, (size_t)n - nl);
            if (nl) putchar('\n');
        }
        if (n == -2) { sfu_warn_errno(path ? path : "-"); rc = 1; }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    return sfu_finish(rc);
}
