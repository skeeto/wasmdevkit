// platform_threads.cpp: what a platform layer provides for threads
//
// guest.cpp is a translation unit of its own and needs these too, so unlike
// the rest of the layer they have external linkage, and types that it knows.
// Each system has them in a file: threads_win32.cpp, threads_darwin.cpp and
// threads_linux.cpp, the last two around threads_posix.cpp.
//
// Times are in nanoseconds from now, or negative to wait for good.
//
// This is free and unencumbered software released into the public domain.
#pragma once

// Both are set up in place, and never moved or copied.
struct Lock {
    alignas(8) unsigned char opaque[64];
};

// Auto-reset: a signal has one os_wait return, now or when it comes, and
// more of them until then are as one. One thread waits at a time.
struct Event {
    alignas(8) unsigned char opaque[128];
};

struct Thread;

void    os_lockinit(Lock *);
void    os_lockfree(Lock *);
void    os_lock(Lock *);
void    os_unlock(Lock *);

void    os_eventinit(Event *);
void    os_eventfree(Event *);
void    os_signal(Event *);
int     os_wait(Event *, long long ns);     // 0 if there was no signal in time

// Whoever starts a thread has it until it's gone by os_threadwait or
// os_threadclose, one of which each thread needs.
Thread *os_threadstart(void (*)(void *), void *);   // or null
int     os_threadwait(Thread *, long long ns);      // 1 if it ended, and is gone
void    os_threadclose(Thread *);                   // it goes on by itself

// End the system call that the thread is in, if it can be. There may be none
// yet, so do it again until the thread ends.
void    os_threadcancel(Thread *);
