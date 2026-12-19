/* disptest - display/window/surface imports with edge-case arguments.
 *
 *   wasm ostest/disptest.wasm [ONLY]          safe checks (D1..D4)
 *   wasm ostest/disptest.wasm --unsafe CASE   hostile call, may crash the kernel:
 *       rect-xwrap   presentRect(x=0x7FFFFFFF, w=1): x+w overflows int32
 *       rect-ywrap   presentRect(y=0x7FFFFFFF, h=1)
 *
 * Run from the shell with no WM: present() then blits to the hardware
 * framebuffer, so the bounds checks in presentRect matter.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sf.h"
#include "sft.h"

static uint32_t memsize(void) { return (uint32_t)__builtin_wasm_memory_size(0) * 65536u; }

static void t_present(uint32_t *fb, sf_size s)
{
    for (int i = 0; i < s.w * s.h; i++) fb[i] = 0xFF203040;
    sft_check(sf_display_present(fb) == 0, "D2.1", "present full screen", "");
    /* rects that need clamping: must return without touching memory outside the screen */
    struct { int x, y, w, h; const char *what; } r[] = {
        { -100, -100, 200, 200, "negative x/y" },
        { 0, 0, 100000, 100000, "huge w/h" },
        { s.w - 10, s.h - 10, 50, 50, "overhangs bottom-right" },
        { 5000, 5000, 10, 10, "entirely off screen" },
        { 0, 0, 0, 0, "zero size" },
        { 10, 10, -5, -5, "negative size" },
        { -2000000000, 0, 2000000100, 10, "x very negative, w huge" },
    };
    for (unsigned i = 0; i < sizeof r / sizeof r[0]; i++) {
        char id[16], what[64];
        snprintf(id, sizeof id, "D2.%u", i + 2);
        snprintf(what, sizeof what, "presentRect %s returns cleanly", r[i].what);
        int rc = sf_display_present_rect(fb, r[i].x, r[i].y, r[i].w, r[i].h);
        sft_check(rc == 0, id, what, "rc %d", rc);
    }
    /* buffer offset that leaves less than a screen of memory */
    int rc = __sf_display_present(memsize() - 64);
    sft_check(rc != 0, "D2.9", "present from an offset with < 1 screen of memory left -> error", "rc %d", rc);
    rc = __sf_display_present_rect(memsize() - 64, 0, 0, s.w, s.h);
    sft_check(1, "D2.10", "presentRect from an offset near the end returns", "rc %d (rows past the end are skipped)", rc);
}

static void t_windows(void)
{
    static int h[200];
    int n = 0, last = 0;
    while (n < 200) {
        last = sf_window_create("t", 64, 64, 0);
        if (last < 0) break;
        h[n++] = last;
    }
    sft_note("created %d windows before failure (rc %d)", n, last);
    sft_check(n == 128 && last == -2, "D3.1", "window.create stops at 128 with -2", "%d created, rc %d", n, last);
    int bad = 0;
    for (int i = 0; i < n; i++) if (sf_window_destroy(h[i]) != 0) bad++;
    sft_check(bad == 0, "D3.2", "destroy all", "%d errors", bad);
    sft_check(n == 0 || sf_window_destroy(h[0]) != 0, "D3.3", "destroy a stale handle -> error", "");
    sft_check(n == 0 || __sf_surface_commit(h[0]) != 0, "D3.4", "commit on a stale handle -> error", "");
    int w = sf_window_create("again", 64, 64, 0);
    sft_check(w >= 0, "D3.5", "create works again after destroying all", "rc %d", w);
    /* title pointer past the end / huge length */
    int rc = __sf_window_set_title(w, (const char *)(uintptr_t)(memsize() - 4), 1000);
    sft_check(rc == 0, "D3.6", "setTitle with a title running off the end is clamped", "rc %d", rc);
    rc = __sf_window_set_title(w, (const char *)(uintptr_t)(memsize() + 100), 10);
    sft_check(1, "D3.7", "setTitle with pointer beyond memory returns", "rc %d", rc);
    /* surface pointing outside linear memory: attach should refuse */
    rc = __sf_surface_attach(w, memsize() - 16, 64, 64, 256);
    sft_check(rc != 0, "D3.8", "surface.attach with a buffer past the end of memory -> error", "rc %d (accepted; validated only when the WM blits?)", rc);
    rc = __sf_surface_attach(w, 0, 0x10000, 0x10000, 0);
    sft_check(rc != 0, "D3.9", "surface.attach 65536x65536 (16 GiB) -> error", "rc %d", rc);
    sf_window_destroy(w);
    sft_check(__sf_window_set_size(0x7fff0000, 1, 1) != 0, "D3.10", "setSize on a bogus handle -> error", "");
}

static void t_events(void)
{
    int w = sf_window_create("ev", 32, 32, 0);
    sf_event ev[4];
    int n = sf_poll_events(w, ev, 4);
    sft_check(n >= 0, "D4.1", "winput.poll on own window returns", "rc %d", n);
    n = __sf_winput_poll(w, (void *)(uintptr_t)(memsize() - 8), 4);
    sft_check(n <= 0, "D4.2", "winput.poll into a buffer past the end -> no write", "rc %d", n);
    sf_window_destroy(w);
}

int main(int argc, char **argv)
{
    const char *unsafe = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help")) {
            puts("usage: disptest [ONLY] | disptest --unsafe rect-xwrap|rect-ywrap\n"
                 "  Display/window edge cases (D1..D4); run from the shell without a WM.");
            return 0;
        }
        if (!strcmp(argv[i], "--unsafe") && i + 1 < argc) unsafe = argv[++i];
        else sft_only = argv[i];
    }
    sf_size s = sf_display_size();
    sft_check(s.w > 0 && s.h > 0, "D1.1", "getResolution", "%dx%d", s.w, s.h);
    uint32_t *fb = sf_display_claim();
    sft_check(fb != NULL && (uint32_t)(uintptr_t)fb + (uint32_t)(s.w * s.h * 4) <= memsize(), "D1.2",
              "claimBuffer returns a screen-sized buffer inside memory", "offset %p", (void *)fb);
    if (unsafe) {
        int xw = !strcmp(unsafe, "rect-xwrap");
        printf("disptest: presentRect(%s)\n", xw ? "x=0x7FFFFFFF, y=0, w=1, h=1" : "x=0, y=0x7FFFFFFF, w=1, h=1");
        fflush(stdout);
        int rc = xw ? sf_display_present_rect(fb, 0x7FFFFFFF, 0, 1, 1) : sf_display_present_rect(fb, 0, 0x7FFFFFFF, 1, 1);
        printf("PASS  D5.1  kernel survived (rc %d)\n", rc);
        return 0;
    }
    if (sft_want("D2")) t_present(fb, s);
    if (sft_want("D3")) t_windows();
    if (sft_want("D4")) t_events();
    return sft_done("disptest");
}
