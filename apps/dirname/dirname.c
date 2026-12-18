/* dirname - strip the last component from file names (GNU-compatible). */
#include "sfu.h"
#include <getopt.h>
#include <string.h>

static const char usage[] =
"Usage: dirname [OPTION] NAME...\n"
"Output each NAME with its last non-slash component and trailing slashes\n"
"removed; if NAME contains no /'s, output '.' (meaning the current directory).\n\n"
"  -z, --zero     end each output line with NUL, not newline\n"
"      --help     display this help and exit\n";

static void dir(const char *s, int z)
{
    size_t n = strlen(s);
    while (n > 1 && s[n - 1] == '/') n--;   /* trailing slashes */
    while (n > 0 && s[n - 1] != '/') n--;   /* last component */
    while (n > 1 && s[n - 1] == '/') n--;   /* slashes before it */
    if (n == 0) fputs(".", stdout);
    else fwrite(s, 1, n, stdout);
    putchar(z ? '\0' : '\n');
}

int main(int argc, char **argv)
{
    sfu_init("dirname");
    static const struct option lo[] = {
        {"zero", no_argument, 0, 'z'}, {"help", no_argument, 0, 'h'},
        {"version", no_argument, 0, 'V'}, {0, 0, 0, 0}};
    int z = 0, c;
    while ((c = getopt_long(argc, argv, "+z", lo, NULL)) != -1) {
        switch (c) {
        case 'z': z = 1; break;
        case 'h': fputs(usage, stdout); return sfu_finish(0);
        case 'V': puts("dirname (sandflea apps) 0.1.0"); return sfu_finish(0);
        default: sfu_usage_error(1);
        }
    }
    if (optind >= argc) { sfu_warn("missing operand"); sfu_usage_error(1); }
    for (int i = optind; i < argc; i++) dir(argv[i], z);
    return sfu_finish(0);
}
