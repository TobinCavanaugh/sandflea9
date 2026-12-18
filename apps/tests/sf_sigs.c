/* Signature test for sdk/include/sf.h.
 *
 * Calls every sf_* wrapper once so each becomes a real import, then
 * `make check` runs tools/sf-check-imports on the result. That proves every
 * declaration in sf.h names an import the kernel provides, with the exact
 * signature, for the kernel snapshot in sdk/abi/imports.txt. It is never run.
 */
#include <sf.h>

int main(void) {
    char buf[64];
    sf_event ev[4];
    sf_arg_count();
    sf_arg(0, buf, sizeof buf);
    sf_getcwd(buf, sizeof buf);
    sf_size s = sf_display_size();
    uint32_t *fb = sf_display_claim();
    sf_display_present(fb);
    sf_display_present_rect(fb, 0, 0, s.w, s.h);
    sf_window w = sf_window_create("t", 8, 8, 0);
    sf_window_set_title(w, "t2");
    sf_window_set_size(w, 16, 16);
    sf_surface_attach(w, fb, 16, 16, 0);
    sf_surface_commit(w);
    sf_surface_commit_rect(w, 0, 0, 1, 1);
    sf_poll_events(w, ev, 4);
    sf_window_destroy(w);
    return 0;
}
