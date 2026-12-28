// guest.cpp: a WebAssembly module that runs under the debugger
//
// It has Swashm's WASI host in it, whose foundation (Str, Arena) isn't the
// debugger's, so it's a translation unit of its own, with WASM_DEBUG_GUEST
// defined. Without, as engine.cpp includes it, it's only what comes first:
// what the two share.
//
// Two threads. One owns a guest, the window's, and makes all of the calls
// here. Only guestkill, guestclose and guestwait wait for the guest, and no
// longer than they're told. The guest's code runs on a thread of its own,
// which each guestcall starts, and there it calls the debugger's functions
// (GuestConfig).
//
// Between them they have one debugger's state, ctx, and it changes hands
// with the guest. As it's RUNNING, ctx is the guest's thread's, for those
// functions. As it's STOPPED, IDLE or LOADED, it's the owner's, who may then
// also read the store: memory, globals, tables and, stopped, the debug
// views of the exec. It may write to the store too, but at a trap or a throw
// (writable). gueststatus and guestgo make the change, so what one thread
// wrote before, the other sees after.
//
// This is free and unencumbered software released into the public domain.
#include "swashm.h"

struct Guest;

struct GuestMount {
    swashm_Str host;                // by the current folder, if not absolute
    swashm_Str guest;
    int        ro;
};

enum {                              // functions that nothing defines
    STUB_STOP,                      // stop at a call of one, then give what
                                    //   guestanswer said, or zeros
    STUB_ZERO,                      // give zeros: for tests
};

// What to run it with. guestconfig copies it all, for the next instance.
struct GuestConfig {
    swashm_Str        *args;        // the program's name first
    int                nargs;
    swashm_Str        *envs;        // NAME=VALUE, or the host's NAME
    int                nenvs;
    GuestMount        *mounts;
    int                nmounts;
    swashm_Str         input;       // a file for its stdin, or null: then
                                    //   that is a terminal (guestwrite)
    int                allenv;      // the host's environment as well
    swashm_Size        region;      // the store's bytes, or 0: 64 MiB
    swashm_Size        stack;       // the exec's, or 0: 1 MiB
    unsigned long long pages;       // cap on each memory, or 0: 65536
    int                stubs;       // STUB_*

    // The debugger's functions, all of them set but onimport. The guest's
    // thread calls them, one at a time, and once guestclose has returned no
    // more. None may wait for the owner, who may be waiting for it.
    //
    // onbegin   An exec is there, its hook set, and an instance is about to
    //           be made of the module, whose start function then runs.
    // oncall    That is done, or an export of it is about to be called.
    // onevent   The debug hook's event: whether to stop there. With pause
    //           the owner wants that (guestpause), at a site if not before.
    //           Whatever step is under way, Swashm has forgotten it.
    // onhost    It stops in a host function: STOP_WAIT or STOP_IMPORT.
    // onend     The call, or the making of the instance, is over.
    // onchange  Something to look at: gueststatus, guestread. PostMessage,
    //           say, not SendMessage.
    void (*onbegin)(void *ctx, swashm_Exec *);
    void (*oncall)(void *ctx, swashm_Instance *);
    int  (*onevent)(void *ctx, swashm_DebugEvent *, int pause);
    void (*onhost)(void *ctx, int why);
    void (*onend)(void *ctx);
    void (*onchange)(void *ctx);
    // For tests, whose guests have a host of their own: a call of a function
    // that nothing defines, by the index of the import, in place of what
    // stubs says. It gives a host function's status.
    int  (*onimport)(void *ctx, swashm_Size import, swashm_Call *);
    void  *ctx;
};

enum {                              // GuestStatus.state
    GUEST_LOADED,                   // no instance: guestcall makes one
    GUEST_RUNNING,
    GUEST_STOPPED,                  // why: STOP_*
    GUEST_IDLE,                     // an instance. Its last call ended: END_*
};

enum {                              // GuestStatus.why, as it's stopped
    STOP_EVENT = 1,                 // event has it, and onevent said so
    STOP_WAIT,                      // paused in a host call that waited, to
                                    //   be made again
    STOP_IMPORT,                    // a call of an import that is a stub
};

enum {                              //   and as it's idle
    END_RETURN = 1,                 // results
    END_EXIT,                       // exitcode
    END_FAULT,                      // result: a trap, an exception, ...
    END_LINK,                       // no instance: result, or message
    END_KILLED,
};

enum {                              // GuestStatus.waits, as it's running
    WAIT_INPUT = 1,
    WAIT_SLEEP,
    WAIT_OUTPUT,                    // for guestread to make room
};

struct GuestStatus {
    int                state;
    int                why;
    int                waits;
    unsigned           exitcode;
    swashm_Size        import;      // STOP_IMPORT: its index,
    swashm_Val        *args;        //   and the call's arguments, the first
    int                nargs;       //   32 of them
    swashm_DebugEvent *event;       // STOP_EVENT, until guestgo
    int                writable;    // memory, globals and tables may be set
    swashm_Result      result;
    swashm_Val        *results;     // END_RETURN
    int                nresults;
    swashm_Str         message;     // the host's words, or empty
    swashm_Exec       *exec;
    swashm_Store      *store;
    swashm_Instance   *instance;    // once its start function has run
};

// Load a module for debugging. It takes over wasm, from guestfile or
// guestbytes, which on failure is gone: guest is 0 then and load says why.
// These, and guestlisting, are for any thread, since a large module takes a
// while.
struct GuestOpen {
    Guest      *guest;
    swashm_Load load;
};
swashm_Str     guestfile(swashm_Str path);          // null data: can't read
swashm_Str     guestbytes(swashm_Str);              // a copy, for tests
void           guestfree(swashm_Str);               // what guestopen didn't take
GuestOpen      guestopen(swashm_Str wasm);
swashm_Module *guestmodule(Guest *);

// The export to begin with: _start, or -1 for the user to choose one.
swashm_Size guestentry(Guest *);

// Read a command line as wasm-run has it, less the program's own name:
//
//   [OPTION]... FILE.wasm [ARG]...
//
// All of conf that it says nothing about is zero, and what it does is in
// args or in mem, which is to have guestcommandsize. message is empty if
// it's fine, else why it isn't.
struct GuestCommand {
    GuestConfig conf;
    swashm_Str  path;
    swashm_Str  message;
};
swashm_Size  guestcommandsize(swashm_Str *args, int nargs);
GuestCommand guestcommand(swashm_Str *args, int nargs, void *mem,
                          swashm_Size cap);

// Set what the next instance runs with. 0 if there is one now, or for more
// than half a MiB of strings.
int guestconfig(Guest *, GuestConfig *);

// Its code as text, as wasm-run --dap has it: a line for each import, each
// function and each instruction, but for the first line, which is a title.
// It's made once, before any other call, and stays as long as the guest. All
// zero if there's no memory for it.
struct GuestListing {
    swashm_Size  nlines;
    swashm_Size *offsets;           // of each instruction, in the file,
    swashm_Size *lines;             //   and its line, from 0
    swashm_Size  ninsts;
};
GuestListing guestlisting(Guest *);
swashm_Str   guestline(Guest *, swashm_Size i);

// Call an export on the guest's thread, after instantiating it, and its
// _initialize, if it's loaded, or with exp -1 only do that. As it's idle,
// the instance goes on as the last call left it. 0 if it's neither, or the
// arguments don't fit.
int guestcall(Guest *, swashm_Size exp, swashm_Val *args, int nargs);

// Go on from a stop, by the step that ctx's functions have given its exec.
void guestgo(Guest *);

// Ask for a stop. It comes at the next instruction, or in a host call that
// waits; one that is at work finishes first. If anything else stops the
// guest before, that will do.
void guestpause(Guest *);

// What a function that nothing defines is to give, by its import: to its
// next call, at which the guest may be stopped now, or with always to each
// from now on, in later instances too, with no stop there. No values are
// zeros. 0 if the guest runs, or they don't fit.
int guestanswer(Guest *, swashm_Size import, swashm_Val *, int n, int always);

// End what runs, and drop the instance: it's loaded again. 0 if the guest
// is still in a system call after so many ms, to try again or close it.
int guestkill(Guest *, int ms);

// Wait for as long as the guest runs and doesn't wait itself, but no more
// than so many ms.
void guestwait(Guest *, int ms);

// The streams. guestread takes some of the output, all of one stream (1 or
// 2), and guestwrite gives input, all of it or none (0), or its end.
swashm_Size guestread(Guest *, unsigned char *, swashm_Size cap, int *stream);
int         guestwrite(Guest *, swashm_Str, int eof);

GuestStatus gueststatus(Guest *);

// Have what the debugger's functions and the owner share beside ctx, as the
// guest runs, for a moment: neither calls anything here meanwhile.
void guestlock(Guest *);
void guestunlock(Guest *);

// Free it, after guestkill. One that this can't kill in time is its own
// thread's to free, whenever its system call returns.
void guestclose(Guest *, int ms = 1000);


#if WASM_DEBUG_GUEST

// The WASI host is Swashm's own program, main_win32.cpp, included here for
// its functions. Of its program parts nothing runs: not its console
// handler, nor its way of going about a run (setup, start), which frees
// nothing and can't call an export. The guest's streams, and all its waits,
// are ours (guestio).
//
// This knows threads, stops and the host, but nothing of steps, nor of why
// the guest stops at an instruction: the debugger's functions decide, on
// the guest's thread, and have all that this takes (GuestConfig).
//
// Threads. Each call of an export has a thread, from guestcall to the
// call's end, the guest's. All that the two threads share is under the
// lock, but for ctx, which goes with Guest.state. The guest waits in one
// place, await, for a go, input, room for output, the end of a sleep, a
// pause or its death, whichever counts there: the owner changes something
// under the lock, then wakes it.
//
// Stops. At an instruction the hook suspends the exec, and the thread waits
// (park) in goon before it resumes. So the owner may write to the store,
// too, which a hook doesn't allow. A host call that waits stops alike: it
// returns E_INTR, or a stub YIELDED, and is made again. At a trap or a
// throw the hook can't suspend, and waits itself.
//
// Pauses. guestpause leaves its wish in two places, Swashm's and pause, as
// the guest may be in Wasm or in a wait. Whatever stops it answers it, and
// may leave Swashm's behind, to come up at the next instruction. There it
// is an event that nobody asked for, for onevent to pass over.
//
// The end. Death (kill) gets a guest out of anything: Wasm by a pause, at
// which the hook aborts; a wait by the wake; and a system call by
// CancelSynchronousIo, again and again, since it may come between two of
// them. What's left is a system call that can't be canceled. A guest in
// one is given up, never terminated: its thread frees it, if it returns.

// Its entry point becomes a static function that nothing calls, so that
// the compiler drops it, and with it all that only the program needs, its
// debug adapter for one. This process has a CRT, so its stand-ins for the
// CRT's memory functions go by other names. So do the types that other
// units may have too, but different: a debug build has their constructors
// as functions, and the linker takes one for all.
#define Arena          HostArena
#define Buf            HostBuf
#define Json           HostJson
#define Listing        HostListing
#define Mount          HostMount
#define Options        HostOptions
#define Os             HostOs
#define Str            HostStr
#if _WIN32
#  define mainCRTStartup hostentry(); static void hostmain
#  define memcpy         hostmemcpy
#  define memmove        hostmemmove
#  define memset         hostmemset
#  define memcmp         hostmemcmp
#  include "wasi/main_win32.cpp"
#  undef  mainCRTStartup
#  undef  memcpy
#  undef  memmove
#  undef  memset
#  undef  memcmp
#else
#  define main           hostentry(int, char **); static int hostmain
#  include "wasi/main_posix.cpp"
#  undef  main
#endif

enum : iz {
    OUTCAP    = (iz)1 << 20,        // output not yet read
    INCAP     = (iz)1 << 16,        // input likewise, a power of two too
    CONFCAP   = (iz)1 << 20,        // the configuration's strings, and what
                                    //   the instance takes beside imports
    HOSTPERM  = (iz)1 << 24,        // descriptors, listings
    HOSTTEMP  = (iz)1 << 24,        // each host call's scratch
    REGION    = (iz)1 << 26,        // the store's
    MAXARGS   = 32,                 // parameters and results
};

struct Stub {
    Guest *g;
    iz     import;
};

struct Answer {                     // to a call of a stub
    swashm_Val *vals;               // of its results' types
    i32         n;                  // -1 if it isn't a function
    b32         always;
};

struct Ring {
    u8 *data;
    iz  cap;                        // a power of two
    iz  beg;                        // both only ever grow
    iz  end;
};

#if _WIN32
struct Sync {
    uz lock;                        // an SRWLOCK
    uz event;                       // auto-reset: something changed,
    uz told;                        //   and for the owner, in guestwait
    uz timer;
    uz thread;                      // the guest's, or 0
};
#else
struct Sync {
    pthread_mutex_t lock;
    pthread_cond_t  cond;
    pthread_t       thread;
    b32             some;           // there is one, not joined yet,
    b32             gone;           //   and it's on its last instructions
};
#endif

struct Guest {
    Os            *os;
    iz             size;            // of this block
    byte          *confbeg;         // what guestconfig may take,
    byte          *confend;
    Arena          conftop;         //   what it left of that,
    Arena          perm;            //   and what the instance has taken
    byte          *wasimem;
    Str            wasm;
    byte          *modulemem;
    iz             modulesize;
    swashm_Module *module;
    b32            wasi;            // it imports from WASI
    iz             entry;           // _start, or -1
    iz             init;            // _initialize, or -1
    Listing       *listing;
    Answer        *answers;         // by import

    // The instance
    GuestConfig      conf;
    Options          opt;
    Buf             *err;           // the host's words
    u8               words[1<<10];  //   as many as fit
    iz               nwords;
    Wasi            *w;
    byte            *region;
    iz               regionsize;
    swashm_Store    *store;
    swashm_Exec     *exec;
    swashm_Instance *inst;
    b32              begun;         // onbegin was called

    // The call
    iz          exp;                // or -1: only make the instance
    swashm_Val  args[MAXARGS];
    i32         nargs;
    swashm_Val  results[MAXARGS];
    i32         nresults;

    // Shared
    Sync               sync;
    i32                state;
    i32                why;
    i32                waits;
    iz                 written;     // of the write that was paused amid it
    b32                go;
    b32                pause;
    b32                kill;
    b32                orphan;      // its thread is to free it
    b32                inctx;       // one of the debugger's functions runs
    iz                 import;
    swashm_Val         callargs[MAXARGS];   // STOP_IMPORT's
    i32                ncallargs;
    swashm_DebugEvent  sitestop;    // the event that suspended the exec
    swashm_DebugEvent *ev;
    b32                writable;
    swashm_Result      result;
    Ring               in;
    b32                ineof;
    Ring               out[3];      // by stream; [0] is unused
    u8                 order[1<<12];    // of the output's runs: streams
    iz                 runs[1<<12];     //   and their bytes
    iz                 runbeg;
    iz                 runend;
};

static void guestmain(Guest *);

#ifdef GUESTTEST
int  gueststale;                    // pauses that came up unasked
int  guestrace;                     // guestpause: as if it hadn't waited yet
void guestjitter();                 // a while, of any length, that differs
#else
enum { guestrace = 0 };
static void guestjitter() {}
#endif


// The platform's

#if _WIN32
static void glock(Guest *g)
{
    guestjitter();
    AcquireSRWLockExclusive(&g->sync.lock);
}

static void gunlock(Guest *g)
{
    ReleaseSRWLockExclusive(&g->sync.lock);
    guestjitter();
}

// Have await return, after something changed under the lock.
static void gwake(Guest *g)
{
    SetEvent(g->sync.event);
}

static void otell(Guest *g)  // the same for owait
{
    SetEvent(g->sync.told);
}

// On the owner's thread, wait for that or a deadline, as await.
static void owait(Guest *g, i64 deadline)
{
    i64 left = deadline - os_clock(g->os, CLK_MONOTONIC);
    gunlock(g);
    WaitForMultipleObjects(1, &g->sync.told, 0, left<0 ? 0 : (u32)(left/1000000) + 1);
    glock(g);
}

// On the guest's thread, wait for that or a deadline (monotonic ns, or -1),
// without the lock, which is held again on return.
static void await(Guest *g, i64 deadline)
{
    gunlock(g);
    uz  waits[2] = {g->sync.event, g->sync.timer};
    u32 n        = 1;
    u32 ms       = INFINITE_;
    if (deadline >= 0) {
        i64 left = deadline - os_clock(g->os, CLK_MONOTONIC);
        left     = left<0 ? 0 : left;
        i64 due  = -(left + 99)/100;
        if (g->sync.timer && SetWaitableTimer(waits[1], &due, 0, 0, 0, 0)) {
            n = 2;
        } else {
            left = left/1000000 + 1;
            ms   = left<INFINITE_ ? (u32)left : (u32)INFINITE_;
        }
    }
    WaitForMultipleObjects(n, waits, 0, ms);
    glock(g);
}

REALIGN static u32 __stdcall guestthread(void *arg)
{
    guestmain((Guest *)arg);
    return 0;
}

static b32 startthread(Guest *g)
{
    g->sync.thread = CreateThread(0, 0, guestthread, g, 0, 0);
    return !!g->sync.thread;
}

// Wait up to ms, or for good if -1, for the guest's thread, if any, and let
// go of it.
static b32 jointhread(Guest *g, i32 ms)
{
    Sync *s = &g->sync;
    if (s->thread) {
        if (WaitForMultipleObjects(1, &s->thread, 0, (u32)ms)) {
            return 0;
        }
        CloseHandle(s->thread);
        s->thread = 0;
    }
    return 1;
}

static void cancelthread(Guest *g)  // the system call that it's in
{
    CancelSynchronousIo(g->sync.thread);
}

static void newsync(Guest *g)
{
    Sync *s = &g->sync;
    QueryPerformanceFrequency(&g->os->qpf);
    s->event = CreateEventW(0, 0, 0, 0);
    s->told  = CreateEventW(0, 0, 0, 0);
    s->timer = CreateWaitableTimerExW(0, 0, TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    if (!s->timer) {                // before Windows 10 1803
        s->timer = CreateWaitableTimerExW(0, 0, 0, TIMER_ALL_ACCESS);
    }
}

static void freesync(Guest *g)      // on its own thread, if there's one
{
    CloseHandle(g->sync.event);
    CloseHandle(g->sync.told);
    CloseHandle(g->sync.timer);
    if (g->sync.thread) {
        CloseHandle(g->sync.thread);
    }
}

// A file to read, by any path: a handle for the host, or -1.
static iz openfile(Arena a, Str path)
{
    return (iz)CreateFileW(widepath(&a, path).data, GENERIC_READ, FILE_SHARE_ALL, 0,
                           OPEN_EXISTING, 0, 0);
}

#else // POSIX, for the tests, whose system calls don't block
static void glock(Guest *g)
{
    guestjitter();
    pthread_mutex_lock(&g->sync.lock);
}

static void gunlock(Guest *g)
{
    pthread_mutex_unlock(&g->sync.lock);
    guestjitter();
}

static void gwake(Guest *g)
{
    pthread_cond_broadcast(&g->sync.cond);
}

static void otell(Guest *g)
{
    pthread_cond_broadcast(&g->sync.cond);
}

static void await(Guest *g, i64 deadline)
{
    Sync *s = &g->sync;
    if (deadline < 0) {
        pthread_cond_wait(&s->cond, &s->lock);
    } else {
        struct timespec t = {};
        t.tv_sec  = (time_t)(deadline / 1000000000);
        t.tv_nsec = (long)(deadline % 1000000000);
        pthread_cond_timedwait(&s->cond, &s->lock, &t);
    }
}

static void owait(Guest *g, i64 deadline)
{
    await(g, deadline);
}

static iz openfile(Arena a, Str path)
{
    return open(cstr(&a, path), O_RDONLY|O_CLOEXEC);
}

static void *guestthread(void *arg)
{
    guestmain((Guest *)arg);
    return 0;
}

static b32 startthread(Guest *g)
{
    g->sync.gone = 0;
    g->sync.some = !pthread_create(&g->sync.thread, 0, guestthread, g);
    return g->sync.some;
}

static b32 jointhread(Guest *g, i32 ms)
{
    Sync *s = &g->sync;
    if (s->some) {
        i64 end = os_clock(g->os, CLK_MONOTONIC) + (i64)ms*1000000;
        glock(g);
        while (!s->gone && (ms<0 || os_clock(g->os, CLK_MONOTONIC)<end)) {
            await(g, ms<0 ? -1 : end);
        }
        b32 gone = s->gone;
        gunlock(g);
        if (!gone) {
            return 0;
        }
        pthread_join(s->thread, 0);
        s->some = 0;
    }
    return 1;
}

static void cancelthread(Guest *) {}

static void newsync(Guest *g)
{
    Sync *s = &g->sync;
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_mutex_init(&s->lock, 0);
    pthread_cond_init(&s->cond, &a);
    pthread_condattr_destroy(&a);
}

static void freesync(Guest *g)
{
    if (g->sync.some) {
        pthread_detach(g->sync.thread);
    }
    pthread_cond_destroy(&g->sync.cond);
    pthread_mutex_destroy(&g->sync.lock);
}
#endif


// The debugger's functions, on the guest's thread

struct Enter {
    b32 ok;
    b32 pause;                      // the owner wants a stop
};

// Before a call of one, and after it. Not ok once the guest is to die, or,
// for those that are called even then (dying), is given up. guestclose
// waits for the one under way, so none runs when it has returned.
static Enter enterctx(Guest *g, b32 dying = 0)
{
    Enter r = {};
    glock(g);
    r.ok     = dying ? !g->orphan : !g->kill;
    r.pause  = g->pause;
    g->inctx = r.ok;
    gunlock(g);
    return r;
}

static void leavectx(Guest *g)
{
    glock(g);
    g->inctx = 0;
    gunlock(g);
}

static void changed(Guest *g)
{
    otell(g);
    if (enterctx(g, 1).ok) {
        g->conf.onchange(g->conf.ctx);
        leavectx(g);
    }
}


// Waiting, on the guest's thread

// Stop until guestgo. Returns 0 if the guest is to end instead.
static b32 park(Guest *g, i32 why, swashm_DebugEvent *ev)
{
    glock(g);
    if (g->kill) {
        gunlock(g);
        return 0;                   // not STOPPED for a moment
    }
    g->go       = 0;
    g->pause    = 0;                // whatever stops it will do
    g->why      = why;
    g->ev       = ev;
    g->writable = !ev || ev==&g->sitestop;
    g->state    = GUEST_STOPPED;    // from here on ctx is the owner's
    gunlock(g);
    changed(g);
    glock(g);
    while (!g->go && !g->kill) {
        await(g, -1);
    }
    g->state = GUEST_RUNNING;       // and now it's this thread's
    g->why   = 0;
    g->ev    = 0;
    b32 live = !g->kill;
    gunlock(g);
    return live;
}

// Say, with the lock held, what the guest is about to wait for.
static void nowwaits(Guest *g, i32 what)
{
    g->waits = what;
    gunlock(g);
    changed(g);
    glock(g);
}

static void ringput(Ring *r, u8 *p, iz len)
{
    iz at    = r->end & (r->cap - 1);
    iz first = r->cap-at<len ? r->cap-at : len;
    copybytes(r->data+at, p, first);
    copybytes(r->data, p+first, len-first);
    r->end += len;
}

static void ringget(Ring *r, u8 *p, iz len)
{
    iz at    = r->beg & (r->cap - 1);
    iz first = r->cap-at<len ? r->cap-at : len;
    copybytes(p, r->data+at, first);
    copybytes(p+first, r->data, len-first);
    r->beg += len;
}

// How many bytes of a stream there is room for: none if there is no run left
// for them either.
static iz outroom(Guest *g, i32 stream)
{
    iz last = g->runend - 1;
    b32 same = g->runend>g->runbeg &&
               g->order[last&(countof(g->order)-1)]==stream;
    if (!same && g->runend-g->runbeg==countof(g->order)) {
        return 0;
    }
    return g->out[stream].cap - (g->out[stream].end - g->out[stream].beg);
}

// Move bytes from or into a ring, past the first so many of the guest's, as
// far as there is room: how many. The lock is held.
static iz ringmove(Ring *r, Iov *v, i32 n, iz skip, iz have, b32 put)
{
    iz moved = 0;
    for (i32 i = 0; i<n && have; i++) {
        iz pass = skip<v[i].len ? skip : v[i].len;
        iz len  = v[i].len-pass<have ? v[i].len-pass : have;
        if (put) {
            ringput(r, v[i].buf+pass, len);
        } else {
            ringget(r, v[i].buf+pass, len);
        }
        skip  -= pass;
        have  -= len;
        moved += len;
    }
    return moved;
}

static void outran(Guest *g, i32 stream, iz len)  // it wrote so much more
{
    iz last = (g->runend - 1) & (countof(g->order)-1);
    if (g->runend==g->runbeg || g->order[last]!=stream) {
        last           = g->runend++ & (countof(g->order)-1);
        g->order[last] = (u8)stream;
        g->runs[last]  = 0;
    }
    g->runs[last] += len;
}

// The host's Stdio: input (stream 0), output (1 and 2) and sleeps (-1). A
// write that may wait does until all of it is written, as to a terminal or
// a pipe, since many a program takes that for granted. A pause amid it has
// it made again, from where it was (written).
static Count guestio(void *ctx, i32 stream, Iov *v, i32 n, i64 timeout)
{
    Guest *g     = (Guest *)ctx;
    Count  c     = {};
    b32    put   = stream > 0;
    b32    tell  = 0;               // the owner is to know of it
    iz     total = 0;
    for (i32 i = 0; i < n; i++) {
        total += v[i].len;
    }
    if (n && !total) {
        return c;
    }
    i64 now   = os_clock(g->os, CLK_MONOTONIC);
    i64 until = timeout<0 ? -1 : addsat(now, (u64)timeout);
    glock(g);
    c.n = put ? g->written : 0;
    g->written = 0;
    for (;;) {
        iz have = stream<0 ? 0 : put ? outroom(g, stream)
                                     : g->in.end - g->in.beg;
        if (g->kill || g->pause) {
            g->written = c.n;
            c.n   = 0;
            c.err = E_INTR;
            break;
        } else if (have) {
            b32 none  = g->runbeg == g->runend;
            iz  moved = ringmove(put ? g->out+stream : &g->in, v, n, c.n, have, put);
            c.n += moved;
            if (put) {
                outran(g, stream, moved);
                tell |= none;       // the owner had taken it all
            } else {
                tell = g->in.beg==g->in.end && !g->ineof;   // it may have more
            }
            if (!put || c.n>=total || until>=0) {
                break;
            }
            g->waits = 0;           // the next wait for room is another, to tell of
            continue;
        } else if (!stream && g->ineof) {
            break;
        } else if (until>=0 && now>=until) {
            c.err = E_AGAIN;
            break;
        } else if (!g->waits) {
            nowwaits(g, stream<0 ? WAIT_SLEEP : put ? WAIT_OUTPUT
                                                    : WAIT_INPUT);
            continue;               // look again: the lock was let go
        }
        await(g, until);
        now = os_clock(g->os, CLK_MONOTONIC);
    }
    tell    |= g->waits != 0;       // it's over
    g->waits = 0;
    gunlock(g);
    if (tell) {
        changed(g);
    }
    return c;
}


// Running, on the guest's thread

static int guesthook(void *ctx, swashm_DebugEvent *e)
{
    Guest *g   = (Guest *)ctx;
    i32    why = 0;
    Enter  in  = enterctx(g);
    if (!in.ok) {
        return SWASHM_DEBUG_ABORT;
    } else if (e->event==SWASHM_EV_FAULT && g->w && g->w->exited) {
        why = 0;                    // proc_exit's trap: it's no fault
    } else if (g->conf.onevent(g->conf.ctx, e, in.pause)) {
        why = STOP_EVENT;
    }
    leavectx(g);
    #ifdef GUESTTEST
    gueststale += e->event==SWASHM_EV_PAUSE && !in.pause;
    #endif
    if (why && e->suspendable) {
        g->sitestop = *e;
        return SWASHM_DEBUG_SUSPEND;    // to park in goon
    } else if (why && !park(g, why, e)) {
        return SWASHM_DEBUG_ABORT;
    }
    return SWASHM_DEBUG_CONTINUE;
}

// Go on from r, a call's or a resume's, until it's the end. The fuel can't
// run out, but for a host function that asks for more than there is.
static swashm_Result goon(Guest *g, swashm_Result r)
{
    while (r.resumable && r.status!=SWASHM_OUTOFFUEL) {
        i32 why = r.status==SWASHM_YIELDED     ? STOP_IMPORT :
                  r.status==SWASHM_INTERRUPTED ? STOP_WAIT   : STOP_EVENT;
        if (why!=STOP_EVENT && enterctx(g).ok) {
            g->conf.onhost(g->conf.ctx, why);
            leavectx(g);
        }
        if (!park(g, why, why==STOP_EVENT ? &g->sitestop : 0)) {
            break;
        }
        swashm_setfuel(g->exec, SWASHM_FUELMAX);
        r = swashm_resume(g->exec);
    }
    if (r.resumable) {
        swashm_abandon(g->exec);
        r.resumable = 0;
    }
    return r;
}

// The instance is there to be called.
static void tellcall(Guest *g)
{
    if (enterctx(g).ok) {
        g->conf.oncall(g->conf.ctx, g->inst);
        leavectx(g);
    }
}

// Call an export, and go on until it's the end.
static swashm_Result callexport(Guest *g, iz exp, swashm_Val *args, i32 nargs,
                                swashm_Val *results, i32 nresults)
{
    tellcall(g);
    swashm_Extern f = swashm_exportat(g->inst, exp);
    return goon(g, swashm_call(g->exec, f.as.func, args, nargs, results,
                               nresults));
}

// Take down the arguments of a call of a stub, for the owner to look at.
static void takeargs(Guest *g, iz import, swashm_Call *c)
{
    swashm_Signature sig = swashm_importinfo(g->module, import).type.sig;
    g->import    = import;
    g->ncallargs = sig.nparams<MAXARGS ? sig.nparams : (i32)MAXARGS;
    for (i32 i = 0, slot = 0; i < g->ncallargs; i++) {
        b32 wide = sig.params[i] == SWASHM_V128;
        g->callargs[i] = {sig.params[i], {}};
        copybytes((u8 *)&g->callargs[i].as, (u8 *)(c->slots+slot), wide ? 16 : 8);
        slot += 1 + wide;
    }
}

// Give a call of a stub its results, and zeros to the next.
static void giveresults(Answer *r, swashm_Call *c)
{
    for (i32 i = 0, slot = 0; i < r->n; i++) {
        b32 wide = r->vals[i].type == SWASHM_V128;
        copybytes((u8 *)(c->slots+slot), (u8 *)&r->vals[i].as, wide ? 16 : 8);
        r->vals[i].as = r->always ? r->vals[i].as : swashm_Value{};
        slot += 1 + wide;
    }
}

static int stub(swashm_Call *c)
{
    Stub        *s    = (Stub *)c->user;
    Guest       *g    = s->g;
    GuestConfig *conf = &g->conf;
    Answer      *r    = g->answers + s->import;
    if (conf->onimport) {
        if (!enterctx(g).ok) {
            return SWASHM_INTERRUPTED;
        }
        int status = conf->onimport(conf->ctx, s->import, c);
        leavectx(g);
        return status;
    } else if (conf->stubs==STUB_STOP && !c->resumed && !r->always) {
        takeargs(g, s->import, c);
        return SWASHM_YIELDED;
    }
    giveresults(r, c);
    return SWASHM_OK;
}

// Something of the import's type: a function that is a stub, or a memory,
// table, global or tag of its own.
static swashm_Extern makeimport(Guest *g, iz i, Stub *user)
{
    swashm_Store     *s = g->store;
    swashm_ExternType t = swashm_importinfo(g->module, i).type;
    swashm_Extern     e = {};
    if (t.type & SWASHM_CONCRETE) {
        t.type = swashm_storetype(s, g->module, (iz)(t.type>>32),
                                  !(t.type & SWASHM_NONNULL));
    }
    swashm_Val zero = {t.type, {}};
    e.kind = t.kind;
    switch (t.kind) {
    case SWASHM_EXTERN_FUNC: {
        swashm_FuncType *ft = swashm_importtype(s, g->module, i);
        e.as.func = ft ? swashm_newfunc(s, ft, stub, user) : 0;
        break;
    }
    case SWASHM_EXTERN_TAG: {
        swashm_FuncType *ft = swashm_importtype(s, g->module, i);
        e.as.tag = ft ? swashm_newtag(s, ft) : 0;
        break;
    }
    case SWASHM_EXTERN_MEMORY: e.as.memory = swashm_newmemory(s, &t);      break;
    case SWASHM_EXTERN_TABLE:  e.as.table  = swashm_newtable(s, &t, zero);  break;
    case SWASHM_EXTERN_GLOBAL: e.as.global = swashm_newglobal(s, &t, zero); break;
    }
    return e.as.ptr ? e : swashm_Extern{};
}

// A message may have a name in it, and that any length.
static void saymessage(void *ctx, Str s)
{
    Guest *g   = (Guest *)ctx;
    Str    pre = "swashm-wasi: ";
    if (!g->nwords && s.len>pre.len && takehead(s, pre.len)==pre) {
        s = cuthead(s, pre.len);
    }
    iz room = countof(g->words) - g->nwords;
    iz len  = s.len<room ? s.len : room;
    copybytes(g->words+g->nwords, s.data, len);
    g->nwords += len;
}

// Put a file in the place of the guest's stdin, as a shell does. 0 if it
// can't be read.
static b32 openinput(Guest *g, Arena scratch)
{
    Str  path = fromswashm(g->conf.input);
    iz   h    = openfile(scratch, path);
    Stat st   = {};
    if (h != -1) {
        st = os_stat(g->os, scratch, h, {});
    }
    if (h==-1 || st.err || st.type==FT_DIR) {
        if (h != -1) os_close(g->os, h);
        fail(g->err, "cannot read ", path);
        return 0;
    }
    Fd *f = g->w->fds;
    *f      = {};
    f->h    = h;
    f->type = st.type;
    f->base = typerights(st.type, 0) & R_STDIO;
    f->pos  = -1;
    f->open = 1;
    return 1;
}

// Make the instance and get it ready to call. 0 if that failed, or ended.
static b32 instantiate(Guest *g)
{
    swashm_Module *m = g->module;
    g->perm         = g->conftop;
    g->err          = newbuf(&g->perm, g->os, 1<<10);
    g->err->sink    = saymessage;
    g->err->sinkctx = g;

    // The guest's stdio, files, arguments and environment
    if (g->wasi) {
        g->w = newwasi(g->os, {g->wasimem, g->wasimem+HOSTPERM}, &g->opt,
                       {g->wasimem+HOSTPERM, g->wasimem+HOSTPERM+HOSTTEMP},
                       g->err, {guestio, g});
        if (!g->w) {
            return 0;               // a mount: it said so
        } else if (g->conf.input.data && !openinput(g, g->w->scratch)) {
            return 0;
        }
    }

    swashm_Config sc = {};
    sc.mempages = g->conf.pages ? g->conf.pages : 65536;
    sc.alloc    = os_memhook;
    iz cap      = swashm_instancebytes(m, &sc);
    cap         = (g->conf.region ? g->conf.region : (iz)REGION) +
                  (cap<0 ? 0 : cap);
    g->region     = os_alloc(cap);
    g->regionsize = cap;
    swashm_Arena region = {g->region, g->region + cap};
    g->store          = g->region ? swashm_newstore(&region, &sc) : 0;
    swashm_ExecConfig xc = {};
    xc.stack = g->conf.stack;
    swashm_Exec   *x  = g->store ? swashm_newexec(g->store, &xc) : 0;
    swashm_Linker *l  = x ? swashm_newlinker(g->store) : 0;
    if (!l || (g->w && definewasi(l, g->store, g->w))) {
        print(g->err, "out of memory for the store");
        flush(g->err);
        return 0;
    }
    swashm_setfuel(x, SWASHM_FUELMAX);
    swashm_debughook(x, guesthook, g);
    glock(g);
    g->exec = x;                    // from here on the owner can reach it
    if (g->pause) {
        swashm_debugpause(x);
    }
    gunlock(g);
    if (!enterctx(g).ok) {
        return 0;
    }
    g->begun = 1;
    g->conf.onbegin(g->conf.ctx, x);
    leavectx(g);

    // Its imports: WASI's, and something for each that isn't
    iz             n       = swashm_importcount(m);
    swashm_Extern *externs = alloc<swashm_Extern>(&g->perm, n+1);
    Stub          *stubs   = alloc<Stub>(&g->perm, n+1);
    for (iz i = 0; i < n; i++) {
        swashm_Port    p   = swashm_importinfo(m, i);
        swashm_Extern  own = {};
        for (iz j = 0; g->w && j<countof(wasifuncs); j++) {
            if (fromswashm(p.module)==Str("wasi_snapshot_preview1") &&
                fromswashm(p.name)==wasifuncs[j].name) {
                own.kind    = SWASHM_EXTERN_FUNC;
                own.as.func = g->w->binds[j].func;
            }
        }
        stubs[i]   = {g, i};
        externs[i] = own.kind ? own : makeimport(g, i, stubs+i);
        if (!externs[i].kind) {
            g->import = i;
            print(g->err, "cannot stand in for the import ");
            printquoted(g->err, fromswashm(p.name));
            flush(g->err);
            return 0;
        }
    }

    swashm_Result r = goon(g, swashm_instantiate(x, m, externs, n));
    g->result = r;
    g->inst   = r.instance;         // failed, or killed, if there is one
    if (r.status) {
        return 0;
    }
    tellcall(g);
    if (g->w) {
        swashm_Extern mem = swashm_export(g->inst, swashm_str("memory"));
        if (mem.kind==SWASHM_EXTERN_MEMORY &&
            !(swashm_externtype(mem).flags & SWASHM_ADDR64)) {
            g->w->memory = mem.as.memory;
        }
    }
    if (g->init >= 0) {
        g->result = callexport(g, g->init, 0, 0, 0, 0);
    }
    return !g->result.status;
}

static void freeguest(Guest *);

static void guestmain(Guest *g)
{
    b32 ok = g->inst || instantiate(g);
    if (ok && g->exp>=0) {
        g->result = callexport(g, g->exp, g->args, g->nargs, g->results,
                               g->nresults);
        ok = !g->result.status;
        if (g->w && g->exp==g->entry) {
            closewasi(g->w);        // as when its process ends
        }
    }
    if (g->begun && enterctx(g, 1).ok) {
        g->conf.onend(g->conf.ctx);
        leavectx(g);
    }
    glock(g);
    g->state = GUEST_IDLE;          // from here on ctx is the owner's
    g->why   = g->kill                ? END_KILLED :
               ok                     ? END_RETURN :
               g->w && g->w->exited   ? END_EXIT   :
               g->result.status==SWASHM_LINKERR || !g->inst ? END_LINK
                                                            : END_FAULT;
    b32 orphan = g->orphan;
    gunlock(g);
    if (orphan) {
        freeguest(g);
        return;
    }
    changed(g);
    #if !_WIN32
    glock(g);
    g->sync.gone = 1;               // but for this and what pthread_join
    gwake(g);                       //   waits for
    pthread_mutex_unlock(&g->sync.lock);
    #endif
}


// The owner's side

swashm_Str guestfile(swashm_Str path)
{
    // Room for any path (widepath): the host's os_oom ends the process
    iz    cap = path.len*4 + (1<<18);
    byte *mem = os_alloc(cap);
    Str   r   = {};
    if (mem) {
        r = os_readfile(0, {mem, mem+cap}, fromswashm(path));
        os_free(mem, cap);
    }
    return toswashm(r);
}

swashm_Str guestbytes(swashm_Str s)
{
    Str r = {(u8 *)os_alloc(s.len+1), s.len};
    if (!r.data) {
        return {};
    }
    copybytes(r.data, (u8 *)s.data, s.len);
    return toswashm(r);
}

// The bytes of a module's custom sections but for its names: of its debug
// information, for the most part. A module that can't be walked to its end
// can't be loaded either.
static iz custombytes(Str wasm)
{
    iz  custom = 0;
    b32 ok     = 1;
    for (iz i = 8; ok && i<wasm.len;) {
        iz  beg  = i;
        u8  id   = wasm[i++];
        u32 size = leb32(wasm, &i, &ok);
        if (!ok || (i64)size>wasm.len-i) {
            break;
        }
        Str body = {wasm.data+i, (iz)size};
        iz  j    = 0;
        u32 len  = id ? 0 : leb32(body, &j, &ok);
        i += size;
        if (!id && ok && (i64)len<=body.len-j &&
            takehead(cuthead(body, j), len)!=Str("name")) {
            custom += i - beg;
        }
    }
    return custom;
}

void guestfree(swashm_Str s)
{
    if (s.data) {
        os_free((byte *)s.data, s.len+1);
    }
}

// swashm_load's bound for perm. Custom sections take an eighth of what the
// rest does.
static iz loadperm(Str wasm)
{
    iz custom = custombytes(wasm);
    return SWASHM_LOAD_PERM_FIXED + custom*SWASHM_LOAD_PERM_PER_CUSTOM_BYTE +
           (wasm.len - custom)*SWASHM_LOAD_PERM_PER_BYTE_DEBUG;
}

GuestOpen guestopen(swashm_Str wasm)
{
    GuestOpen r = {};
    r.load.status = SWASHM_OOM;
    iz    permlen    = loadperm(fromswashm(wasm));
    iz    scratchlen = loadbound(maxbody(fromswashm(wasm)),
                                 SWASHM_LOAD_SCRATCH_PER_BYTE_DEBUG,
                                 SWASHM_LOAD_SCRATCH_FIXED);
    byte *permmem    = os_alloc(permlen);
    byte *loadmem    = scratchlen ? os_alloc(scratchlen) : 0;
    byte *wasimem    = os_alloc((iz)HOSTPERM + HOSTTEMP);
    if (permmem && loadmem && wasimem) {
        swashm_Arena      perm    = {permmem, permmem+permlen};
        swashm_Arena      scratch = {loadmem, loadmem+scratchlen};
        swashm_LoadConfig lc      = {};
        lc.flags = SWASHM_LOAD_NAMES | SWASHM_LOAD_CUSTOM | SWASHM_LOAD_BORROW |
                   SWASHM_LOAD_DEBUG;
        r.load = swashm_load(&perm, scratch, wasm, &lc);
        byte *tail = (byte *)(((uz)perm.beg + 0xffff) & ~(uz)0xffff);
        if (r.load.module && tail<permmem+permlen) {
            os_free(tail, permmem+permlen-tail);
            permlen = tail - permmem;
        }
    }
    if (loadmem) os_free(loadmem, scratchlen);

    // Room for all that is allocated here, which never fails: the host's
    // os_oom ends the process
    iz    each    = sizeof(swashm_Extern) + sizeof(Stub) + sizeof(Answer);
    iz    confcap = CONFCAP;
    iz    size    = 0;
    byte *selfmem = 0;
    if (r.load.module) {
        iz n = swashm_importcount(r.load.module);
        for (iz i = 0; i < n; i++) {
            confcap += swashm_importinfo(r.load.module, i).type.sig.nresults *
                       (iz)sizeof(swashm_Val);
        }
        confcap += n * each;
        size     = confcap + 2*OUTCAP + INCAP;
        selfmem  = os_alloc(size);
    }
    if (!selfmem) {
        r.load.status = r.load.status ? r.load.status : (int)SWASHM_OOM;
        r.load.module = 0;
        if (permmem) os_free(permmem, permlen);
        if (wasimem) os_free(wasimem, HOSTPERM+HOSTTEMP);
        guestfree(wasm);
        return r;
    }

    Arena  a = {selfmem, selfmem+confcap};
    Guest *g = alloc<Guest>(&a);
    g->os          = alloc<Os>(&a);
    g->size        = size;
    g->confend     = selfmem + confcap;
    g->in          = {(u8 *)g->confend, INCAP, 0, 0};
    g->out[1]      = {g->in.data + INCAP, OUTCAP, 0, 0};
    g->out[2]      = {g->out[1].data + OUTCAP, OUTCAP, 0, 0};
    g->wasimem     = wasimem;
    g->wasm        = fromswashm(wasm);
    g->modulemem   = permmem;
    g->modulesize  = permlen;
    g->module      = r.load.module;
    newsync(g);

    g->answers = alloc<Answer>(&a, swashm_importcount(g->module));
    for (iz i = 0; i < swashm_importcount(g->module); i++) {
        swashm_Port p = swashm_importinfo(g->module, i);
        Answer      t = {};
        t.n    = p.type.kind==SWASHM_EXTERN_FUNC ? p.type.sig.nresults : -1;
        t.vals = alloc<swashm_Val>(&a, t.n<0 ? 0 : t.n);
        for (i32 k = 0; k < t.n; k++) {
            t.vals[k].type = p.type.sig.results[k];
        }
        g->answers[i] = t;
        g->wasi |= fromswashm(p.module) == Str("wasi_snapshot_preview1");
    }
    g->confbeg = a.beg;
    g->conftop = a;
    g->perm    = a;
    iz  *which[] = {&g->entry, &g->init};
    Str  names[] = {"_start", "_initialize"};
    for (iz i = 0; i < countof(names); i++) {
        iz e = swashm_exportindex(g->module, toswashm(names[i]));
        swashm_ExternType t = e<0 ? swashm_ExternType{}
                                  : swashm_exportinfo(g->module, e).type;
        *which[i] = t.kind==SWASHM_EXTERN_FUNC && !t.sig.nparams &&
                    !t.sig.nresults ? e : -1;
    }
    r.guest = g;
    return r;
}

swashm_Module *guestmodule(Guest *g)
{
    return g->module;
}

swashm_Size guestentry(Guest *g)
{
    return g->entry;
}

GuestListing guestlisting(Guest *g)
{
    // Its names and lookups take this many bytes for each byte of names and
    // code at most (see dap.cpp), and only until it's made
    GuestListing r     = {};
    Listing     *l     = g->listing;
    iz           bytes = g->wasm.len - custombytes(g->wasm);
    iz           cap   = loadbound(bytes, 96, (iz)1<<22);
    byte        *mem   = !l && cap ? os_alloc(cap) : 0;
    if (mem) {
        Arena  a     = {mem, mem+cap};
        OpMap *map   = newopmap(&a);
        Names *names = newnames(&a, g->module, g->wasm);
        l            = newlisting(g->module, map, g->wasm, "", names);
        g->listing   = l;
        os_free(mem, cap);
    }
    if (l) {
        r.nlines  = l->nlines;
        r.offsets = l->ioff;
        r.lines   = l->iline;
        r.ninsts  = l->ninsts;
    }
    return r;
}

swashm_Str guestline(Guest *g, swashm_Size i)
{
    return toswashm(g->listing->lines[i]);
}

swashm_Size guestcommandsize(swashm_Str *args, int nargs)
{
    iz r = 1 << 14;
    for (i32 i = 0; i < nargs; i++) {
        r += args[i].len + 256;     // options' arrays, and a mount's name
    }
    return r;
}

// Say what is wrong with a command line that Swashm won't take, which only
// has its usage to say. Each option with a value is tried by itself.
static Str whynot(Arena *a, Str *argv, i32 argc, Buf *err)
{
    for (i32 i = 1; i < argc; i++) {
        Str arg = argv[i];
        if (arg == Str("--")) {
            break;
        } else if (arg==Str("-E")) {
            continue;
        } else if (arg.len!=2 || findbyte("drepsR", arg[1])<0) {
            return concat(a, "no such option: ", arg);
        } else if (i+1 == argc) {
            return concat(a, "this option needs a value: ", arg);
        }
        Arena t     = *a;
        Str   one[] = {argv[0], arg, argv[++i], "x"};
        if (parseargs(&t, one, countof(one), err).status != -1) {
            Str r = concat(a, "not a value for ", arg);
            return concat(a, concat(a, r, ": "), argv[i]);
        }
    }
    return "no FILE.wasm to run";
}

static void dropmessage(void *, Str) {}

GuestCommand guestcommand(swashm_Str *args, int nargs, void *mem,
                          swashm_Size cap)
{
    GuestCommand r    = {};
    Arena        a    = {(byte *)mem, (byte *)mem+cap};
    Str         *argv = alloc<Str>(&a, nargs+1);
    argv[0] = "wasm-debug";
    for (i32 i = 0; i < nargs; i++) {
        argv[i+1] = fromswashm(args[i]);
    }
    Buf *err  = newbuf(&a, 0, 1<<10);
    err->sink = dropmessage;

    // What a debugger has no use for goes the way of what doesn't exist
    b32 ok = 1;
    for (i32 i = 1; i<=nargs && argv[i].len>1 && argv[i][0]=='-'; i++) {
        if (argv[i] == Str("--")) {
            break;
        }
        ok &= argv[i]!=Str("-f") && argv[i]!=Str("--dap");
        i  += argv[i] != Str("-E");
    }
    Arena  t = a;
    Parsed p = ok ? parseargs(&a, argv, nargs+1, err) : Parsed{};
    if (!ok || p.status!=-1) {
        r.message = toswashm(whynot(&t, argv, nargs+1, err));
        return r;
    }
    Options *o = &p.opt;
    r.path        = toswashm(o->path);
    r.conf.args   = args + nargs - o->nargs;
    r.conf.nargs  = o->nargs;
    r.conf.allenv = o->allenv;
    r.conf.region = o->region;
    r.conf.stack  = o->stack;
    r.conf.pages  = o->pages;
    r.conf.nenvs  = o->nenvs;
    r.conf.envs   = alloc<swashm_Str>(&a, o->nenvs);
    for (i32 i = 0; i < o->nenvs; i++) {
        r.conf.envs[i] = toswashm(o->envs[i]);
    }
    r.conf.nmounts = o->nmounts;
    r.conf.mounts  = alloc<GuestMount>(&a, o->nmounts);
    for (i32 i = 0; i < o->nmounts; i++) {
        Mount m = o->mounts[i];
        r.conf.mounts[i] = {toswashm(m.host), toswashm(m.guest), m.ro};
    }
    return r;
}

static Str keep(Arena *a, swashm_Str s)
{
    Str r = {alloc<u8>(a, s.len), s.len};
    copybytes(r.data, (u8 *)s.data, s.len);
    return r;
}

int guestconfig(Guest *g, GuestConfig *c)
{
    iz need = c->input.len;
    for (i32 i = 0; i < c->nargs; i++) {
        need += c->args[i].len + (iz)sizeof(Str);
    }
    for (i32 i = 0; i < c->nenvs; i++) {
        need += c->envs[i].len + (iz)sizeof(Str);
    }
    for (i32 i = 0; i < c->nmounts; i++) {
        need += c->mounts[i].host.len + c->mounts[i].guest.len +
                (iz)sizeof(Mount);
    }
    if (g->state!=GUEST_LOADED || need>CONFCAP/2) {
        return 0;
    }
    Arena a   = {g->confbeg, g->confend};
    g->conf   = *c;
    g->opt    = {};
    g->opt.fuel    = SWASHM_FUELMAX;
    g->opt.allenv  = c->allenv;
    g->opt.nargs   = c->nargs;
    g->opt.nenvs   = c->nenvs;
    g->opt.nmounts = c->nmounts;
    g->opt.args    = alloc<Str>(&a, c->nargs);
    g->opt.envs    = alloc<Str>(&a, c->nenvs);
    g->opt.mounts  = alloc<Mount>(&a, c->nmounts);
    for (i32 i = 0; i < c->nargs; i++) {
        g->opt.args[i] = keep(&a, c->args[i]);
    }
    for (i32 i = 0; i < c->nenvs; i++) {
        g->opt.envs[i] = keep(&a, c->envs[i]);
    }
    for (i32 i = 0; i < c->nmounts; i++) {
        GuestMount m = c->mounts[i];
        g->opt.mounts[i] = {keep(&a, m.host), keep(&a, m.guest), m.ro};
    }
    if (c->input.data) {
        g->conf.input = toswashm(keep(&a, c->input));
    }
    g->conftop = a;
    return 1;
}

// Free what the instance has, with no thread of its own left.
static void dropinstance(Guest *g)
{
    if (g->w) {
        closewasi(g->w);
    }
    if (g->store) {
        swashm_release(g->store);
    }
    if (g->region) {
        os_free(g->region, g->regionsize);
    }
    g->w      = 0;
    g->store  = 0;
    g->region = 0;
    g->exec   = 0;
    g->inst   = 0;
    g->begun  = 0;
    g->kill   = 0;
    g->pause  = 0;
    g->why    = 0;
    g->waits  = 0;
    g->ineof  = 0;
    g->in.beg = g->in.end;
    g->state  = GUEST_LOADED;
}

static void freeguest(Guest *g)
{
    dropinstance(g);
    freesync(g);
    if (g->listing) {
        os_free((byte *)g->listing, g->listing->size);
    }
    os_free((byte *)g->wasm.data, g->wasm.len+1);
    os_free(g->modulemem, g->modulesize);
    os_free(g->wasimem, HOSTPERM+HOSTTEMP);
    os_free((byte *)g, g->size);
}

int guestcall(Guest *g, swashm_Size exp, swashm_Val *args, int nargs)
{
    glock(g);
    i32 state = g->state;
    gunlock(g);
    b32 ready = state==GUEST_LOADED ||
                (state==GUEST_IDLE && g->inst && exp>=0 &&
                 swashm_instancestate(g->inst)==SWASHM_READY);
    swashm_Port p = {};
    if (exp>=0 && exp<swashm_exportcount(g->module)) {
        p = swashm_exportinfo(g->module, exp);
    } else if (exp == -1) {
        p.type.kind = SWASHM_EXTERN_FUNC;   // as if () -> ()
    }
    if (!ready || p.type.kind!=SWASHM_EXTERN_FUNC || nargs>MAXARGS ||
        nargs!=p.type.sig.nparams || p.type.sig.nresults>MAXARGS) {
        return 0;
    }
    jointhread(g, -1);              // it's on its last instructions
    g->exp      = exp;
    g->nargs    = nargs;
    g->nresults = p.type.sig.nresults;
    g->nwords   = 0;
    g->result   = {};
    for (i32 i = 0; i < nargs; i++) {
        g->args[i] = args[i];
    }
    g->pause   = 0;
    g->written = 0;
    if (g->w) {
        g->w->exited = 0;           // that was the last call's end
    }
    g->state   = GUEST_RUNNING;     // from here on ctx is the guest's
    b32 ok   = startthread(g);
    if (!ok) {
        g->state = state;
    }
    return ok;
}

void guestgo(Guest *g)
{
    glock(g);
    if (g->state == GUEST_STOPPED) {
        g->go    = 1;
        g->state = GUEST_RUNNING;   // from here on ctx is the guest's
        g->why   = 0;
        g->ev    = 0;
    }
    gunlock(g);
    gwake(g);
}

void guestwait(Guest *g, int ms)
{
    i64 end = os_clock(g->os, CLK_MONOTONIC) + (i64)ms*1000000;
    glock(g);
    while (g->state==GUEST_RUNNING && !g->waits && os_clock(g->os, CLK_MONOTONIC)<end) {
        owait(g, end);
    }
    gunlock(g);
}

void guestpause(Guest *g)
{
    glock(g);
    if (g->state == GUEST_RUNNING) {
        g->pause = 1;
        if (g->exec && (!g->waits || guestrace)) {  // else the wait will do
            swashm_debugpause(g->exec);
        }
    }
    gunlock(g);
    gwake(g);
}

int guestanswer(Guest *g, swashm_Size import, swashm_Val *vals, int n,
                int always)
{
    if (import<0 || import>=swashm_importcount(g->module)) {
        return 0;
    }
    Answer *r = g->answers + import;
    glock(g);
    b32 ok = g->state!=GUEST_RUNNING && r->n>=0 && (!n || n==r->n);
    for (i32 i = 0; ok && i<n; i++) {
        ok = vals[i].type == r->vals[i].type;
    }
    for (i32 i = 0; ok && i<r->n; i++) {
        r->vals[i].as = n ? vals[i].as : swashm_Value{};
    }
    r->always = ok ? always : r->always;
    gunlock(g);
    return ok;
}

int guestkill(Guest *g, int ms)
{
    glock(g);
    b32 runs = g->state==GUEST_RUNNING || g->state==GUEST_STOPPED;
    if (runs) {
        g->kill  = 1;
        g->state = GUEST_RUNNING;   // from here on ctx is the guest's
        g->why   = 0;
        g->ev    = 0;
        if (g->exec) {
            swashm_debugpause(g->exec);
            swashm_interrupt(g->exec);
        }
    }
    gunlock(g);
    gwake(g);
    i64 end = os_clock(g->os, CLK_MONOTONIC) + (i64)ms*1000000;
    for (i32 wait = ms>0; !jointhread(g, wait);) {
        cancelthread(g);
        if (os_clock(g->os, CLK_MONOTONIC) > end) {
            return 0;
        }
        wait = wait<16 ? wait*2 : 16;
    }
    dropinstance(g);
    return 1;
}

void guestlock(Guest *g)
{
    glock(g);
}

void guestunlock(Guest *g)
{
    gunlock(g);
}

void guestclose(Guest *g, int ms)
{
    if (!guestkill(g, ms)) {
        glock(g);
        while (g->inctx) {          // it's soon done, and while it isn't,
            gunlock(g);             //   the guest can't free itself
            os_yield(g->os);
            glock(g);
        }
        b32 late  = g->state == GUEST_IDLE;     // it ended just now
        g->orphan = !late;
        gunlock(g);
        if (!late) {
            return;
        }
        jointhread(g, -1);
    }
    freeguest(g);
}

swashm_Size guestread(Guest *g, unsigned char *buf, swashm_Size cap,
                      int *stream)
{
    iz n = 0;
    glock(g);
    if (g->runbeg < g->runend) {
        iz    i = g->runbeg & (countof(g->order)-1);
        Ring *r = g->out + g->order[i];
        n       = g->runs[i]<cap ? g->runs[i] : cap;
        *stream = g->order[i];
        ringget(r, buf, n);
        g->runs[i] -= n;
        g->runbeg  += !g->runs[i];
    }
    b32 waits = g->waits == WAIT_OUTPUT;
    gunlock(g);
    if (waits) {
        gwake(g);
    }
    return n;
}

int guestwrite(Guest *g, swashm_Str s, int eof)
{
    glock(g);
    b32 ok = g->in.cap-(g->in.end-g->in.beg)>=s.len && !g->ineof;
    if (ok) {
        ringput(&g->in, (u8 *)s.data, s.len);
        g->ineof = eof;
    }
    gunlock(g);
    gwake(g);
    return ok;
}

GuestStatus gueststatus(Guest *g)
{
    GuestStatus r = {};
    glock(g);
    r.state    = g->state;
    r.why      = g->why;
    r.waits    = g->waits;
    r.event    = g->ev;
    r.writable = g->state==GUEST_IDLE ||
                 (g->state==GUEST_STOPPED && g->writable);
    r.exec     = g->exec;
    if (g->state != GUEST_RUNNING) {
        r.store    = g->store;
        r.instance = g->inst;
        r.import   = g->import;
        r.args     = g->callargs;
        r.nargs    = g->ncallargs;
    }
    if (g->state == GUEST_IDLE) {
        r.exitcode = g->w ? g->w->exitcode : 0;
        r.result   = g->result;
        r.results  = g->results;
        r.nresults = g->nresults;
        r.message  = {g->words, g->nwords};
        r.message.len -= g->nwords && g->words[g->nwords-1]=='\n';
    }
    gunlock(g);
    return r;
}

#endif // WASM_DEBUG_GUEST
