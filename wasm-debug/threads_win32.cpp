// threads_win32.cpp: threads for Windows, 10 and later
//
// This is free and unencumbered software released into the public domain.
#include "platform_threads.cpp"

typedef int                b32;
typedef int                i32;
typedef unsigned           u32;
typedef long long          i64;
typedef unsigned long long u64;
typedef __SIZE_TYPE__      uz;

enum : u32 {
    HEAP_ZERO_MEMORY      = 8,
    INFINITE              = 0xffffffff,
    TIMER_ALL_ACCESS      = 0x1f0003,
    TIMER_HIGH_RESOLUTION = 2,
};

#define W32(r, p) extern "C" __declspec(dllimport) r __stdcall p noexcept
W32(void,   AcquireSRWLockExclusive(uz *));
W32(b32,    CancelSynchronousIo(uz));
W32(b32,    CloseHandle(uz));
W32(uz,     CreateEventW(uz, b32, b32, uz));
W32(uz,     CreateThread(uz, uz, u32 (__stdcall *)(void *), void *, u32, uz));
W32(uz,     CreateWaitableTimerExW(uz, uz, u32, u32));
W32(uz,     GetProcessHeap());
W32(void *, HeapAlloc(uz, u32, uz));
W32(b32,    HeapFree(uz, u32, void *));
W32(void,   ReleaseSRWLockExclusive(uz *));
W32(b32,    SetEvent(uz));
W32(b32,    SetWaitableTimer(uz, i64 *, i32, uz, uz, b32));
W32(u32,    WaitForMultipleObjects(u32, uz *, b32, u32));

static u32 waitms(i64 ns)  // rounded up
{
    i64 ms = ns/1000000 + (ns%1000000>0);
    return ns<0 ? (u32)INFINITE : ms<INFINITE ? (u32)ms : (u32)INFINITE-1;
}


// Locks

static uz *srwlock(Lock *l)
{
    return (uz *)l->opaque;
}

void os_lockinit(Lock *l)
{
    *srwlock(l) = 0;
}

void os_lockfree(Lock *) {}

void os_lock(Lock *l)
{
    AcquireSRWLockExclusive(srwlock(l));
}

void os_unlock(Lock *l)
{
    ReleaseSRWLockExclusive(srwlock(l));
}


// Events

struct Handles {  // in the order that a wait has them
    uz event;
    uz timer;
};
static_assert(sizeof(Handles) <= sizeof(Event));

static Handles *handles(Event *e)
{
    return (Handles *)e->opaque;
}

void os_eventinit(Event *e)
{
    Handles *h = handles(e);
    h->event = CreateEventW(0, 0, 0, 0);
    h->timer = CreateWaitableTimerExW(0, 0, TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!h->timer) {  // before Windows 10 1803
        h->timer = CreateWaitableTimerExW(0, 0, 0, TIMER_ALL_ACCESS);
    }
}

void os_eventfree(Event *e)
{
    Handles *h = handles(e);
    CloseHandle(h->event);
    CloseHandle(h->timer);
    *h = {};
}

void os_signal(Event *e)
{
    SetEvent(handles(e)->event);
}

int os_wait(Event *e, long long ns)
{
    Handles *h    = handles(e);
    uz       on[] = {h->event, h->timer};
    i64      due  = -(ns/100 + (ns%100>0));
    b32      fine = ns>0 && h->timer && SetWaitableTimer(h->timer, &due, 0, 0, 0, 0);
    return !WaitForMultipleObjects(1+(u32)fine, on, 0, fine ? (u32)INFINITE : waitms(ns));
}


// Threads

struct Thread {
    uz     handle;
    void (*fn)(void *);
    void  *arg;
    i32    refs;  // atomic: the thread's own, and that of who started it
};

static void unref(Thread *t)
{
    if (!__atomic_sub_fetch(&t->refs, 1, __ATOMIC_ACQ_REL)) {
        HeapFree(GetProcessHeap(), 0, t);
    }
}

static u32 __stdcall threadmain(void *arg)
{
    Thread *t = (Thread *)arg;
    t->fn(t->arg);
    unref(t);
    return 0;
}

Thread *os_threadstart(void (*fn)(void *), void *arg)
{
    Thread *t = (Thread *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Thread));
    if (!t) {
        return 0;
    }
    t->fn     = fn;
    t->arg    = arg;
    t->refs   = 2;
    t->handle = CreateThread(0, 0, threadmain, t, 0, 0);
    if (!t->handle) {
        HeapFree(GetProcessHeap(), 0, t);
        return 0;
    }
    return t;
}

int os_threadwait(Thread *t, long long ns)
{
    if (WaitForMultipleObjects(1, &t->handle, 0, waitms(ns))) {
        return 0;
    }
    os_threadclose(t);
    return 1;
}

void os_threadclose(Thread *t)
{
    CloseHandle(t->handle);
    unref(t);
}

void os_threadcancel(Thread *t)
{
    CancelSynchronousIo(t->handle);
}
