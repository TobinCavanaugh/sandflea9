/* tac - concatenate and print files in reverse line order (GNU-compatible). */
#include "sfu.h"
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: tac [OPTION]... [FILE]...\n"
"Write each FILE to standard output, last line first.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -b, --before             attach the separator before instead of after\n"
"  -s, --separator=STRING   use STRING as the separator instead of newline\n"
"      --help               display this help and exit\n";

/* Split buf into records at each non-overlapping occurrence of sep and print
 * them last-first. Records end with sep (or, with -b, begin with it). */
static void tac_buf(const char *buf, size_t len, const char *sep, size_t sl, int before)
{
    size_t *cut = NULL, nc = 0, cap = 0;   /* record start offsets */
    if (!before) {
        cut = malloc(sizeof *cut * (cap = 64));
        cut[nc++] = 0;
    }
    for (size_t i = 0; i + sl <= len;) {
        if (memcmp(buf + i, sep, sl) == 0) {
            size_t at = before ? i : i + sl;
            if (nc == cap) cut = realloc(cut, sizeof *cut * (cap = cap ? cap * 2 : 64));
            if (at < len || before) cut[nc++] = at;
            i += sl;
        } else {
            i++;
        }
    }
    if (before && (nc == 0 || cut[0] != 0)) {
        /* leading text before the first separator is its own record */
        if (nc == cap) cut = realloc(cut, sizeof *cut * (cap = cap ? cap * 2 : 64));
        memmove(cut + 1, cut, nc * sizeof *cut);
        cut[0] = 0; nc++;
    }
    size_t end = len;
    for (size_t k = nc; k-- > 0;) {
        fwrite(buf + cut[k], 1, end - cut[k], stdout);
        end = cut[k];
    }
    free(cut);
}

int main(int argc, char **argv)
{
    sfu_init("tac");
    static const struct option lo[] = {
        {"before", no_argument, 0, 'b'}, {"separator", required_argument, 0, 's'},
        {"help", no_argument, 0, 'h'}, {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    int c, before = 0, rc = 0;
    const char *sep = "\n";
    while ((c = getopt_long(argc, argv, "bs:", lo, NULL)) != -1) {
        switch (c) {
        case 'b': before = 1; break;
        case 's': if (!*optarg) sfu_die("separator cannot be empty"); sep = optarg; break;
        case 'h': fputs(usage, stdout); return sfu_finish(0);
        case 'V': puts("tac (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int i = optind;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) { rc = 1; continue; }
        sfu_rd r; sfu_rd_init(&r, fd);
        size_t len; char *buf = sfu_rd_all(&r, &len);
        if (!buf) { sfu_warn_errno(path ? path : "-"); rc = 1; }
        else tac_buf(buf, len, sep, strlen(sep), before);
        free(buf);
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    return sfu_finish(rc);
}
