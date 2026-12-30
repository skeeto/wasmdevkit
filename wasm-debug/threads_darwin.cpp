// threads_darwin.cpp: threads for macOS
//
// It has no pthread_condattr_setclock, so that a deadline would be by the
// wall clock, which may be set. It has a wait of so long from now instead.
//
// This is free and unencumbered software released into the public domain.
#include "threads_posix.cpp"

static void condinit(pthread_cond_t *c)
{
    pthread_cond_init(c, 0);
}

static i64 condclock()
{
    return (i64)clock_gettime_nsec_np(CLOCK_MONOTONIC);
}

static b32 condwait(pthread_cond_t *c, pthread_mutex_t *m, i64 due)
{
    i64 most = (i64)3600*1000000000;  // at a time, as a guest may sleep for ages
    i64 left = due - condclock();
    if (left <= 0) {
        return 0;
    }
    left = left<most ? left : most;
    struct timespec t = {};
    t.tv_sec  = (time_t)(left / 1000000000);
    t.tv_nsec = (long)(left % 1000000000);
    return pthread_cond_timedwait_relative_np(c, m, &t)!=ETIMEDOUT || condclock()<due;
}
