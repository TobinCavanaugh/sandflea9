/* ipctest - exercise sandfleaOS shared memory and signals from userspace.
 *
 *   wasm ostest/ipctest.wasm [ONLY]           safe checks (I1..I5)
 *   wasm ostest/ipctest.wasm --unsafe CASE    hostile call, may crash the kernel:
 *       offset-wrap   shm_read with shm_offset 0xFFFFFFF0, len 32 (32-bit wrap)
 *
 * I3 is the interesting one: it shows whether the second page of a 2-page
 * region is really part of that region, by checking whether it aliases a
 * separately created 1-page region (non-destructive: both are ours).
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sft.h"

#define IMP(n) __attribute__((import_module("env"), import_name(n)))
IMP("ipc_get_pid") int ipc_get_pid(void);
IMP("ipc_shm_create") int shm_create(uint32_t pages);
IMP("ipc_shm_attach") int shm_attach(uint32_t id);
IMP("ipc_shm_detach") int shm_detach(int handle);
IMP("ipc_shm_read_byte") int shm_read_byte(int handle, uint32_t off);
IMP("ipc_shm_write_byte") int shm_write_byte(int handle, uint32_t off, int val);
IMP("ipc_shm_read") int shm_read(int handle, uint32_t off, void *buf, uint32_t len);
IMP("ipc_shm_write") int shm_write(int handle, uint32_t off, const void *buf, uint32_t len);
IMP("ipc_signal_send") int sig_send(int pid, int mask);
IMP("ipc_signal_wait") int sig_wait(int mask);

#define PG 4096u
static uint8_t buf[2 * PG];

static void t_basic(void)
{
    int id = shm_create(1);
    if (!sft_check(id > 0, "I1.1", "shm_create(1) returns an id", "got %d", id)) return;
    int h = shm_attach((uint32_t)id); /* create already attached us: same handle back */
    sft_check(h >= 0, "I1.2", "attach to own region returns a handle", "got %d", h);
    int r = shm_read(h, 0, buf, PG);
    int nz = 0;
    for (unsigned i = 0; i < PG; i++) if (buf[i]) nz++;
    sft_check(r == (int)PG && nz == 0, "I1.3", "a fresh region reads as zeros", "read %d, %d nonzero bytes", r, nz);
    if (nz) sft_note("first bytes: %02x %02x %02x %02x %02x %02x %02x %02x", buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7]);
    static const char msg[] = "sandflea-ipctest";
    shm_write(h, 100, msg, sizeof msg);
    memset(buf, 0, sizeof msg);
    shm_read(h, 100, buf, sizeof msg);
    sft_check(memcmp(buf, msg, sizeof msg) == 0, "I1.4", "write/read round trip", "");
    sft_check(shm_write_byte(h, 4095, 0x7e) == 0 && shm_read_byte(h, 4095) == 0x7e, "I1.5", "byte ops at the last offset", "");
    sft_check(shm_read_byte(h, 4096) == -1, "I1.6", "read_byte at offset 4096 of a 1-page region -> -1", "");
    sft_check(shm_read(h, 4090, buf, 7) == -1, "I1.7", "read crossing the end -> -1", "");
    sft_check(shm_write(h, 0, buf, 0) <= 0, "I1.8", "zero-length write is a no-op", "");
    sft_check(shm_detach(h) == 0, "I1.9", "detach", "");
    sft_check(shm_detach(h) == -1, "I1.10", "second detach -> -1", "");
    sft_check(shm_read_byte(h, 0) == -1, "I1.11", "read after detach -> -1", "");
    sft_check(shm_attach((uint32_t)id) == -1, "I1.12", "region is gone after its last detach", "");
}

static void t_bad_ids(void)
{
    sft_check(shm_attach(0) == -1, "I2.1", "attach id 0 -> -1", "");
    sft_check(shm_attach(0x7fffffff) == -1, "I2.2", "attach a nonexistent id -> -1", "");
    sft_check(shm_detach(-1) == -1 && shm_detach(1000000) == -1, "I2.3", "detach bad handles -> -1", "");
    sft_check(shm_read_byte(-5, 0) == -1 && shm_read_byte(99999, 0) == -1, "I2.4", "read on bad handles -> -1", "");
}

/* If the kernel backs a multi-page region with fewer pages than requested,
 * detaching it (or exiting) frees pages that belong to someone else. */
static void t_multipage(void)
{
    int a = shm_create(2);
    int b = shm_create(1);
    if (a <= 0 || b <= 0) { sft_check(0, "I3", "multi-page setup", "ids %d %d", a, b); return; }
    int ha = shm_attach((uint32_t)a), hb = shm_attach((uint32_t)b);
    static const char mark[] = "IPCTEST-ALIAS-MARK";
    memset(buf, 0, sizeof buf);
    shm_write(ha, PG, buf, PG); /* clear A's second page */
    shm_write(hb, 0, mark, sizeof mark);
    char got[sizeof mark] = {0};
    int r = shm_read(ha, PG, got, sizeof mark);
    int alias = r == (int)sizeof mark && memcmp(got, mark, sizeof mark) == 0;
    /* also: write into A's second page, see if B changes */
    shm_write(ha, PG, "ZZ", 2);
    int bz = shm_read_byte(hb, 0) == 'Z';
    sft_check(!alias && !bz, "I3.1", "2nd page of a 2-page region is private to it",
              "it aliases another region (marker written to region %d shows up at offset 4096 of region %d)", b, a);
    int nz = 0;
    shm_read(ha, 0, buf, 2 * PG);
    for (unsigned i = 0; i < 2 * PG; i++) if (buf[i] && i != PG && i != PG + 1) nz++;
    sft_note("region %d (2 pages) handle %d, region %d handle %d; %d unexpected nonzero bytes", a, ha, b, hb, nz);
    shm_detach(hb);
    shm_detach(ha);
}

static void t_many(void)
{
    static int ids[300], hs[300];
    int n = 0;
    while (n < 300) {
        ids[n] = shm_create(1);
        if (ids[n] <= 0) break;
        hs[n] = shm_attach((uint32_t)ids[n]);
        n++;
    }
    sft_note("created %d one-page regions", n);
    int bad = 0;
    for (int i = 0; i < n; i++) {
        if (shm_write_byte(hs[i], 0, i & 0xff) != 0) bad++;
    }
    for (int i = 0; i < n; i++) {
        if (shm_read_byte(hs[i], 0) != (i & 0xff)) bad++;
        if (shm_detach(hs[i]) != 0) bad++;
    }
    sft_check(n > 0 && bad == 0, "I4.1", "300 regions: create, distinct contents, detach", "%d created, %d errors", n, bad);
    int id = shm_create(1);
    sft_check(id > 0, "I4.2", "create still works afterwards", "");
    if (id > 0) shm_detach(shm_attach((uint32_t)id));
}

static void t_signals(void)
{
    int me = ipc_get_pid();
    sft_check(me > 0, "I5.1", "ipc_get_pid", "got %d", me);
    sft_check(sig_send(999999, 1) == 0, "I5.2", "signal to a nonexistent pid -> 0", "");
    sft_check(sig_send(0, 1) == 0 && sig_send(-1, 1) == 0, "I5.3", "signal to pid 0 / -1 -> 0", "");
    sft_check(sig_send(me, 0) == 0, "I5.4", "empty signal mask -> 0", "");
    int s = sig_send(me, 0x5);
    int got = s ? sig_wait(0x4) : 0;
    sft_check(s == 1 && got == 0x4, "I5.5", "signal self then wait returns only the waited bits", "send %d wait %d", s, got);
    got = sig_wait(0x1);
    sft_check(got == 0x1, "I5.6", "the other pending bit is still there", "got %d", got);
    sft_check(sig_wait(0) == 0, "I5.7", "wait with an empty mask returns 0 immediately", "");
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help")) {
            puts("usage: ipctest [ONLY] | ipctest --unsafe offset-wrap\n"
                 "  Shared memory and signal checks (I1..I5). PASS/FAIL per check.");
            return 0;
        }
        if (!strcmp(argv[i], "--unsafe") && i + 1 < argc) {
            int id = shm_create(1), h = shm_attach((uint32_t)id);
            printf("ipctest: shm_read(handle %d, offset 0xFFFFFFF0, len 32)\n", h);
            fflush(stdout);
            int r = shm_read(h, 0xFFFFFFF0u, buf, 32);
            printf("%s I6.1  wrapped offset is rejected (returned %d)\n", r == -1 ? "PASS " : "FAIL ", r);
            return r == -1 ? 0 : 1;
        }
        sft_only = argv[i];
    }
    if (sft_want("I1")) t_basic();
    if (sft_want("I2")) t_bad_ids();
    /* I3 only when asked: a multi-page region may free pages it never owned
     * when it is detached (see the note in t_multipage), so keep it out of
     * the default run. */
    if (sft_only && sft_want("I3")) t_multipage();
    else if (!sft_only) sft_skipped("I3", "multi-page region privacy", "run `ipctest I3` explicitly (may disturb the kernel)");
    if (sft_want("I4")) t_many();
    if (sft_want("I5")) t_signals();
    return sft_done("ipctest");
}
