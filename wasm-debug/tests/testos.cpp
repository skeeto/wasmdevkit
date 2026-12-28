// testos.cpp: the platform of the tests, on Windows and on POSIX
//
// Beside what the engine needs, files, events and time.
//
// This is free and unencumbered software released into the public domain.

#include <stdio.h>
#include <string.h>

#ifndef __has_feature
#  define __has_feature(x) 0
#endif

#ifndef TESTS
#  define TESTS "tests"             // that folder's path
#endif
#ifndef GUESTS
#  define GUESTS "guests"           // where the kit's compilers put theirs
#endif

// How much slower than usual a guest is, for what depends on that.
#if __has_feature(thread_sanitizer)
enum { SLOW = 20 };
#elif _WIN32
enum { SLOW = 1 };
#else
enum { SLOW = 3 };                  // its threads take longer to begin
#endif


// What the engine needs

#if _WIN32
extern "C" {
__declspec(dllimport) void *__stdcall VirtualAlloc(void *, uz, unsigned long, unsigned long) noexcept;
__declspec(dllimport) int   __stdcall VirtualFree(void *, uz, unsigned long) noexcept;
__declspec(dllimport) void  __stdcall ExitProcess(unsigned) noexcept;
}

enum : unsigned long {
    MEM_COMMIT_ = 0x1000, MEM_RESERVE_ = 0x2000, MEM_DECOMMIT_ = 0x4000, MEM_RELEASE_ = 0x8000,
    PAGE_RW_    = 4,
};

[[noreturn]] static void os_oom()
{
    ExitProcess(254);
    __builtin_unreachable();
}

static Region *os_reserve(iz cap)
{
    byte *p = (byte *)VirtualAlloc(0, (uz)cap+4096, MEM_RESERVE_, PAGE_RW_);
    if (!p || !VirtualAlloc(p, 4096, MEM_COMMIT_, PAGE_RW_)) {
        os_oom();
    }
    Region *r = (Region *)p;
    r->base = p + 4096;
    r->cap  = cap;
    return r;
}

static void os_release(Region *r)
{
    #if PROSPERO_ARENACHECK
    arenaforget(r, r->base+r->cap);
    #endif
    VirtualFree(r, 0, MEM_RELEASE_);
}

static b32 os_commit(Region *r, iz upto)
{
    if (upto > r->committed) {
        if (!VirtualAlloc(r->base, (uz)upto, MEM_COMMIT_, PAGE_RW_)) {
            return 0;
        }
        regioncommitted(r, upto);
    }
    return 1;
}

static void os_decommit(Region *r, iz keep)
{
    byte *lo = (byte *)((uz)(r->base + keep + 4095) & -(uz)4096);
    byte *hi = r->base + r->committed;
    if (lo < hi) {
        #if PROSPERO_ARENACHECK
        arenaforget(lo, hi);
        #endif
        VirtualFree(lo, (uz)(hi - lo), MEM_DECOMMIT_);
    }
    regioncommitted(r, keep);
}

#else // POSIX
#include <stdlib.h>
#include <sys/mman.h>

[[noreturn]] static void os_oom()
{
    abort();
}

static Region *os_reserve(iz cap)
{
    void *p = mmap(0, (uz)cap+4096, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE, -1, 0);
    if (p==MAP_FAILED || mprotect(p, 4096, PROT_READ|PROT_WRITE)) {
        os_oom();
    }
    Region *r = (Region *)p;
    r->base = (byte *)p + 4096;
    r->cap  = cap;
    return r;
}

static void os_release(Region *r)
{
    #if PROSPERO_ARENACHECK
    arenaforget(r, r->base+r->cap);
    #endif
    munmap(r, (uz)r->cap+4096);
}

static b32 os_commit(Region *r, iz upto)
{
    if (upto > r->committed) {
        uz len = ((uz)upto + 4095) & -(uz)4096;
        if (mprotect(r->base, len, PROT_READ|PROT_WRITE)) {
            return 0;
        }
        regioncommitted(r, upto);
    }
    return 1;
}

static void os_decommit(Region *r, iz keep)
{
    byte *lo = (byte *)((uz)(r->base + keep + 4095) & -(uz)4096);
    byte *hi = r->base + r->committed;
    if (lo < hi) {
        #if PROSPERO_ARENACHECK
        arenaforget(lo, hi);
        #endif
        madvise(lo, (uz)(hi - lo), MADV_DONTNEED);
    }
    regioncommitted(r, keep);
}
#endif

#if PROSPERO_ARENACHECK
static void os_arenafault(Str s)
{
    fwrite(s.data, 1, (uz)s.len, stderr);
}
#endif


// Files, by C's streams. Empty if it can't be read.
static Str readfile(Arena *a, char const *path)
{
    Str   r = {};
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        r.len = ftell(f);
        rewind(f);
        r.data = allocbytes(a, r.len);
        r.len  = (iz)fread(r.data, 1, (uz)r.len, f);
        fclose(f);
    }
    return r;
}

static Str testfile(char const *dir, char const *name)
{
    static Arena a = newarena(os_reserve((iz)1<<30));
    static char  path[1<<12];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    Str r = readfile(&a, path);
    if (!r.data) {
        fprintf(stderr, "cannot read %s\n", path);
    }
    return r;
}

#if _WIN32
extern "C" {
__declspec(dllimport) void *__stdcall CreateEventW(void *, int, int, void *) noexcept;
__declspec(dllimport) int   __stdcall SetEvent(void *) noexcept;
__declspec(dllimport) int   __stdcall CloseHandle(void *) noexcept;
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void *, unsigned long) noexcept;
__declspec(dllimport) int   __stdcall QueryPerformanceCounter(i64 *) noexcept;
__declspec(dllimport) int   __stdcall QueryPerformanceFrequency(i64 *) noexcept;
__declspec(dllimport) void  __stdcall Sleep(unsigned long) noexcept;
}

struct Bell {  // auto-reset
    void *h;
};

static Bell newbell()          { return {CreateEventW(0, 0, 0, 0)}; }
static void ring(Bell *b)      { SetEvent(b->h); }
static void freebell(Bell *b)  { if (b->h) CloseHandle(b->h); b->h = 0; }

// Wait for a ring, up to ms, or for good if -1. 0 if there was none.
static b32 hear(Bell *b, i32 ms)
{
    return !WaitForSingleObject(b->h, (unsigned long)ms);
}

static f64 msnow()
{
    i64 c = 0;
    i64 f = 0;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return (f64)c*1000/(f64)f;
}

static void nap(i32 ms) { Sleep((unsigned long)ms); }

#else
#include <errno.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

struct Bell {
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t  cond = PTHREAD_COND_INITIALIZER;
    b32             rung = 0;
};

static Bell newbell() { return {}; }

static void ring(Bell *b)
{
    pthread_mutex_lock(&b->lock);
    b->rung = 1;
    pthread_cond_signal(&b->cond);
    pthread_mutex_unlock(&b->lock);
}

static void freebell(Bell *) {}

static b32 hear(Bell *b, i32 ms)
{
    struct timespec t = {};
    clock_gettime(CLOCK_REALTIME, &t);
    i64 at = (i64)t.tv_nsec + (i64)ms*1000000;
    t.tv_sec += (time_t)(at / 1000000000);
    t.tv_nsec = (long)(at % 1000000000);
    pthread_mutex_lock(&b->lock);
    for (i32 e = 0; !b->rung && e!=ETIMEDOUT;) {
        e = ms<0 ? pthread_cond_wait(&b->cond, &b->lock) : pthread_cond_timedwait(&b->cond, &b->lock, &t);
    }
    b32 r = b->rung;
    b->rung = 0;
    pthread_mutex_unlock(&b->lock);
    return r;
}

static f64 msnow()
{
    struct timespec t = {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (f64)t.tv_sec*1000 + (f64)t.tv_nsec/1e6;
}

static void nap(i32 ms) { usleep((unsigned)ms*1000); }
#endif

// guest.cpp, built with GUESTTEST, calls this about its lock: now and then,
// by chance, it takes up to so many microseconds, or lets another thread
// go first, so that the steps of the two threads come in many orders.
static i32 jitters;

void guestjitter()
{
    static __thread u64 rng;
    i32 most = __atomic_load_n(&jitters, __ATOMIC_RELAXED);
    if (!most) {
        return;
    }
    rng = rng ? rng : (u64)(uz)&rng ^ (u64)(msnow()*1e6);
    rng = rng*0x3243f6a8885a308d + 1;
    i32 r = (i32)(rng >> 33);
    if (r%64 == 0) {
        nap(0);
    } else if (r%8 == 0) {
        for (f64 end = msnow() + (f64)(r/64%most)/1000; msnow() < end;) {}
    }
}
