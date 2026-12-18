/* basename - strip directory and suffix from file names (GNU-compatible). */
#include "sfu.h"
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: basename NAME [SUFFIX]\n"
"  or:  basename OPTION... NAME...\n"
"Print NAME with any leading directory components removed.\n"
"If specified, also remove a trailing SUFFIX.\n\n"
"  -a, --multiple       support multiple arguments and treat each as a NAME\n"
"  -s, --suffix=SUFFIX  remove a trailing SUFFIX; implies -a\n"
"  -z, --zero           end each output line with NUL, not newline\n"
"      --help           display this help and exit\n";

static void base(const char *in, const char *suffix, int z)
{
    size_t n = strlen(in);
    while (n > 1 && in[n - 1] == '/') n--;          /* strip trailing slashes */
    size_t start = n;
    while (start > 0 && in[start - 1] != '/') start--;
    if (n == 1 && in[0] == '/') start = 0;           /* "/" stays "/" */
    const char *b = in + start;
    size_t len = n - start;
    if (suffix && *suffix) {
        size_t sl = strlen(suffix);
        if (sl < len && memcmp(b + len - sl, suffix, sl) == 0) len -= sl;
    }
    fwrite(b, 1, len, stdout);
    putchar(z ? '\0' : '\n');
}

int main(int argc, char **argv)
{
    sfu_init("basename");
    static const struct option lo[] = {
        {"multiple", no_argument, 0, 'a'}, {"suffix", required_argument, 0, 's'},
        {"zero", no_argument, 0, 'z'}, {"help", no_argument, 0, 'h'},
        {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    int multi = 0, z = 0, c;
    const char *suffix = NULL;
    while ((c = getopt_long(argc, argv, "+as:z", lo, NULL)) != -1) {
        switch (c) {
        case 'a': multi = 1; break;
        case 's': suffix = optarg; multi = 1; break;
        case 'z': z = 1; break;
        case 'h': fputs(usage, stdout); return sfu_finish(0);
        case 'V': puts("basename (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    int n = argc - optind;
    if (n < 1) { sfu_warn("missing operand"); sfu_usage_error(1); }
    if (!multi) {
        if (n > 2) { sfu_warn("extra operand '%s'", argv[optind + 2]); sfu_usage_error(1); }
        base(argv[optind], n == 2 ? argv[optind + 1] : NULL, z);
    } else {
        for (int i = optind; i < argc; i++) base(argv[i], suffix, z);
    }
    return sfu_finish(0);
}
