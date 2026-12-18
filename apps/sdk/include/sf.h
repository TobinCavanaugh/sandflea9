/* sf.h — sandfleaOS app SDK, v0 (header-only).
 *
 * Thin, typed wrappers over the kernel's non-WASI host imports. Use plain
 * wasi-libc (stdio, fopen, argv) for everything WASI covers; use this for
 * what it doesn't (windows, surfaces, input, framebuffer, cwd).
 *
 * Every declaration below matches an `app`-class line in sdk/abi/imports.txt
 * (checked at build time by tests/sf_sigs.c + tools/sf-check-imports.py).
 * Declarations only become imports if you call them, so including this
 * header costs nothing.
 *
 * Status tags:
 *   [tested]    exercised in a boot test from this repo
 *   [untested]  signature checked against the kernel source, never run
 * Boot-tested 2026-12-17 by apps/testcard from the shell (no compositor
 * running): every wrapper below was called and returned success. What is
 * NOT proven is anything that needs a WM: window compositing and input
 * event delivery. See the per-section tags.
 *
 * Deliberately NOT wrapped: env.shell_exec, env.ipc_* (no permission model
 * yet; any process can attach any shm id / signal any pid), the compositor-only
 * and per-program imports, and env.fd_* (use WASI stdio instead).
 */
#ifndef SF_H
#define SF_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define SF_ABI_VERSION 0
#define SF_IMPORT(mod, name) __attribute__((import_module(mod), import_name(name)))

/* ---- raw imports (prefer the sf_* wrappers below) ---------------------- */
SF_IMPORT("env", "get_arg_count") int32_t __sf_env_get_arg_count(void);
SF_IMPORT("env", "get_arg")       int32_t __sf_env_get_arg(int32_t idx, char *buf, int32_t max);
SF_IMPORT("env", "getcwd")        int32_t __sf_env_getcwd(char *buf, int32_t size);

SF_IMPORT("display", "getResolution") int32_t __sf_display_get_resolution(void);
SF_IMPORT("display", "claimBuffer")   int32_t __sf_display_claim_buffer(void);
SF_IMPORT("display", "present")       int32_t __sf_display_present(uint32_t off);
SF_IMPORT("display", "presentRect")   int32_t __sf_display_present_rect(uint32_t off, int32_t x, int32_t y, int32_t w, int32_t h);

SF_IMPORT("window", "create")   int32_t __sf_window_create(int32_t parent, int32_t type, const char *title, int32_t title_len, int32_t w, int32_t h, int32_t flags);
SF_IMPORT("window", "destroy")  int32_t __sf_window_destroy(int32_t win);
SF_IMPORT("window", "setTitle") int32_t __sf_window_set_title(int32_t win, const char *title, int32_t len);
SF_IMPORT("window", "setSize")  int32_t __sf_window_set_size(int32_t win, int32_t w, int32_t h);
SF_IMPORT("surface", "attach")     int32_t __sf_surface_attach(int32_t win, uint32_t buf, int32_t w, int32_t h, int32_t stride);
SF_IMPORT("surface", "commit")     int32_t __sf_surface_commit(int32_t win);
SF_IMPORT("surface", "commitRect") int32_t __sf_surface_commit_rect(int32_t win, int32_t x, int32_t y, int32_t w, int32_t h);
SF_IMPORT("winput", "poll")        int32_t __sf_winput_poll(int32_t win_filter, void *buf, int32_t max);

/* ---- args / cwd  [tested: testcard printed arg_count/arg0/cwd] -------- */
static inline int sf_arg_count(void) { return __sf_env_get_arg_count(); }
/* Copies argv[idx] into buf (NUL-terminated if it fits); returns length or <0. */
static inline int sf_arg(int idx, char *buf, int max) { return __sf_env_get_arg(idx, buf, max); }
static inline int sf_getcwd(char *buf, int size) { return __sf_env_getcwd(buf, size); }

/* ---- full-screen framebuffer  [tested: testcard, 1280x800] -------------
 * Pixels are 0xAARRGGBB, row stride = width*4. With no compositor running,
 * present() blits straight to the hardware framebuffer; with one running it
 * only queues a commit event for the WM. claim_buffer() grows linear memory
 * by one screen and returns the offset (stdio still works afterwards).
 * CAVEAT (boot-tested): from the shell, the kernel main loop re-renders the
 * terminal over the framebuffer every iteration (no app-class import claims
 * it; owns_framebuffer is doom/quake-only), so a fullscreen app must
 * re-present continuously to stay visible until the kernel grows a claim. */
typedef struct { int w, h; } sf_size;
static inline sf_size sf_display_size(void) {
    uint32_t p = (uint32_t)__sf_display_get_resolution();
    sf_size s = { (int)(p & 0xFFFF), (int)(p >> 16) };
    return s;
}
static inline uint32_t *sf_display_claim(void) {
    return (uint32_t *)(uintptr_t)(uint32_t)__sf_display_claim_buffer();
}
static inline int sf_display_present(const uint32_t *fb) {
    return __sf_display_present((uint32_t)(uintptr_t)fb);
}
static inline int sf_display_present_rect(const uint32_t *fb, int x, int y, int w, int h) {
    return __sf_display_present_rect((uint32_t)(uintptr_t)fb, x, y, w, h);
}

/* ---- windows + surfaces  [tested: accepted without a WM, invisible] ----
 * create/setTitle/setSize/attach/commit/commitRect/destroy all return 0
 * (handle for create) with no compositor running, but nothing composites
 * the window. Compositing under a WM is [untested]. */
enum { SF_WIN_TOPLEVEL = 0, SF_WIN_DIALOG = 1, SF_WIN_POPUP = 2, SF_WIN_TOOLTIP = 3 };
enum { SF_WIN_BORDERLESS = 1, SF_WIN_FULLSCREEN = 2, SF_WIN_FIXED_SIZE = 4, SF_WIN_TRANSPARENT = 8 };
typedef int32_t sf_window;   /* (gen<<16)|idx; negative = error (-2 = out of slots) */

static inline sf_window sf_window_create(const char *title, int w, int h, int flags) {
    return __sf_window_create(0, SF_WIN_TOPLEVEL, title, (int32_t)strlen(title), w, h, flags);
}
static inline int sf_window_destroy(sf_window win) { return __sf_window_destroy(win); }
static inline int sf_window_set_title(sf_window win, const char *t) {
    return __sf_window_set_title(win, t, (int32_t)strlen(t));   /* kernel caps at 63 chars */
}
static inline int sf_window_set_size(sf_window win, int w, int h) { return __sf_window_set_size(win, w, h); }
/* Point the window at pixels in your own memory (zero-copy; the WM blits from it).
 * stride is in BYTES; 0 means w*4. Returns <0 on error (-3 = not your window). */
static inline int sf_surface_attach(sf_window win, uint32_t *px, int w, int h, int stride) {
    return __sf_surface_attach(win, (uint32_t)(uintptr_t)px, w, h, stride);
}
static inline int sf_surface_commit(sf_window win) { return __sf_surface_commit(win); }
static inline int sf_surface_commit_rect(sf_window win, int x, int y, int w, int h) {
    return __sf_surface_commit_rect(win, x, y, w, h);
}

/* ---- input  [tested: poll returns 0 + yields without a WM] -------------
 * Event delivery (a WM routing keys/mouse to the window) is [untested]. */
enum {
    SF_EV_KEY_DOWN = 1, SF_EV_KEY_UP = 2, SF_EV_MOUSE_MOVE = 3, SF_EV_MOUSE_DOWN = 4,
    SF_EV_MOUSE_UP = 5, SF_EV_MOUSE_WHEEL = 6, SF_EV_RESIZE = 7, SF_EV_FOCUS = 8,
    SF_EV_BLUR = 9, SF_EV_CLOSE_REQ = 10
};
typedef struct { uint16_t type, flags; int32_t win; uint32_t d0, d1; } sf_event;  /* 16 bytes */
_Static_assert(sizeof(sf_event) == 16, "sf_event must match kernel client_event_t");
/* Fills up to max events for win (0 = all your windows); yields if none pending. */
static inline int sf_poll_events(sf_window win, sf_event *ev, int max) {
    return __sf_winput_poll(win, ev, max);
}

#endif /* SF_H */
