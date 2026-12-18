/* tee - read from standard input and write to standard output and files. */
#include "sfu.h"
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char usage[] =
"Usage: tee [OPTION]... [FILE]...\n"
"Copy standard input to each FILE, and also to standard output.\n\n"
"  -a, --append     append to the given FILEs, do not overwrite\n"
"      --help       display this help and exit\n\n"
"On sandfleaOS standard input is the keyboard (no pipes yet); end it with\n"
"Ctrl-D. The kernel does not truncate files yet, so overwriting a longer\n"
"existing file leaves its old tail; tee warns when that happens.\n";

static int write_all(int fd, const void *buf, size_t n)
{
    const char *p = buf;
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0) { if (errno == EINTR) continue; return -1; }
        if (w == 0) { errno = EIO; return -1; }
        p += w; n -= (size_t)w;
    }
    return 0;
}

int main(int argc, char **argv)
{
    sfu_init("tee");
    static const struct option lo[] = {{"append", no_argument, 0, 'a'},
        {"ignore-interrupts", no_argument, 0, 'i'}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, app = 0, rc = 0;
    while ((c = getopt_long(argc, argv, "ai", lo, NULL)) != -1) {
        switch (c) {
        case 'a': app = 1; break;
        case 'i': break;
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("tee (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int nf = argc - optind;
    int *fds = calloc((size_t)nf + 1, sizeof *fds);
    for (int k = 0; k < nf; k++) {
        const char *p = argv[optind + k];
        fds[k] = sfu_open(p, O_WRONLY | O_CREAT | (app ? O_APPEND : O_TRUNC), 0644);
        if (fds[k] < 0) { sfu_warn_errno(p); rc = 1; continue; }
        if (app) lseek(fds[k], 0, SEEK_END);  /* kernel ignores O_APPEND; seek instead */
    }
    sfu_rd r; sfu_rd_init(&r, 0);
    char buf[4096]; ssize_t n;
    unsigned long long total = 0;
    while ((n = sfu_rd_bytes(&r, buf, sizeof buf)) > 0) {
        if (write_all(1, buf, (size_t)n)) { sfu_warn_errno("standard output"); rc = 1; }
        for (int k = 0; k < nf; k++)
            if (fds[k] >= 0 && write_all(fds[k], buf, (size_t)n)) { sfu_warn_errno(argv[optind + k]); close(fds[k]); fds[k] = -1; rc = 1; }
        total += (unsigned long long)n;
    }
    if (n < 0) { sfu_warn_errno("standard input"); rc = 1; }
    for (int k = 0; k < nf; k++) {
        if (fds[k] < 0) continue;
        if (!app) {
            off_t end = lseek(fds[k], 0, SEEK_END);
            if (end > (off_t)total)
                sfu_warn("%s: kept %lld old bytes past the new end (file truncation not supported by the kernel yet)",
                         argv[optind + k], (long long)(end - (off_t)total));
        }
        if (close(fds[k])) { sfu_warn_errno(argv[optind + k]); rc = 1; }
    }
    return sfu_finish(rc);
}
