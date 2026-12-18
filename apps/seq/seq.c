/* seq - print a sequence of numbers (GNU-compatible subset). */
#include "sfu.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
"Usage: seq [OPTION]... LAST\n"
"  or:  seq [OPTION]... FIRST LAST\n"
"  or:  seq [OPTION]... FIRST INCREMENT LAST\n"
"Print numbers from FIRST to LAST, in steps of INCREMENT.\n\n"
"  -f, --format=FORMAT      use printf style floating-point FORMAT\n"
"  -s, --separator=STRING   use STRING to separate numbers (default: \\n)\n"
"  -w, --equal-width        equalize width by padding with leading zeroes\n"
"      --help               display this help and exit\n\n"
"If FIRST or INCREMENT is omitted, it defaults to 1. FIRST, INCREMENT and\n"
"LAST are floating point values; INCREMENT may be negative.\n";

static int isnum(const char *s)
{
    char *e;
    if (!*s) return 0;
    strtod(s, &e);
    return *e == 0 && !strpbrk(s, "xXnNiI");   /* no hex / nan / inf */
}

static int frac_digits(const char *s)
{
    const char *d = strchr(s, '.');
    if (!d) return 0;
    int n = 0;
    for (d++; isdigit((unsigned char)*d); d++) n++;
    return n;
}

int main(int argc, char **argv)
{
    sfu_init("seq");
    const char *sep = "\n", *fmt = NULL;
    int eqw = 0, i = 1;
    for (; i < argc; i++) {
        const char *a = argv[i];
        if (a[0] != '-' || !a[1] || isnum(a)) break;  /* negative numbers are operands */
        if (!strcmp(a, "--")) { i++; break; }
        if (!strcmp(a, "--help")) { fputs(usage, stdout); return sfu_finish(0); }
        if (!strcmp(a, "--version")) { puts("seq (sandflea apps) 0.1.0"); return sfu_finish(0); }
        if (!strcmp(a, "-w") || !strcmp(a, "--equal-width")) { eqw = 1; continue; }
        if (!strcmp(a, "-s") || !strcmp(a, "--separator")) { if (++i >= argc) sfu_die("option requires an argument -- 's'"); sep = argv[i]; continue; }
        if (!strncmp(a, "-s", 2)) { sep = a + 2; continue; }
        if (!strncmp(a, "--separator=", 12)) { sep = a + 12; continue; }
        if (!strcmp(a, "-f") || !strcmp(a, "--format")) { if (++i >= argc) sfu_die("option requires an argument -- 'f'"); fmt = argv[i]; continue; }
        if (!strncmp(a, "-f", 2)) { fmt = a + 2; continue; }
        if (!strncmp(a, "--format=", 9)) { fmt = a + 9; continue; }
        sfu_warn("invalid option -- '%s'", a + 1);
        sfu_usage_error(1);
    }
    int n = argc - i;
    if (n < 1) { sfu_warn("missing operand"); sfu_usage_error(1); }
    if (n > 3) { sfu_warn("extra operand '%s'", argv[i + 3]); sfu_usage_error(1); }
    for (int k = i; k < argc; k++) if (!isnum(argv[k])) { sfu_warn("invalid floating point argument: '%s'", argv[k]); sfu_usage_error(1); }
    const char *sf = n >= 2 ? argv[i] : "1", *si = n == 3 ? argv[i + 1] : "1", *sl = argv[argc - 1];
    double first = strtod(sf, NULL), incr = strtod(si, NULL), last = strtod(sl, NULL);
    if (incr == 0) sfu_die("invalid Zero increment value: '%s'", si);
    if (eqw && fmt) sfu_die("format string may not be specified when printing equal width strings");
    int prec = frac_digits(sf) > frac_digits(si) ? frac_digits(sf) : frac_digits(si);
    char fbuf[64];
    if (!fmt) {
        if (eqw) {
            char a[64], b[64];
            int wa = snprintf(a, sizeof a, "%.*f", prec, first);
            int wb = snprintf(b, sizeof b, "%.*f", prec, last);
            int w = wa > wb ? wa : wb;
            snprintf(fbuf, sizeof fbuf, "%%0%d.%df", w, prec);
        } else snprintf(fbuf, sizeof fbuf, "%%.%df", prec);
        fmt = fbuf;
    } else {
        /* exactly one floating-point directive allowed */
        const char *p = fmt; int dirs = 0;
        for (; *p; p++) if (*p == '%') { if (p[1] == '%') { p++; continue; } dirs++;
            const char *q = p + 1; while (*q && strchr("-+ #0'123456789.", *q)) q++;
            if (!*q || !strchr("eEfgGaA", *q)) sfu_die("format '%s' has unknown %%%c directive", fmt, *q ? *q : ' '); }
        if (dirs != 1) sfu_die("format '%s' has %s %% directive", fmt, dirs ? "too many" : "no");
    }
    int printed = 0;
    for (unsigned long long k = 0;; k++) {
        double v = first + (double)k * incr;
        if (incr > 0 ? v > last + fabs(incr) * 1e-10 : v < last - fabs(incr) * 1e-10) break;
        if (printed) fputs(sep, stdout);
        if (v == 0) v = 0; /* no "-0" */
        printf(fmt, v);
        printed = 1;
    }
    if (printed) putchar('\n');
    return sfu_finish(0);
}
