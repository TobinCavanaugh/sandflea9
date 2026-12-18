/* nl - number lines of files (GNU-compatible subset, no section delimiters). */
#include "sfu.h"
#include <getopt.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: nl [OPTION]... [FILE]...\n"
"Write each FILE to standard output, with line numbers added.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -b, --body-numbering=STYLE      use STYLE for numbering body lines\n"
"  -i, --line-increment=NUMBER     line number increment at each line\n"
"  -n, --number-format=FORMAT      insert line numbers according to FORMAT\n"
"  -s, --number-separator=STRING   add STRING after (possible) line number\n"
"  -v, --starting-line-number=NUMBER  first line number\n"
"  -w, --number-width=NUMBER       use NUMBER columns for line numbers\n"
"      --help                      display this help and exit\n\n"
"Default options are: -bt -i1 -nrn -s<TAB> -v1 -w6\n\n"
"STYLE is one of:\n"
"  a      number all lines\n"
"  t      number only nonempty lines\n"
"  n      number no lines\n"
"  pBRE   number only lines that contain a match for the basic regular\n"
"         expression, BRE\n\n"
"FORMAT is one of:\n"
"  ln     left justified, no leading zeros\n"
"  rn     right justified, no leading zeros\n"
"  rz     right justified, leading zeros\n";

int main(int argc, char **argv)
{
    sfu_init("nl");
    static const struct option lo[] = {
        {"body-numbering", required_argument, 0, 'b'}, {"line-increment", required_argument, 0, 'i'},
        {"number-format", required_argument, 0, 'n'}, {"number-separator", required_argument, 0, 's'},
        {"starting-line-number", required_argument, 0, 'v'}, {"number-width", required_argument, 0, 'w'},
        {"help", no_argument, 0, 1}, {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, style = 't', width = 6, rc = 0;
    long long num = 1, inc = 1;
    const char *fmt = "rn", *sep = "\t";
    regex_t re;
    while ((c = getopt_long(argc, argv, "b:i:n:s:v:w:", lo, NULL)) != -1) {
        switch (c) {
        case 'b':
            if (optarg[0] == 'p') {
                if (regcomp(&re, optarg + 1, 0)) sfu_die("invalid regular expression '%s'", optarg + 1);
                style = 'p';
            } else if (strlen(optarg) == 1 && strchr("atn", optarg[0])) style = optarg[0];
            else sfu_die("invalid body numbering style: '%s'", optarg);
            break;
        case 'i': inc = atoll(optarg); break;
        case 'n':
            if (strcmp(optarg, "ln") && strcmp(optarg, "rn") && strcmp(optarg, "rz"))
                sfu_die("invalid line numbering format: '%s'", optarg);
            fmt = optarg; break;
        case 's': sep = optarg; break;
        case 'v': num = atoll(optarg); break;
        case 'w': width = atoi(optarg); if (width < 1) sfu_die("invalid line number field width: '%s'", optarg); break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("nl (sandflea apps) 0.1.0"); return sfu_finish(0);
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
        while ((n = sfu_rd_line(&r, &s)) >= 0) {
            size_t len = (size_t)n;
            int nl = len && s[len - 1] == '\n';
            if (nl) s[--len] = 0;
            int number = style == 'a' || (style == 't' && len > 0) || (style == 'p' && regexec(&re, s, 0, NULL, 0) == 0);
            if (number) {
                if (!strcmp(fmt, "ln")) printf("%-*lld", width, num);
                else if (!strcmp(fmt, "rz")) printf("%0*lld", width, num);
                else printf("%*lld", width, num);
                fputs(sep, stdout);
                num += inc;
            } else {
                printf("%*s", width + (int)strlen(sep), "");
            }
            fwrite(s, 1, len, stdout);
            putchar('\n');
        }
        if (n == -2) { sfu_warn_errno(path ? path : "-"); rc = 1; }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    return sfu_finish(rc);
}
