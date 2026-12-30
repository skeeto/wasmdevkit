// threads_test.cpp: the platform's threads (platform_threads.cpp)
//
// This is free and unencumbered software released into the public domain.
#if _WIN32
extern "C" {
__declspec(dllimport) int __stdcall CreatePipe(uz *, uz *, void *, unsigned) noexcept;
__declspec(dllimport) int __stdcall CloseHandle(uz) noexcept;
__declspec(dllimport) int __stdcall ReadFile(uz, void *, unsigned, unsigned *, void *) noexcept;
}
#endif

enum : i64 { MS = 1000000 };

struct Threads {
    Lock  lock;
    Event go;
    Event done;
    i64   sum;
    i32   finished;     // atomic
    uz    pipe[2];      // [0] to read
};

static void threadwaits(void *arg)
{
    Threads *t = (Threads *)arg;
    os_wait(&t->go, -1);
    __atomic_store_n(&t->finished, 1, __ATOMIC_RELAXED);
    os_signal(&t->done);
}

static void threadadds(void *arg)
{
    Threads *t = (Threads *)arg;
    for (i32 i = 0; i < 100000; i++) {
        os_lock(&t->lock);
        t->sum++;
        os_unlock(&t->lock);
    }
}

static void threadreads(void *arg)  // what never comes
{
    Threads *t = (Threads *)arg;
    u8       b = 0;
    #if _WIN32
    unsigned n = 0;
    ReadFile(t->pipe[0], &b, 1, &n, 0);
    #else
    t->sum = read((i32)t->pipe[0], &b, 1);
    #endif
}

static void test_threads(Test *test)
{
    Arena    a = test->perm;
    Threads *t = alloc<Threads>(&a);
    os_lockinit(&t->lock);
    os_eventinit(&t->go);
    os_eventinit(&t->done);

    // A signal stays until a wait takes it, and two are as one
    expect(test, "threads.none", istr(&a, os_wait(&t->go, 0)), "0");
    os_signal(&t->go);
    os_signal(&t->go);
    expect(test, "threads.kept", istr(&a, os_wait(&t->go, -1)), "1");
    expect(test, "threads.once", istr(&a, os_wait(&t->go, 0)), "0");
    os_signal(&t->go);
    expect(test, "threads.kept for ages", istr(&a, os_wait(&t->go, I64MAX)), "1");

    // The time that a wait takes
    f64 beg = msnow();
    expect(test, "threads.late", istr(&a, os_wait(&t->go, 20*MS)), "0");
    f64 ms = msnow() - beg;
    expect(test, "threads.not too early", istr(&a, ms>19), "1");
    expect(test, "threads.not too late", istr(&a, ms<2000), "1");

    // One that waits, then ends
    Thread *th = os_threadstart(threadwaits, t);
    expect(test, "threads.runs", istr(&a, os_threadwait(th, 0)), "0");
    expect(test, "threads.runs on", istr(&a, os_threadwait(th, 5*MS)), "0");
    os_signal(&t->go);
    expect(test, "threads.ends", istr(&a, os_threadwait(th, -1)), "1");
    expect(test, "threads.finished", istr(&a, t->finished), "1");
    expect(test, "threads.told", istr(&a, os_wait(&t->done, 0)), "1");

    // One that goes on by itself
    t->finished = 0;
    os_threadclose(os_threadstart(threadwaits, t));
    os_signal(&t->go);
    expect(test, "threads.told, closed", istr(&a, os_wait(&t->done, 10000*MS)), "1");
    expect(test, "threads.finished, closed",
           istr(&a, __atomic_load_n(&t->finished, __ATOMIC_RELAXED)), "1");

    // The lock
    Thread *two[2];
    for (i32 i = 0; i < 2; i++) {
        two[i] = os_threadstart(threadadds, t);
    }
    for (i32 i = 0; i < 2; i++) {
        os_threadwait(two[i], -1);
    }
    expect(test, "threads.sum", istr(&a, t->sum), "200000");

    // A system call that only a cancel ends
    #if _WIN32
    CreatePipe(t->pipe+0, t->pipe+1, 0, 0);
    #else
    i32 fds[2] = {-1, -1};
    i32 err    = pipe(fds);
    expect(test, "threads.pipe", istr(&a, err), "0");
    t->pipe[0] = (uz)fds[0];
    t->pipe[1] = (uz)fds[1];
    #endif
    th = os_threadstart(threadreads, t);
    expect(test, "threads.reads", istr(&a, os_threadwait(th, 20*MS)), "0");
    b32 ended = 0;
    for (i32 i = 0; i<1000 && !ended; i++) {
        os_threadcancel(th);
        ended = os_threadwait(th, 10*MS);
    }
    expect(test, "threads.canceled", istr(&a, ended), "1");
    #if _WIN32
    CloseHandle(t->pipe[0]);
    CloseHandle(t->pipe[1]);
    #else
    expect(test, "threads.interrupted", istr(&a, t->sum), "-1");
    close(fds[0]);
    close(fds[1]);
    #endif

    os_eventfree(&t->go);
    os_eventfree(&t->done);
    os_lockfree(&t->lock);
}
