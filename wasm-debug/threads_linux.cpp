// threads_linux.cpp: threads for Linux, and others that have POSIX's clocks
//
// This is free and unencumbered software released into the public domain.
#include "threads_posix.cpp"

static void condinit(pthread_cond_t *c)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
}

static i64 condclock()
{
    struct timespec t = {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (i64)t.tv_sec*1000000000 + t.tv_nsec;
}

static b32 condwait(pthread_cond_t *c, pthread_mutex_t *m, i64 due)
{
    struct timespec t = {};
    t.tv_sec  = (time_t)(due / 1000000000);
    t.tv_nsec = (long)(due % 1000000000);
    return pthread_cond_timedwait(c, m, &t) != ETIMEDOUT;
}
