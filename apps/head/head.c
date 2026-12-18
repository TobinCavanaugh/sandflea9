/* head - output the first part of files (GNU-compatible subset). */
#include "sfu.h"
#include <ctype.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: head [OPTION]... [FILE]...\n"
"Print the first 10 lines of each FILE to standard output.\n"
"With more than one FILE, precede each with a header giving the file name.\n"
"With no FILE, or when FILE is -, read standard input.\n\n"
"  -c, --bytes=[-]NUM   print the first NUM bytes; with a leading '-',\n"
"                       print all but the last NUM bytes\n"
"  -n, --lines=[-]NUM   print the first NUM lines instead of 10; with a\n"
"                       leading '-', print all but the last NUM lines\n"
"  -NUM                 same as -n NUM\n"
"  -q, --quiet          never print headers giving file names\n"
"  -v, --verbose        always print headers giving file names\n"
"      --help           display this help and exit\n\n"
"NUM may have a multiplier suffix: b 512, K 1024, M 1024*1024, G.\n";

static int head_lines(sfu_rd *r, unsigned long long n, int allbut)
{
    char *s; ssize_t len;
    if (!allbut) {
        while (n > 0 && (len = sfu_rd_line(r, &s)) >= 0) { fwrite(s, 1, (size_t)len, stdout); n--; }
        return n > 0 && len == -2 ? -1 : 0;
    }
    sfu_lines l = {0};
    if (sfu_lines_read(&l, r) < 0) { sfu_lines_free(&l); return -1; }
    for (size_t i = 0; n < l.len && i < l.len - n; i++) {
        fwrite(l.v[i], 1, l.n[i], stdout);
        if (i + 1 < l.len || l.last_nl) putchar('\n');
    }
    sfu_lines_free(&l);
    return 0;
}

static int head_bytes(sfu_rd *r, unsigned long long n, int allbut)
{
    if (!allbut) {
        char buf[4096];
        while (n > 0) {
            ssize_t got = sfu_rd_bytes(r, buf, n < sizeof buf ? n : sizeof buf);
            if (got < 0) return -1;
            if (got == 0) break;
            fwrite(buf, 1, (size_t)got, stdout);
            n -= (unsigned long long)got;
        }
        return 0;
    }
    size_t len; char *all = sfu_rd_all(r, &len);
    if (!all) return -1;
    if (n < len) fwrite(all, 1, len - n, stdout);
    free(all);
    return 0;
}

int main(int argc, char **argv)
{
    sfu_init("head");
    static const struct option lo[] = {
        {"bytes", required_argument, 0, 'c'}, {"lines", required_argument, 0, 'n'},
        {"quiet", no_argument, 0, 'q'}, {"silent", no_argument, 0, 'q'},
        {"verbose", no_argument, 0, 'v'}, {"help", no_argument, 0, 'h'},
        {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    unsigned long long count = 10;
    int bytes = 0, allbut = 0, hdr = -1, c, rc = 0;

    /* legacy -NUM */
    if (argc > 1 && argv[1][0] == '-' && isdigit((unsigned char)argv[1][1])) {
        if (sfu_parse_count(argv[1] + 1, &count, 1)) sfu_die("invalid number of lines: '%s'", argv[1] + 1);
        argv[1] = argv[0]; argv++; argc--;
    }
    while ((c = getopt_long(argc, argv, "c:n:qv", lo, NULL)) != -1) {
        switch (c) {
        case 'c': case 'n': {
            const char *a = optarg;
            allbut = 0;
            if (*a == '-') { allbut = 1; a++; } else if (*a == '+') a++;
            if (sfu_parse_count(a, &count, 1))
                sfu_die("invalid number of %s: '%s'", c == 'c' ? "bytes" : "lines", optarg);
            bytes = (c == 'c');
            break;
        }
        case 'q': hdr = 0; break;
        case 'v': hdr = 1; break;
        case 'h': fputs(usage, stdout); return sfu_finish(0);
        case 'V': puts("head (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int nfiles = argc - optind;
    if (hdr < 0) hdr = nfiles > 1;
    int i = optind, first = 1;
    do {
        const char *path = i < argc ? argv[i] : NULL;
        int fd = sfu_open_in(path);
        if (fd < 0) { rc = 1; continue; }
        if (hdr) {
            printf("%s==> %s <==\n", first ? "" : "\n", path && strcmp(path, "-") ? path : "standard input");
        }
        first = 0;
        sfu_rd r; sfu_rd_init(&r, fd);
        int e = bytes ? head_bytes(&r, count, allbut) : head_lines(&r, count, allbut);
        if (e) { sfu_warn_errno(path ? path : "standard input"); rc = 1; }
        sfu_rd_free(&r); sfu_close_in(fd);
    } while (++i < argc);
    return sfu_finish(rc);
}
