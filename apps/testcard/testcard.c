/* testcard - first guest exercise of sf.h (sdk/include/sf.h).
 *
 * What this proves, from the shell with NO compositor running (the shell
 * does not start wm; `wm` is a separate command):
 *   - display.getResolution / claimBuffer / present blit straight to the
 *     hardware framebuffer (kern_compositor.c: present() only queues a
 *     WM event when a compositor pid exists and the caller is not it).
 *     BUT the kernel main loop re-renders the terminal over the
 *     framebuffer every iteration unless a compositor is active or the
 *     session owns_framebuffer (doom/quake only; no app-class import sets
 *     it). So a shell app must re-present continuously to stay visible -
 *     that is what the hold loop below does. See the issue draft in
 *     sandflea-apps-notes/issues/ (display-present-overwritten).
 *   - window.create/setTitle/setSize/destroy and surface.attach/commit/
 *     commitRect are accepted and return 0 (a handle for create), but with
 *     no WM nothing composites the window: it is invisible. The visible
 *     pattern below is display.* fullscreen, not the window.
 *   - winput.poll returns 0 events (no WM routes input to the window) and
 *     yields, which doubles as this app's frame pacing: there is no
 *     poll_oneoff/sleep in abi 0, so the loop polls + checks the clock.
 *   - env.get_arg_count/get_arg/getcwd wrappers.
 *
 * The pattern is deterministic: SMPTE-ish color bars, a checkerboard
 * strip, a white border, "SF TESTCARD" + the resolution in a 5x7 font,
 * a gradient, and a progress bar that fills over the run (updated via
 * presentRect once a second). Pixels are 0xAARRGGBB, stride = width*4.
 *
 * Usage: testcard [seconds]   (default 12, clamped 1..3600; exits on its own)
 * Seconds are guest-clock seconds; under QEMU TCG the guest monotonic
 * clock ran ~10x real time in boot tests, so pass e.g. 600 there.
 * Every return code is printed to stdout before/after the pattern, so a
 * screenshot of the shell after exit shows the whole transcript. Note:
 * printf after claimBuffer is deliberate - claimBuffer grows linear
 * memory behind wasi-libc's back, and this checks stdio still works.
 */
#include <sf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WIN_W 320
#define WIN_H 200
static uint32_t win_px[WIN_W * WIN_H]; /* surface backing store (BSS) */

static uint32_t *fb;
static int W, H;

static void rect(int x, int y, int w, int h, uint32_t c)
{
    int xx, yy;
    for (yy = y; yy < y + h; yy++) {
        if (yy < 0 || yy >= H) continue;
        for (xx = x; xx < x + w; xx++) {
            if (xx < 0 || xx >= W) continue;
            fb[yy * W + xx] = c;
        }
    }
}

/* 5x7 font, subset: space A C D E F R S T X 0-9. Rows top..bottom,
 * bit 4 = leftmost pixel. */
static const unsigned char *glyph(char c)
{
    static const unsigned char g_space[7] = {0,0,0,0,0,0,0};
    static const unsigned char g_A[7] = {14,17,17,31,17,17,17};
    static const unsigned char g_C[7] = {14,17,16,16,16,17,14};
    static const unsigned char g_D[7] = {28,18,17,17,17,18,28};
    static const unsigned char g_E[7] = {31,16,16,30,16,16,31};
    static const unsigned char g_F[7] = {31,16,16,30,16,16,16};
    static const unsigned char g_R[7] = {30,17,17,30,20,18,17};
    static const unsigned char g_S[7] = {15,16,16,14,1,1,30};
    static const unsigned char g_T[7] = {31,4,4,4,4,4,4};
    static const unsigned char g_X[7] = {17,17,10,4,10,17,17};
    static const unsigned char g_0[7] = {14,17,19,21,25,17,14};
    static const unsigned char g_1[7] = {4,12,4,4,4,4,14};
    static const unsigned char g_2[7] = {14,17,1,6,8,16,31};
    static const unsigned char g_3[7] = {31,2,4,2,1,17,14};
    static const unsigned char g_4[7] = {2,6,10,18,31,2,2};
    static const unsigned char g_5[7] = {31,16,30,1,1,17,14};
    static const unsigned char g_6[7] = {6,8,16,30,17,17,14};
    static const unsigned char g_7[7] = {31,1,2,4,8,8,8};
    static const unsigned char g_8[7] = {14,17,17,14,17,17,14};
    static const unsigned char g_9[7] = {14,17,17,15,1,2,12};
    switch (c) {
    case 'A': return g_A; case 'C': return g_C; case 'D': return g_D;
    case 'E': return g_E; case 'F': return g_F; case 'R': return g_R;
    case 'S': return g_S; case 'T': return g_T; case 'X': return g_X;
    case '0': return g_0; case '1': return g_1; case '2': return g_2;
    case '3': return g_3; case '4': return g_4; case '5': return g_5;
    case '6': return g_6; case '7': return g_7; case '8': return g_8;
    case '9': return g_9;
    default:  return g_space;
    }
}

static void text(int x, int y, int scale, uint32_t c, const char *s)
{
    for (; *s; s++, x += 6 * scale) {
        const unsigned char *g = glyph(*s);
        int r, col;
        for (r = 0; r < 7; r++)
            for (col = 0; col < 5; col++)
                if (g[r] & (1 << (4 - col)))
                    rect(x + col * scale, y + r * scale, scale, scale, c);
    }
}

static int text_w(int scale, const char *s)
{
    return (int)strlen(s) * 6 * scale - scale;
}

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int main(int argc, char **argv)
{
    int secs = 12, i;
    char buf[128], cwd[128], line[64];
    sf_size sz;
    sf_window win;
    sf_event ev[8];
    int rc_title, rc_size, rc_attach, rc_commit, rc_crect, rc_poll0;
    int rc_present, rc_destroy, events = 0;
    long long t0, deadline, next_tick;
    long polls = 0;

    if (argc > 1)
        secs = atoi(argv[1]);
    if (secs < 1) secs = 1;
    if (secs > 3600) secs = 3600;

    printf("testcard: sf.h exercise, %ds\n", secs);
    printf("arg_count=%d", sf_arg_count());
    if (sf_arg(0, buf, sizeof buf) >= 0)
        printf(" arg0=%s", buf);
    if (sf_getcwd(cwd, sizeof cwd) >= 0)
        printf(" cwd=%s", cwd);
    printf("\n");

    sz = sf_display_size();
    W = sz.w; H = sz.h;
    printf("display %dx%d\n", W, H);
    if (W <= 0 || H <= 0) {
        printf("testcard: no display\n");
        return 1;
    }

    /* Window/surface: accepted without a WM, but nothing composites it. */
    for (i = 0; i < WIN_W * WIN_H; i++)
        win_px[i] = 0xFF2040C0u;
    win = sf_window_create("testcard", WIN_W, WIN_H, 0);
    rc_title  = sf_window_set_title(win, "testcard window");
    rc_size   = sf_window_set_size(win, WIN_W, WIN_H);
    rc_attach = sf_surface_attach(win, win_px, WIN_W, WIN_H, 0);
    rc_commit = sf_surface_commit(win);
    rc_crect  = sf_surface_commit_rect(win, 0, 0, WIN_W, WIN_H);
    rc_poll0  = sf_poll_events(win, ev, 8);
    printf("window handle=%d setTitle=%d setSize=%d attach=%d commit=%d "
           "commitRect=%d poll=%d\n",
           (int)win, rc_title, rc_size, rc_attach, rc_commit, rc_crect,
           rc_poll0);
    fflush(stdout);

    fb = sf_display_claim();
    printf("claimBuffer fb=%u\n", (unsigned)(uintptr_t)fb);
    fflush(stdout);
    if ((intptr_t)fb <= 0) {
        printf("testcard: claimBuffer failed\n");
        return 1;
    }

    /* --- deterministic pattern --- */
    rect(0, 0, W, H, 0xFF101018u);                       /* background */
    {
        static const uint32_t bars[7] = {
            0xFFFFFFFFu, 0xFFFFFF00u, 0xFF00FFFFu, 0xFF00FF00u,
            0xFFFF00FFu, 0xFFFF0000u, 0xFF0000FFu
        };
        int bw = W / 7;
        for (i = 0; i < 7; i++)
            rect(i * bw, 0, (i == 6) ? W - 6 * bw : bw, H / 3, bars[i]);
    }
    {   /* checkerboard strip */
        int cs = 32, x, y;
        for (y = H / 3; y < H / 3 + 64; y += cs)
            for (x = 0; x < W; x += cs)
                if (((x / cs) + (y / cs)) & 1)
                    rect(x, y, cs, cs, 0xFFFFFFFFu);
                else
                    rect(x, y, cs, cs, 0xFF000000u);
    }
    snprintf(line, sizeof line, "%dX%d", W, H);
    text((W - text_w(10, "SF TESTCARD")) / 2, H / 2 - 50, 10,
         0xFFFFFFFFu, "SF TESTCARD");
    text((W - text_w(6, line)) / 2, H / 2 + 40, 6, 0xFFFFFF00u, line);
    {   /* gradient strip */
        int x;
        for (x = 0; x < W; x++) {
            unsigned r = (unsigned)(x * 255 / W);
            rect(x, H - 120, 1, 40, 0xFF000000u | (r << 16) |
                 ((255 - r) << 8) | 0x80u);
        }
    }
    rect(0, 0, W, 4, 0xFFFFFFFFu);                       /* border */
    rect(0, H - 4, W, 4, 0xFFFFFFFFu);
    rect(0, 0, 4, H, 0xFFFFFFFFu);
    rect(W - 4, 0, 4, H, 0xFFFFFFFFu);

    /* No printf after present(): writing to the terminal makes it repaint
     * its cell buffer over the framebuffer (observed in boot test), which
     * would erase the pattern. Return codes are reported at the end. */
    rc_present = sf_display_present(fb);

    /* --- hold: winput.poll yields; clock bounds the run --- */
    t0 = now_ms();
    deadline = t0 + (long long)secs * 1000;
    next_tick = t0;
    while (now_ms() < deadline) {
        int n;
        /* Re-present in a burst every iteration: term_render() in the
         * kernel main loop repaints the terminal over us otherwise
         * (see header). The burst shifts the race in our favour. */
        for (i = 0; i < 30; i++)
            sf_display_present(fb);
        n = sf_poll_events(win, ev, 8);
        polls++;
        if (n > 0) {
            events += n;
            if (events <= 8)
                printf("event type=%d win=%d d0=%u d1=%u\n",
                       ev[0].type, (int)ev[0].win, ev[0].d0, ev[0].d1);
        }
        if (now_ms() >= next_tick) {
            long long el = now_ms() - t0;
            int bw = (int)((W - 80) * el / ((long long)secs * 1000));
            rect(40, H - 64, W - 80, 24, 0xFF303038u);
            rect(40, H - 64, bw, 24, 0xFF00FF00u);
            sf_display_present(fb); /* restore if terminal repainted */
            sf_display_present_rect(fb, 40, H - 64, W - 80, 24);
            next_tick += 1000;
        }
    }
    rect(40, H - 64, W - 80, 24, 0xFF00FF00u);          /* full bar */
    sf_display_present_rect(fb, 40, H - 64, W - 80, 24);

    rc_destroy = sf_window_destroy(win);
    printf("done present=%d polls=%ld events=%d destroy=%d elapsed=%lldms\n",
           rc_present, polls, events, rc_destroy, now_ms() - t0);
    return 0;
}
