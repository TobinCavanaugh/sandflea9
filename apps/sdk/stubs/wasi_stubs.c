/* App-side wasi-libc stub for sandfleaOS.
 *
 * wasi-libc's clock_nanosleep() is implemented on top of the WASI
 * poll_oneoff import, which sandfleaOS does not implement yet
 * (it is not listed in sdk/abi/imports.txt). The import
 * gets pulled in transitively via stdio locking
 * (__lockfile -> __futexwait -> __timedwait -> clock_nanosleep)
 * even though a single-threaded wc never sleeps.
 *
 * Defining __clock_nanosleep (the internal name __timedwait
 * actually calls; libc's clock_nanosleep is a weak alias of it) here makes the linker take this version
 * instead of the libc archive member, so poll_oneoff disappears from
 * the module's import list entirely. If it were ever called, it fails
 * cleanly with ENOSYS instead of trapping on an unresolved import.
 * Remove this file once the kernel implements poll_oneoff.
 */
#include <errno.h>
#include <time.h>

int __clock_nanosleep(clockid_t clock_id, int flags,
                    const struct timespec *request,
                    struct timespec *remain)
{
    (void)clock_id;
    (void)flags;
    (void)request;
    (void)remain;
    return ENOSYS;
}
