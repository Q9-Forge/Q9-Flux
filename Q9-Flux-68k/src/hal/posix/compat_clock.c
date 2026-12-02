/* compat_clock.c -- clock_gettime fuer macOS < 10.12
 *
 * libSystem kennt clock_gettime erst ab macOS 10.12; der Emulator laeuft sonst auf aelteren
 * Macs (getestet: OS X 10.8.5, -mmacosx-version-min=10.8) nicht an (dyld: Symbol not found).
 * Auf allen anderen Systemen und Zielversionen bleibt die Datei leer. */
#if defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && \
    __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ < 101200
#include <time.h>
#include <sys/time.h>
#include <mach/mach_time.h>

int clock_gettime(clockid_t id, struct timespec *ts)
{
    if (id == CLOCK_MONOTONIC) {
        static mach_timebase_info_data_t tb;
        unsigned long long t = mach_absolute_time();
        if (tb.denom == 0) mach_timebase_info(&tb);
        t = t * tb.numer / tb.denom;
        ts->tv_sec  = (time_t)(t / 1000000000ULL);
        ts->tv_nsec = (long)(t % 1000000000ULL);
        return 0;
    } else {
        struct timeval tv;
        gettimeofday(&tv, 0);
        ts->tv_sec  = tv.tv_sec;
        ts->tv_nsec = tv.tv_usec * 1000;
        return 0;
    }
}
#else
typedef int q9_compat_clock_unused;  /* leere Uebersetzungseinheit vermeiden */
#endif
