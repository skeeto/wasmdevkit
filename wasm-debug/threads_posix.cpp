// threads_posix.cpp: threads by pthreads
//
// Each system waits up to a time in its own way, so it has a file that
// includes this one and then defines what is declared here (threads_linux.cpp,
// threads_darwin.cpp).
//
// This is free and unencumbered software released into the public domain.
#include "platform_threads.cpp"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

typedef int       b32;
typedef int       i32;
typedef long long i64;

enum : i32 {
    STACK_SIZE = 8<<20,   // Linux's usual, where macOS has 512 KiB
    CANCEL     = SIGURG,  // which is ignored otherwise, by debuggers too
};

// The system's own
static void condinit(pthread_cond_t *);
static i64  condclock();  // nanoseconds
static b32  condwait(pthread_cond_t *, pthread_mutex_t *, i64 due);  // 0 if it's over


// Locks

static_assert(sizeof(pthread_mutex_t) <= sizeof(Lock));

static pthread_mutex_t *mutex(Lock *l)
{
    return (pthread_mutex_t *)l->opaque;
}

void os_lockinit(Lock *l)
{
    pthread_mutex_init(mutex(l), 0);
}

void os_lockfree(Lock *l)
{
    pthread_mutex_destroy(mutex(l));
}

void os_lock(Lock *l)
{
    pthread_mutex_lock(mutex(l));
}

void os_unlock(Lock *l)
{
    pthread_mutex_unlock(mutex(l));
}


// Events

struct Signal {
    pthread_mutex_t lock;
    pthread_cond_t  cond;
    b32             on;
};
static_assert(sizeof(Signal) <= sizeof(Event));

static Signal *signalof(Event *e)
{
    return (Signal *)e->opaque;
}

void os_eventinit(Event *e)
{
    Signal *s = signalof(e);
    pthread_mutex_init(&s->lock, 0);
    condinit(&s->cond);
    s->on = 0;
}

void os_eventfree(Event *e)
{
    Signal *s = signalof(e);
    pthread_cond_destroy(&s->cond);
    pthread_mutex_destroy(&s->lock);
}

void os_signal(Event *e)
{
    Signal *s = signalof(e);
    pthread_mutex_lock(&s->lock);
    s->on = 1;
    pthread_cond_signal(&s->cond);
    pthread_mutex_unlock(&s->lock);
}

int os_wait(Event *e, long long ns)
{
    Signal *s   = signalof(e);
    i64     now = ns>0 ? condclock() : 0;
    i64     due = ns<INT64_MAX-now ? now+ns : INT64_MAX;
    pthread_mutex_lock(&s->lock);
    for (b32 more = ns!=0; more && !s->on;) {
        if (ns < 0) {
            pthread_cond_wait(&s->cond, &s->lock);
        } else {
            more = condwait(&s->cond, &s->lock, due);
        }
    }
    b32 r = s->on;
    s->on = 0;
    pthread_mutex_unlock(&s->lock);
    return r;
}


// Threads

struct Thread {
    pthread_t id;       // for who started it only
    Event     ended;
    void    (*fn)(void *);
    void     *arg;
    i32       refs;     // atomic: the thread's own, and that of who started it
};

static void unref(Thread *t)
{
    if (!__atomic_sub_fetch(&t->refs, 1, __ATOMIC_ACQ_REL)) {
        os_eventfree(&t->ended);
        free(t);
    }
}

static void *threadmain(void *arg)
{
    Thread *t = (Thread *)arg;
    t->fn(t->arg);
    os_signal(&t->ended);
    unref(t);
    return 0;
}

// It takes no signals meant for the process, only the one that cancels, and
// its own faults: on macOS a trap whose signal is blocked spins on the spot.
Thread *os_threadstart(void (*fn)(void *), void *arg)
{
    static i32 const own[] = {SIGTRAP, SIGILL, SIGSEGV, SIGBUS, SIGFPE, SIGABRT, CANCEL};
    Thread *t = (Thread *)calloc(1, sizeof(Thread));
    if (!t) {
        return 0;
    }
    t->fn   = fn;
    t->arg  = arg;
    t->refs = 2;
    os_eventinit(&t->ended);

    sigset_t mask, was;
    sigfillset(&mask);
    for (i32 i = 0; i < (i32)(sizeof(own)/sizeof(*own)); i++) {
        sigdelset(&mask, own[i]);
    }
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, STACK_SIZE);
    pthread_sigmask(SIG_SETMASK, &mask, &was);
    i32 err = pthread_create(&t->id, &attr, threadmain, t);
    pthread_sigmask(SIG_SETMASK, &was, 0);
    pthread_attr_destroy(&attr);
    if (err) {
        os_eventfree(&t->ended);
        free(t);
        return 0;
    }
    return t;
}

int os_threadwait(Thread *t, long long ns)
{
    if (!os_wait(&t->ended, ns)) {
        return 0;
    }
    pthread_join(t->id, 0);  // it's on its last instructions
    unref(t);
    return 1;
}

void os_threadclose(Thread *t)
{
    pthread_detach(t->id);
    unref(t);
}

static void oncancel(i32) {}

void os_threadcancel(Thread *t)
{
    struct sigaction sa = {};
    sa.sa_handler = oncancel;  // no SA_RESTART: the system call ends by EINTR
    sigemptyset(&sa.sa_mask);
    sigaction(CANCEL, &sa, 0);
    pthread_kill(t->id, CANCEL);
}
