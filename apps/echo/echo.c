/* echo - print arguments.  GNU-compatible: -n -e -E, combined (-ne). */
#include "sfu.h"
#include <stdio.h>
#include <string.h>

static const char usage[] =
"Usage: echo [-neE] [STRING]...\n"
"Print the STRINGs separated by spaces, followed by a newline.\n\n"
"  -n   do not print the trailing newline\n"
"  -e   interpret backslash escapes\n"
"  -E   do not interpret backslash escapes (default)\n\n"
"With -e: \\\\ \\a \\b \\c (stop output) \\e \\f \\n \\r \\t \\v \\0NNN \\xHH\n";

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Returns 1 if \c was seen (stop all output). */
static int put_escaped(const char *s)
{
    for (; *s; s++) {
        if (*s != '\\' || !s[1]) { putchar(*s); continue; }
        int c = *++s, v, i;
        switch (c) {
        case '\\': putchar('\\'); break;
        case 'a': putchar('\a'); break;
        case 'b': putchar('\b'); break;
        case 'c': return 1;
        case 'e': putchar(0x1b); break;
        case 'f': putchar('\f'); break;
        case 'n': putchar('\n'); break;
        case 'r': putchar('\r'); break;
        case 't': putchar('\t'); break;
        case 'v': putchar('\v'); break;
        case '0':
            for (v = 0, i = 0; i < 3 && s[1] >= '0' && s[1] <= '7'; i++) v = v * 8 + (*++s - '0');
            putchar(v);
            break;
        case 'x':
            if (hexval(s[1]) < 0) { putchar('\\'); putchar('x'); break; }
            for (v = 0, i = 0; i < 2 && hexval(s[1]) >= 0; i++) v = v * 16 + hexval(*++s);
            putchar(v);
            break;
        default: putchar('\\'); putchar(c); break;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    sfu_init("echo");
    if (argc == 2 && strcmp(argv[1], "--help") == 0) { fputs(usage, stdout); return sfu_finish(0); }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) { puts("echo (sandflea apps) 0.1.0"); return sfu_finish(0); }
    int nl = 1, esc = 0, i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        const char *p = argv[i] + 1;
        if (strspn(p, "neE") != strlen(p)) break; /* not an option: print it */
        for (; *p; p++) {
            if (*p == 'n') nl = 0;
            else if (*p == 'e') esc = 1;
            else esc = 0;
        }
    }
    for (int first = 1; i < argc; i++, first = 0) {
        if (!first) putchar(' ');
        if (esc ? put_escaped(argv[i]) : (fputs(argv[i], stdout), 0)) return sfu_finish(0);
    }
    if (nl) putchar('\n');
    return sfu_finish(0);
}
