/* cp - copy files (regular files only; no directories yet). */
#include "sfu.h"
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char usage[] =
"Usage: cp [OPTION]... SOURCE DEST\n"
"  or:  cp [OPTION]... SOURCE... DIRECTORY/\n"
"Copy SOURCE to DEST, or multiple SOURCE(s) into DIRECTORY.\n\n"
"  -f, --force          (accepted; existing files are always overwritten)\n"
"  -n, --no-clobber     do not overwrite an existing file\n"
"  -v, --verbose        explain what is being done\n"
"      --help           display this help and exit\n\n"
"sandfleaOS notes:\n"
"  * The kernel cannot tell files from directories yet, so to copy into a\n"
"    directory either give several SOURCEs or end DEST with '/'.\n"
"  * Directories cannot be copied (-r) and timestamps are not preserved.\n"
"  * The kernel does not truncate files yet: copying over a LONGER existing\n"
"    file leaves its old tail behind; cp warns and exits 1 when that happens.\n"
"  * Paths on other drives use //NAME/..., e.g. //B/notes.txt\n";

static int noclobber, verbose;

static int exists(const char *p)
{
    int fd = sfu_open(p, O_RDONLY, 0);
    if (fd < 0) return 0;
    close(fd);
    return 1;
}

static int write_all(int fd, const void *buf, size_t n)
{
    const char *p = buf;
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0) { if (errno == EINTR) continue; return -1; }
        if (w == 0) { errno = ENOSPC; return -1; }
        p += w; n -= (size_t)w;
    }
    return 0;
}

static int copy(const char *src, const char *dst)
{
    if (!strcmp(src, dst)) { sfu_warn("'%s' and '%s' are the same file", src, dst); return 1; }
    if (noclobber && exists(dst)) return 0;
    /* Read the whole source and close it BEFORE opening the destination:
     * the kernel keeps one global "active drive", and opening a //B/ path
     * switches it, so reading an already-open drive-A file afterwards would
     * read drive B's blocks (see notes in README). */
    int in = sfu_open(src, O_RDONLY, 0);
    if (in < 0) { sfu_warn("cannot stat '%s': %s", src, strerror(errno)); return 1; }
    size_t cap = 65536, total = 0; char *data = malloc(cap); ssize_t n; int rc = 0;
    if (!data) { sfu_warn("out of memory"); close(in); return 1; }
    for (;;) {
        if (total == cap) {
            char *nd = realloc(data, cap * 2);
            if (!nd) { sfu_warn("'%s': file too large to copy (out of memory)", src); free(data); close(in); return 1; }
            data = nd; cap *= 2;
        }
        n = read(in, data + total, cap - total);
        if (n < 0) { if (errno == EINTR) continue; sfu_warn("error reading '%s': %s", src, strerror(errno)); free(data); close(in); return 1; }
        if (n == 0) break;
        total += (size_t)n;
    }
    close(in);
    int out = sfu_open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) { sfu_warn("cannot create regular file '%s': %s", dst, strerror(errno)); free(data); return 1; }
    if (write_all(out, data, total)) { sfu_warn("error writing '%s': %s", dst, strerror(errno)); rc = 1; }
    free(data);
    off_t end = lseek(out, 0, SEEK_END);
    if (!rc && end > (off_t)total) {
        sfu_warn("'%s': %lld stale bytes remain past the copied data (the kernel cannot truncate files yet)",
                 dst, (long long)(end - (off_t)total));
        rc = 1;
    }
    if (close(out)) { sfu_warn_errno(dst); rc = 1; }
    if (!rc && verbose) printf("'%s' -> '%s'\n", src, dst);
    return rc;
}

int main(int argc, char **argv)
{
    sfu_init("cp");
    static const struct option lo[] = {
        {"force", no_argument, 0, 'f'}, {"no-clobber", no_argument, 0, 'n'},
        {"verbose", no_argument, 0, 'v'}, {"recursive", no_argument, 0, 'r'},
        {"help", no_argument, 0, 1}, {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, rc = 0;
    while ((c = getopt_long(argc, argv, "fnvrR", lo, NULL)) != -1) {
        switch (c) {
        case 'f': break;
        case 'n': noclobber = 1; break;
        case 'v': verbose = 1; break;
        case 'r': case 'R': sfu_die("copying directories is not supported on sandfleaOS yet (no directory listing/creation in the kernel ABI)");
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("cp (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int n = argc - optind;
    if (n < 1) { sfu_warn("missing file operand"); sfu_usage_error(1); }
    if (n < 2) { sfu_warn("missing destination file operand after '%s'", argv[optind]); sfu_usage_error(1); }
    const char *dest = argv[argc - 1];
    size_t dl = strlen(dest);
    int into_dir = n > 2 || (dl && dest[dl - 1] == '/');
    for (int i = optind; i < argc - 1; i++) {
        if (!into_dir) { rc |= copy(argv[i], dest); continue; }
        const char *b = strrchr(argv[i], '/');
        b = b ? b + 1 : argv[i];
        char *path = malloc(dl + strlen(b) + 2);
        sprintf(path, "%s%s%s", dest, (dl && dest[dl - 1] == '/') ? "" : "/", b);
        rc |= copy(argv[i], path);
        free(path);
    }
    return sfu_finish(rc);
}
