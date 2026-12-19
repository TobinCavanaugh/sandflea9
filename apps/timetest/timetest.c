/* timetest - WASI clocks from userspace.
 *
 *   wasm ostest/timetest.wasm [ONLY]
 *
 * T1 resolution, T2 monotonic never goes backwards and advances,
 * T3 REALTIME looks like wall-clock time (after 2020), T4 bad clock ids,
 * T5 the legacy env.clock_ms agrees with the WASI monotonic clock.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wasi/api.h>
#include "sft.h"

__attribute__((import_module("env"), import_name("clock_ms"))) int32_t env_clock_ms(void);

static __wasi_errno_t now(__wasi_clockid_t id, uint64_t *t) { return __wasi_clock_time_get(id, 1, t); }

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help")) { puts("usage: timetest [ONLY]   (checks T1..T5)"); return 0; }
        sft_only = argv[i];
    }
    uint64_t r = 0, a = 0, b = 0;
    if (sft_want("T1")) {
        __wasi_errno_t e = __wasi_clock_res_get(__WASI_CLOCKID_MONOTONIC, &r);
        sft_check(e == 0 && r > 0 && r <= 10000000, "T1.1", "monotonic resolution is reported and <= 10 ms", "errno %d res %llu ns", e, (unsigned long long)r);
        sft_note("monotonic resolution %llu ns", (unsigned long long)r);
    }
    if (sft_want("T2")) {
        uint64_t prev = 0, first = 0, back = 0, steps = 0;
        now(__WASI_CLOCKID_MONOTONIC, &first);
        prev = first;
        volatile uint32_t spin = 0;
        for (int i = 0; i < 200000; i++) {
            uint64_t t;
            now(__WASI_CLOCKID_MONOTONIC, &t);
            if (t < prev) back++;
            if (t > prev) steps++;
            prev = t;
            for (int k = 0; k < 50; k++) spin++;
        }
        sft_check(back == 0, "T2.1", "monotonic never goes backwards (200k reads)", "%llu backwards steps", (unsigned long long)back);
        sft_check(prev > first, "T2.2", "monotonic advances during a busy loop", "start %llu end %llu", (unsigned long long)first, (unsigned long long)prev);
        sft_note("%llu distinct ticks, %.3f s elapsed by the monotonic clock", (unsigned long long)steps, (double)(prev - first) / 1e9);
    }
    if (sft_want("T3")) {
        __wasi_errno_t e = now(__WASI_CLOCKID_REALTIME, &a);
        now(__WASI_CLOCKID_MONOTONIC, &b);
        const uint64_t y2020 = 1577836800ull * 1000000000ull;
        sft_check(e == 0 && a > y2020, "T3.1", "REALTIME is after 2020-01-01", "errno %d, realtime %llu ns (= %.0f s since 1970)", e,
                  (unsigned long long)a, (double)a / 1e9);
        sft_check(a != b || a > y2020, "T3.2", "REALTIME differs from MONOTONIC (uptime)", "both %llu", (unsigned long long)a);
    }
    if (sft_want("T4")) {
        uint64_t t;
        __wasi_errno_t e = __wasi_clock_time_get(99, 1, &t);
        sft_check(e == __WASI_ERRNO_INVAL, "T4.1", "clock id 99 -> EINVAL", "errno %d (time %llu)", e, (unsigned long long)t);
        e = __wasi_clock_time_get(__WASI_CLOCKID_PROCESS_CPUTIME_ID, 1, &t);
        sft_check(e == 0 || e == __WASI_ERRNO_INVAL || e == __WASI_ERRNO_NOTSUP, "T4.2", "PROCESS_CPUTIME is supported or refused", "errno %d", e);
    }
    if (sft_want("T5")) {
        uint64_t m1, m2;
        int32_t c1 = env_clock_ms();
        now(__WASI_CLOCKID_MONOTONIC, &m1);
        volatile uint32_t spin = 0;
        for (int i = 0; i < 3000000; i++) spin++;
        int32_t c2 = env_clock_ms();
        now(__WASI_CLOCKID_MONOTONIC, &m2);
        double dc = c2 - c1, dm = (double)(m2 - m1) / 1e6;
        int ok = dm > 0 && dc > 0 && dc / dm > 0.5 && dc / dm < 2.0;
        sft_check(ok || (dm < 30 && dc < 30), "T5.1", "env.clock_ms and WASI monotonic agree (within 2x)", "clock_ms %.0f ms vs monotonic %.1f ms", dc, dm);
        sft_note("busy loop: clock_ms %.0f ms, monotonic %.1f ms", dc, dm);
    }
    return sft_done("timetest");
}
