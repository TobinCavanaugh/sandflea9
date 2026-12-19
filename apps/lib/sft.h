/* sft.h - tiny self-checking test harness for the sandfleaOS OS test apps
 * (apps/ostest-style programs installed under ostest/).
 *
 * Each check prints one line:
 *   PASS id  description
 *   FAIL id  description: detail
 *   KNOWN id description: detail (already filed as #N)   -- counted separately
 *   SKIP id  description: reason
 * and sft_done() prints a summary and returns the exit status
 * (1 if any FAIL, else 0). Header-only so it adds nothing to the other apps.
 */
#ifndef SFT_H
#define SFT_H

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SFT_FN static __attribute__((unused))
static int sft_pass, sft_fail, sft_known, sft_skip;
static const char *sft_only __attribute__((unused)); /* run only checks whose id starts with this */

SFT_FN int sft_want(const char *id)
{
    return !sft_only || strncmp(id, sft_only, strlen(sft_only)) == 0;
}

SFT_FN void sft_vline(const char *tag, const char *id, const char *what, const char *fmt, va_list ap)
{
    printf("%-5s %-6s %s", tag, id, what);
    if (fmt && *fmt) {
        fputs(": ", stdout);
        vprintf(fmt, ap);
    }
    fputc('\n', stdout);
    fflush(stdout);
}

/* ok -> PASS, else FAIL with the formatted detail. Returns ok. */
SFT_FN int sft_check(int ok, const char *id, const char *what, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sft_vline(ok ? "PASS" : "FAIL", id, what, ok ? "" : fmt, ap);
    va_end(ap);
    if (ok) sft_pass++; else sft_fail++;
    return ok;
}

/* Like sft_check, but a failure is a known, already-filed bug: printed as KNOWN. */
SFT_FN int sft_known_check(int ok, const char *issue, const char *id, const char *what, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (ok) {
        sft_vline("PASS", id, what, "", ap);
        sft_pass++;
    } else {
        char buf[512];
        vsnprintf(buf, sizeof buf, fmt ? fmt : "", ap);
        printf("KNOWN %-6s %s: %s (%s)\n", id, what, buf, issue);
        fflush(stdout);
        sft_known++;
    }
    va_end(ap);
    return ok;
}

SFT_FN void sft_skipped(const char *id, const char *what, const char *why)
{
    printf("SKIP  %-6s %s: %s\n", id, what, why);
    fflush(stdout);
    sft_skip++;
}

SFT_FN void sft_note(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("      ", stdout);
    vprintf(fmt, ap);
    fputc('\n', stdout);
    va_end(ap);
    fflush(stdout);
}

SFT_FN int sft_done(const char *prog)
{
    printf("%s: %d passed, %d failed, %d known, %d skipped\n",
           prog, sft_pass, sft_fail, sft_known, sft_skip);
    fflush(stdout);
    return sft_fail ? 1 : 0;
}

#endif
