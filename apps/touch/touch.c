/* touch - create empty files if they do not exist. */
#include "sfu.h"
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <string.h>
#include <unistd.h>

static const char usage[] =
"Usage: touch [OPTION]... FILE...\n"
"Create each FILE that does not exist as an empty file.\n\n"
"  -c, --no-create   do not create any files\n"
"  -a, -m            (accepted for compatibility)\n"
"      --help        display this help and exit\n\n"
"sandfleaOS note: the kernel cannot set file timestamps yet\n"
"(no fd_filestat_set_times), so existing files are left unchanged and\n"
"-d/-t/-r are rejected.\n";

int main(int argc, char **argv)
{
    sfu_init("touch");
    static const struct option lo[] = {
        {"no-create", no_argument, 0, 'c'}, {"date", required_argument, 0, 'd'},
        {"reference", required_argument, 0, 'r'}, {"help", no_argument, 0, 1},
        {"version", no_argument, 0, 2}, {0, 0, 0, 0}};
    int c, nocreate = 0, rc = 0;
    while ((c = getopt_long(argc, argv, "acmhd:r:t:", lo, NULL)) != -1) {
        switch (c) {
        case 'a': case 'm': case 'h': break;
        case 'c': nocreate = 1; break;
        case 'd': case 'r': case 't':
            sfu_die("setting timestamps is not supported on sandfleaOS yet");
        case 1: fputs(usage, stdout); return sfu_finish(0);
        case 2: puts("touch (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    if (optind >= argc) { sfu_warn("missing file operand"); sfu_usage_error(1); }
    for (int i = optind; i < argc; i++) {
        int fd = sfu_open(argv[i], O_RDONLY, 0);
        if (fd >= 0) { close(fd); continue; }
        if (nocreate) continue;
        fd = sfu_open(argv[i], O_WRONLY | O_CREAT, 0644);
        if (fd < 0) { sfu_warn("cannot touch '%s': %s", argv[i], strerror(errno)); rc = 1; continue; }
        close(fd);
    }
    return sfu_finish(rc);
}
