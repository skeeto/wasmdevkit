// guest_test.cpp: tests of guest.cpp, by a stand-in for the window
//
//   $ guest_test DIR [TEST]...     (DIR: an absolute path, of tests/guests/
//                                   as the kit builds them)
//
// The main thread does what the window's would: every call here but the
// callbacks is the owner's. Its guests stop and step by steps.cpp, by
// instruction alone, since nothing here reads their debug info.
//
// This is free and unencumbered software released into the public domain.
#include "engine.cpp"
#include "tests/testos.cpp"
#include "tests/checks.cpp"

extern int gueststale, guestrace;   // guest.cpp's, for the tests

#if _WIN32
#define W32(r, p) extern "C" __declspec(dllimport) r __stdcall p noexcept

struct MemCounters {
    u32 cb;
    u32 faults;
    uz  peakws, ws, qpp, qp, qpnp, qnp, pagefile, peakpagefile, priv;
};

struct MemInfo {
    void *base, *allocbase;
    u32   allocprotect, partition;
    uz    size;
    u32   state, protect, type;
};

struct Overlapped {
    uz    internal, high;
    u64   off;
    void *event;
};

W32(b32, CloseHandle(void *));
W32(void *, CreateEventA(void *, b32, b32, char const *));
W32(void *, CreateFileA(char const *, u32, u32, void *, u32, u32, void *));
W32(b32, DeviceIoControl(void *, u32, void *, u32, void *, u32, u32 *, void *));
W32(u32, GetLastError());
W32(b32, GetProcessHandleCount(uz, u32 *));
W32(b32, K32GetProcessMemoryInfo(uz, MemCounters *, u32));
W32(uz,  VirtualQuery(void *, MemInfo *, uz));
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#if __APPLE__
#  include <mach/mach.h>
#endif
#endif

enum { GUEST_GOON = -1 };           // for go: with the step as it was

struct Con {
    Event *changed;
    Dbg   dbg;
    Run   run;
    char  out[1<<16];               // what the guest wrote, the start of it
    iz    outlen;
    i64   outtotal;
    i32   events[8];                // seen, by SWASHM_EV_*
    b32   stopon[8];                // stop at these
    char const *mark;               // a function to break at, as it begins
    i32   marked;
    i32   caught;
    i32   stmts;                    // mark every third site STMT
    char  line[32];                 // that comes next, by takelines
    i32   linelen;
    i32   lines;
    i32   bad;
};

static char const *dir;

static Region *work;                // for what the debugger does here

static swashm_Str str(char const *s)
{
    return {(u8 *)s, (iz)strlen(s)};
}

static b32 same(swashm_Str s, char const *want)
{
    return s.len==(iz)strlen(want) && !memcmp(s.data, want, (uz)s.len);
}


// Callbacks, on the guest's thread

static Con *conof(void *ctx)
{
    return (Con *)((Run *)ctx)->ctx;
}

// What isn't a site the guest passes unless it's to stop there. The rest is
// for the debugger to say.
static int onevent(void *ctx, swashm_DebugEvent *e, int pause)
{
    Con *c    = conof(ctx);
    b32  site = e->event==SWASHM_EV_BREAK || e->event==SWASHM_EV_STEP ||
                e->event==SWASHM_EV_PAUSE;
    c->events[e->event]++;
    c->caught = e->caught;
    return (site || c->stopon[e->event]) && dbgevent(&c->dbg, e, pause);
}

static b32 onbreak(void *ctx, Dbg *, DbgPoint *)
{
    return ((Con *)ctx)->stopon[SWASHM_EV_BREAK];
}

static void onchange(void *ctx)
{
    os_signal(((Con *)ctx)->changed);
}

static void oncall(void *ctx, swashm_Instance *inst)
{
    Con           *c = conof(ctx);
    swashm_Module *m = swashm_moduleof(inst);
    b32        fresh = c->dbg.starting;
    dbgcalling(&c->dbg, inst);
    iz at = swashm_debugsite(m, 0);
    for (i32 i = 0; fresh && c->stmts && at>=0; i++) {
        if (i%3 == 0) {
            i32 marks = swashm_debugmark(inst, at, -1);
            swashm_debugmark(inst, at, marks | SWASHM_MARK_STMT);
        }
        at = swashm_debugsite(m, at+1);
    }
}


// The owner's helpers

static void drain(Con *c, Guest *g)
{
    static u8 buf[1<<16];
    i32 stream = 0;
    for (iz n; (n = guestread(g, buf, sizeof(buf), &stream));) {
        iz room = countof(c->out)-1 - c->outlen;
        iz take = n<room ? n : room;
        memcpy(c->out+c->outlen, buf, (uz)take);
        c->outlen   += take;
        c->outtotal += n;
        c->out[c->outlen] = 0;
    }
}

// Until it isn't running, or it waits for that, or for so long.
static GuestStatus settle(Con *c, Guest *g, i32 waits, i32 ms, b32 read = 1)
{
    double end = msnow() + ms;
    for (;;) {
        GuestStatus s = gueststatus(g);
        if (read) {
            drain(c, g);
        }
        double left = end - msnow();
        if (s.state!=GUEST_RUNNING || (waits && s.waits==waits) || left<=0) {
            return s;
        }
        waitfor(c->changed, (i32)left + 1);
    }
}

static Guest *open(char const *name)
{
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    swashm_Str wasm = guestfile(str(path));
    if (!wasm.data) {
        printf("    cannot read %s\n", path);
        failed++;
        return 0;
    }
    GuestOpen r = guestopen(wasm);
    if (!r.guest) {
        printf("    %s: %.*s: %.*s\n", name,
               (i32)swashm_statusname(r.load.status).len,
               swashm_statusname(r.load.status).data,
               (i32)r.load.message.len, r.load.message.data);
    }
    return r.guest;
}

static Con *reset(Con *c)
{
    static Event *changed = newevent();
    runfree(&c->run);
    *c = Con{};
    c->changed = changed;
    return c;
}

static GuestConfig config(Con *c, Guest *g)
{
    runjoin(&c->run, g, &c->dbg);
    c->dbg.when     = onbreak;
    c->dbg.whenctx  = c;
    c->dbg.throws   = THROWS_ALL;
    c->run.onchange = onchange;
    c->run.ctx      = c;
    GuestConfig r = runconfig(&c->run);
    r.onevent = onevent;
    r.oncall  = oncall;
    return r;
}

// With the arguments, the mount, and a variable.
static void configure(Con *c, Guest *g, char const *a1 = 0, i32 stubs = 0,
                      char const *mount = "mnt")
{
    static char mnt[1<<10];
    snprintf(mnt, sizeof(mnt), "%s/%s", dir, mount);
    swashm_Str  args[]   = {str("guest.wasm"), str(a1 ? a1 : ""), str("b c")};
    swashm_Str  envs[]   = {str("NAME=x")};
    GuestMount  mounts[] = {{str(mnt), str("mnt"), 0}};
    GuestConfig r = config(c, g);
    r.args    = args;
    r.nargs   = a1 ? 3 : 1;
    r.envs    = envs;
    r.nenvs   = 1;
    r.mounts  = mounts;
    r.nmounts = 1;
    r.stubs   = stubs;
    guestconfig(g, &r);
}

static iz startof(Guest *g, char const *name)
{
    swashm_Module   *m = guestmodule(g);
    swashm_DebugInfo d = swashm_debuginfo(m);
    for (i32 i = d.nfuncimports; i < d.nfuncs; i++) {
        swashm_DebugFunc f = swashm_debugfunc(m, i);
        if (same(f.name, name)) {
            return f.start;
        }
    }
    return -1;
}

// Call an export, to break where the function to mark begins.
static b32 call(Con *c, Guest *g, iz exp, swashm_Val *args, i32 nargs)
{
    DbgPoint p = {};
    p.at      = c->mark ? startof(g, c->mark) : -1;
    c->marked = p.at > 0;
    if (runidle(&c->run)) {
        runpoints(&c->run, {&p, c->marked, 1});
    }
    return guestcall(g, exp, args, nargs);
}

static b32 run(Con *c, Guest *g)
{
    return call(c, g, guestentry(g), 0, 0);
}

// Go on from a stop by a step of Swashm's, to the end of which steps.cpp
// sees, or with none.
static void go(Con *c, Guest *g, i32 how, i32 want = 0)
{
    static i32 hows[] = {GO_ON, GO_INTO1, GO_OVER1, GO_OUT1};
    Dbg *d = &c->dbg;
    if (gueststatus(g).state != GUEST_STOPPED) {
        return;
    } else if (how == GUEST_GOON) {
        if (dbggo(d, newarena(work), GO_ASWAS)) {
            return;
        }
    } else {
        i32 was = d->halt;
        dbggo(d, newarena(work), hows[how]);
        if (how && want && was!=HALT_TRAP) {
            dbgarm(d, how, want);   // by marks of the test's own
        }
    }
    guestgo(g);
}

static iz exportof(Guest *g, char const *name)
{
    return swashm_exportindex(guestmodule(g), str(name));
}

static swashm_Val vi32(i32 x)
{
    swashm_Val v = {SWASHM_I32, {}};
    v.as.i32 = x;
    return v;
}

static swashm_Val vi64(i64 x)
{
    swashm_Val v = {SWASHM_I64, {}};
    v.as.i64 = x;
    return v;
}

static swashm_Val vf32(float x)
{
    swashm_Val v = {SWASHM_F32, {}};
    memcpy(&v.as.f32, &x, 4);
    return v;
}

static swashm_Val vf64(double x)
{
    swashm_Val v = {SWASHM_F64, {}};
    memcpy(&v.as.f64, &x, 8);
    return v;
}

static swashm_Val vref(swashm_Type t, u64 word)
{
    swashm_Val v = {t, {}};
    v.as.ref = word;
    return v;
}

static double f64of(swashm_Val v)
{
    double d = 0;
    float  f = 0;
    memcpy(&d, &v.as.f64, 8);
    memcpy(&f, &v.as.f32, 4);
    return v.type==SWASHM_F32 ? f : d;
}

static void printstack(GuestStatus s, i32 most)
{
    swashm_DebugFrame f[32];
    iz n = swashm_debugframes(s.exec, f, countof(f));
    for (iz i = 0; i<n && i<most; i++) {
        printf("      #%d %s %.*s at 0x%llx, %d locals\n", (i32)i,
               f[i].frame.funcidx<0 ? "host function" : "func",
               (i32)f[i].frame.name.len, f[i].frame.name.data,
               (u64)f[i].frame.offset, f[i].nlocals);
    }
}

static iz depth(GuestStatus s)
{
    return swashm_debugframes(s.exec, 0, 0);
}

// The name of the function in a frame is that.
static b32 inframe(GuestStatus s, iz i, char const *name)
{
    swashm_DebugFrame f[32];
    iz n = swashm_debugframes(s.exec, f, countof(f));
    return i<n && i<countof(f) && same(f[i].frame.name, name);
}

struct Usage {
    i64 priv;
    i64 ws;
    i64 reserved;
    i32 handles;
};

#if !_WIN32
static Usage usage()
{
    Usage u = {};
    #if __has_feature(thread_sanitizer)
    return u;                       // it's mostly the sanitizer's
    #endif
    #if __APPLE__
    task_vm_info_data_t    vm = {};
    mach_msg_type_number_t n  = TASK_VM_INFO_COUNT;
    task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &n);
    u.priv     = (i64)vm.phys_footprint;
    u.ws       = (i64)vm.resident_size;
    u.reserved = (i64)vm.virtual_size;
    #else
    long long size = 0, resident = 0, shared = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) {
        if (fscanf(f, "%lld %lld %lld", &size, &resident, &shared) == 3) {
            i64 page   = sysconf(_SC_PAGESIZE);
            u.priv     = (resident-shared) * page;
            u.ws       = resident * page;
            u.reserved = size * page;
        }
        fclose(f);
    }
    #endif
    DIR *d = opendir("/dev/fd");
    if (d) {
        for (; readdir(d); u.handles++) {}
        closedir(d);
    }
    return u;
}
#else
static Usage usage()
{
    MemCounters mc = {};
    u32         h  = 0;
    Usage       u  = {};
    mc.cb = sizeof(mc);
    K32GetProcessMemoryInfo((uz)-1, &mc, sizeof(mc));
    GetProcessHandleCount((uz)-1, &h);
    MemInfo mi = {};
    for (u8 *p = 0; VirtualQuery(p, &mi, sizeof(mi));
         p = (u8 *)mi.base+mi.size) {
        u.reserved += mi.state==0x10000 ? 0 : (i64)mi.size;
    }
    u.priv    = (i64)mc.priv;
    u.ws      = (i64)mc.ws;
    u.handles = (i32)h;
    return u;
}
#endif

static void show(char const *what, Usage u)
{
    printf("    %-10s private %lld KiB, working set %lld KiB, address space "
           "%lld MiB, handles %d\n", what, u.priv>>10, u.ws>>10,
           u.reserved>>20, u.handles);
}


// Tests

static void testrun(Con *c)
{
    Guest *g = open("hello.wasm");
    configure(reset(c), g, "3");
    check(run(c, g));
    GuestStatus s = settle(c, g, 0, 5000);
    check(s.state==GUEST_IDLE && s.why==END_EXIT && s.exitcode==3);
    check(strstr(c->out, "argv[2] = b c\nNAME = x\nfile: some text"));
    check(strstr(c->out, "to stderr\n"));
    check(runkill(&c->run, 1000) && gueststatus(g).state==GUEST_LOADED);

    // Exit 0 is a return from _start
    configure(reset(c), g, "0");
    check(run(c, g));
    s = settle(c, g, 0, 5000);
    check(s.state==GUEST_IDLE && s.why==END_RETURN && !s.exitcode);

    // A mount that isn't there
    runkill(&c->run, 1000);
    GuestConfig gc = config(reset(c), g);
    swashm_Str args[] = {str("x")};
    gc.args  = args;
    gc.nargs = 1;
    GuestMount bad[] = {{str("C:/no/such/directory"), str("/"), 0}};
    gc.mounts  = bad;
    gc.nmounts = 1;
    guestconfig(g, &gc);
    check(run(c, g));
    s = settle(c, g, 0, 5000);
    check(s.state==GUEST_IDLE && s.why==END_LINK);
    printf("    message: %.*s\n", (i32)s.message.len, s.message.data);
    guestclose(g);
}

static void testfault(Con *c)
{
    Guest *g = open("trap.wasm");
    configure(reset(c), g);
    c->stopon[SWASHM_EV_FAULT] = 1;
    check(run(c, g));
    GuestStatus s = settle(c, g, 0, 5000);
    check(s.state==GUEST_STOPPED && s.why==STOP_EVENT && s.event &&
          s.event->event==SWASHM_EV_FAULT &&
          s.event->trap==SWASHM_TRAP_DIVZERO);
    printstack(s, 5);
    check(inframe(s, 0, "divide") && inframe(s, 1, "main"));
    go(c, g, SWASHM_STEP_NONE);
    s = settle(c, g, 0, 5000);
    check(s.state==GUEST_IDLE && s.why==END_FAULT &&
          same(s.result.message, "integer divide by zero"));
    guestclose(g);

    g = open("thrower.wasm");
    configure(reset(c), g);
    c->stopon[SWASHM_EV_THROW] = 1;
    check(run(c, g));
    s = settle(c, g, 0, 5000);
    check(s.state==GUEST_STOPPED && s.event &&
          s.event->event==SWASHM_EV_THROW && !s.event->caught);
    printstack(s, 5);
    go(c, g, SWASHM_STEP_NONE);
    s = settle(c, g, 0, 5000);
    check(s.why==END_FAULT && s.result.status==SWASHM_EXCEPTION);
    guestclose(g);
}

static void testrestart(Con *c)
{
    char const *names[] = {"hello.wasm", "files.wasm", "thrower.wasm"};
    for (i32 k = 0; k < countof(names); k++) {
        printf("    %s, 100 runs of one load\n", names[k]);
        show("before", usage());
        Guest *g = open(names[k]);
        i32    bad = 0;
        double beg = msnow();
        Usage  one = {};
        for (i32 i = 0; i < 100; i++) {
            configure(reset(c), g, "3");
            bad += !run(c, g);
            GuestStatus s = settle(c, g, 0, 5000);
            bad += s.state != GUEST_IDLE;
            bad += !k && (s.exitcode!=3 || !strstr(c->out, "count = 1\n"));
            bad += k==1 && s.why!=END_RETURN;
            bad += !runkill(&c->run, 1000);
            if (i == 0) {
                one = usage();
                show("after 1", one);
            }
        }
        double end = msnow();
        Usage all = usage();
        show("after 100", all);
        printf("    %.2f ms a run\n", (end - beg)/100);
        check(!bad);
        check(all.priv-one.priv<(1<<20) && all.handles-one.handles<3 &&
              all.reserved-one.reserved<(1<<20));
        guestclose(g);
        show("closed", usage());
    }

    printf("    hello.wasm, 100 times loaded, run and closed\n");
    Usage  one = {};
    double beg = msnow();
    for (i32 i = 0; i < 100; i++) {
        Guest *g = open("hello.wasm");
        configure(reset(c), g, "3");
        run(c, g);
        settle(c, g, 0, 5000);
        guestclose(g);
        if (i == 0) {
            one = usage();
            show("after 1", one);
        }
    }
    double end = msnow();
    Usage all = usage();
    show("after 100", all);
    printf("    %.2f ms each\n", (end - beg)/100);
    check(all.priv-one.priv<(1<<20) && all.handles-one.handles<3);
}

// Start it, get it to where it's to be killed, and time that.
static void killone(Con *c, char const *name, char const *arg, i32 waits,
                    b32 read)
{
    Guest *g    = open(name);
    double most = 0;
    double sum  = 0;
    i32    bad  = 0;
    for (i32 i = 0; i < 20; i++) {
        configure(reset(c), g, arg);
        bad += !run(c, g);
        GuestStatus s = settle(c, g, waits, waits ? 20000 : 20+i, read);
        bad += s.state!=GUEST_RUNNING || s.waits!=waits;
        double beg = msnow();
        bad += !runkill(&c->run, 20000);
        double t = msnow() - beg;
        most = t>most ? t : most;
        sum += t;
        bad += gueststatus(g).state != GUEST_LOADED;
    }
    printf("    %-13s killed 20 times: %.3f ms on average, %.3f at most\n",
           name, sum/20, most);
    check(!bad);
    guestclose(g);
}

static void testkill(Con *c)
{
    killone(c, "loop.wasm",    0, 0, 1);
    killone(c, "clock.wasm",   0, 0, 1);
    killone(c, "sleeper.wasm", 0, WAIT_SLEEP, 1);
    killone(c, "echo.wasm",    0, WAIT_INPUT, 1);
    killone(c, "poller.wasm",  "3600000", WAIT_INPUT, 1);
    killone(c, "flood.wasm",   0, 0, 1);
    killone(c, "flood.wasm",   0, WAIT_OUTPUT, 0);
    killone(c, "fileio.wasm",  0, 0, 1);
    #if _WIN32                      // 4 GiB, more with a sanitizer's
    killone(c, "bulk.wasm",    0, 0, 1);
    #endif

    // As it's stopped: at a breakpoint, in a paused wait, in a stub
    Guest *g = open("echo.wasm");
    configure(reset(c), g);
    c->mark                    = "__original_main";     // main(void)
    c->stopon[SWASHM_EV_BREAK] = 1;
    check(run(c, g));
    GuestStatus s = settle(c, g, 0, 3000);
    check(c->marked && s.state==GUEST_STOPPED && s.why==STOP_EVENT &&
          c->dbg.halt==HALT_BREAK && inframe(s, 0, c->mark));
    double beg = msnow();
    check(runkill(&c->run, 1000));
    printf("    at a breakpoint: %.3f ms\n", msnow()-beg);

    configure(reset(c), g);
    check(run(c, g));
    settle(c, g, WAIT_INPUT, 3000);
    guestpause(g);
    s = settle(c, g, 0, 3000);
    check(s.state==GUEST_STOPPED && s.why==STOP_WAIT);
    beg = msnow();
    check(runkill(&c->run, 1000));
    printf("    paused in a wait for input: %.3f ms\n", msnow()-beg);
    guestclose(g);

    g = open("free32.wasm");
    configure(reset(c), g);
    swashm_Val five = vi32(5);
    check(call(c, g, exportof(g, "useask"), &five, 1));
    s = settle(c, g, 0, 3000);
    check(s.state==GUEST_STOPPED && s.why==STOP_IMPORT);
    beg = msnow();
    check(runkill(&c->run, 1000));
    printf("    stopped in a stub: %.3f ms\n", msnow()-beg);
    guestclose(g);
}

static void testpause(Con *c)
{
    // Over and over in a loop
    Guest *g = open("loop.wasm");
    configure(reset(c), g);
    check(run(c, g));
    double sum = 0, most = 0;
    i32    bad = 0;
    for (i32 i = 0; i < 100; i++) {
        settle(c, g, 0, i%3);
        double beg = msnow();
        guestpause(g);
        GuestStatus s = settle(c, g, 0, 3000);
        double t = msnow() - beg;
        most = t>most ? t : most;
        sum += t;
        bad += s.state!=GUEST_STOPPED || s.why!=STOP_EVENT ||
               c->dbg.halt!=HALT_PAUSE ||
               !(inframe(s, 0, "__original_main") || inframe(s, 0, "_start"));
        go(c, g, SWASHM_STEP_NONE);
    }
    printf("    loop.wasm paused 100 times: %.3f ms on average, %.3f at most\n",
           sum/100, most);
    check(!bad);
    guestclose(g);

    // As breakpoints are hit that the engine declines (a false condition)
    g = open("clock.wasm");
    configure(reset(c), g);
    c->mark = "__clock_gettime";
    check(run(c, g));
    GuestStatus s = {};
    for (i32 i = 0; i < 100; i++) {     // until it had the time for some
        settle(c, g, 0, 30);
        guestpause(g);
        s = settle(c, g, 0, 3000);
        if (s.state!=GUEST_STOPPED || c->events[SWASHM_EV_BREAK]>10) {
            break;
        }
        go(c, g, SWASHM_STEP_NONE);
    }
    printf("    %d breakpoints declined\n", c->events[SWASHM_EV_BREAK]);
    check(c->events[SWASHM_EV_BREAK]>10 && s.state==GUEST_STOPPED);
    guestclose(g);

    // Waiting for input: a stop with a stack to look at, then the input
    g = open("echo.wasm");
    configure(reset(c), g);
    check(run(c, g));
    s = settle(c, g, WAIT_INPUT, 3000);
    check(s.waits==WAIT_INPUT && !strcmp(c->out, "name? "));
    guestpause(g);
    s = settle(c, g, 0, 3000);
    check(s.state==GUEST_STOPPED && s.why==STOP_WAIT && !s.event);
    printstack(s, 9);
    check(depth(s)>4 && inframe(s, depth(s)-2, "__original_main"));
    go(c, g, SWASHM_STEP_NONE);
    s = settle(c, g, WAIT_INPUT, 3000);
    check(s.state==GUEST_RUNNING && s.waits==WAIT_INPUT);
    check(guestwrite(g, str("bob\n"), 0));
    settle(c, g, 0, 50);
    s = settle(c, g, WAIT_INPUT, 3000);
    check(!strcmp(c->out, "name? 1: hello, bob\n"));
    check(guestwrite(g, str("ann\n"), 1));      // and the end
    s = settle(c, g, 0, 3000);
    check(s.why==END_EXIT && s.exitcode==2 && strstr(c->out, "2: hello, ann"));
    guestclose(g);

    // In a sleep, which ends when it would have, or at once if that's past
    i32 forms[][2] = {{400, 1000}, {1000, 500}};
    for (i32 i = 0; i < 2; i++) {
        g = open("sleeper.wasm");
        configure(reset(c), g, forms[i][1]==1000 ? "1000" : "500");
        double beg = msnow();
        check(run(c, g));
        settle(c, g, WAIT_SLEEP, 3000);
        settle(c, g, 0, 200);
        guestpause(g);
        s = settle(c, g, 0, 3000);
        check(s.state==GUEST_STOPPED && s.why==STOP_WAIT);
        nap(forms[i][0]);
        go(c, g, SWASHM_STEP_NONE);
        s = settle(c, g, 0, 3000);
        double took = msnow() - beg;
        printf("    sleep of %d ms, stopped at 200 for %d: %s", forms[i][1],
               forms[i][0], c->out);
        check(s.why == END_RETURN);
        check(i ? took>1195 && took<1450 : took>995 && took<1350);  // else 1500, 1400
        guestclose(g);
    }

    // poll(2) on input with a timeout
    g = open("poller.wasm");
    configure(reset(c), g, "300");
    check(run(c, g));
    settle(c, g, WAIT_INPUT, 3000);
    settle(c, g, 0, 400);           // one times out
    check(guestwrite(g, str("hey"), 0));
    settle(c, g, 0, 50);
    check(guestwrite(g, str(""), 1));
    s = settle(c, g, 0, 3000);
    printf("%s", c->out);
    check(!strcmp(c->out, "poll 0, revents 0, read -1\n"
                          "poll 1, revents 1, read 3\n"
                          "poll 1, revents 1, read 0\n"));
    guestclose(g);
}

static void teststep(Con *c)
{
    // Over the instructions of main, until one waits for input
    Guest *g = open("echo.wasm");
    configure(reset(c), g);
    c->mark                    = "__original_main";     // main(void)
    c->stopon[SWASHM_EV_BREAK] = 1;
    c->stopon[SWASHM_EV_STEP]  = 1;
    check(run(c, g));
    GuestStatus s  = settle(c, g, 0, 3000);
    iz          at = depth(s);
    i32         n  = 0;
    for (; n<1000 && s.state==GUEST_STOPPED && inframe(s, 0, c->mark); n++) {
        go(c, g, SWASHM_STEP_OVER);
        s = settle(c, g, WAIT_INPUT, 3000);
    }
    printf("    %d steps over instructions to the wait\n", n);
    check(s.state==GUEST_RUNNING && s.waits==WAIT_INPUT);
    guestwrite(g, str("bob\n"), 0);
    s = settle(c, g, 0, 3000);
    check(s.state==GUEST_STOPPED && s.event && inframe(s, 0, c->mark) &&
          c->dbg.halt==HALT_STEP && depth(s)==at);

    guestclose(g);

    // A pause as it's in fd_read, or about to be, then a step from there. A
    // pause that comes before it waits is left pending (gueststale), and
    // mustn't change where the step ends. Every third site is a statement's.
    // How often each happens is chance, so it goes on until it has seen enough.
    i32 steps[] = {SWASHM_STEP_INTO, SWASHM_STEP_OVER, SWASHM_STEP_OUT};
    iz  wheres[12] = {};
    for (i32 k = 0; k < 12; k++) {
        i32 how    = steps[k%3];
        i32 want   = k/3%2 ? SWASHM_MARK_STMT : 0;
        guestrace  = k >= 6;        // always, not by chance
        i32 bad    = 0, waited = 0, inwasm = 0, stale = gueststale;
        iz  where  = k<6 ? 0 : wheres[k-6];     // the same as unforced
        g = open("echo.wasm");
        configure(reset(c), g);
        c->stmts                  = want;
        c->stopon[SWASHM_EV_STEP] = 1;
        check(run(c, g));
        settle(c, g, WAIT_INPUT, 3000);
        b32 enough = 0;
        for (i32 i = 0; i<300 || (i<6000 && !enough); i++) {
            if (gueststatus(g).waits) {
                guestwrite(g, str("x\n"), 0);
            }
            go(c, g, SWASHM_STEP_NONE);
            for (double t = msnow()+i%300*.001; msnow() < t;) {}
            guestpause(g);
            s = settle(c, g, 0, 3000);
            inwasm += s.why == STOP_EVENT;
            if (s.why==STOP_WAIT && inframe(s, 1, "__wasi_fd_read")) {
                go(c, g, how, want);
                guestwrite(g, str("x\n"), 0);
                s = settle(c, g, 0, 3000);
                swashm_DebugFrame f = {};
                if (s.state==GUEST_STOPPED && s.event &&
                    c->dbg.halt==HALT_STEP) {
                    swashm_debugframes(s.exec, &f, 1);
                }
                where = where ? where : (iz)f.frame.offset;
                bad  += !f.frame.instance || f.frame.offset!=where;
                waited++;
                if (waited == 1) {
                    printf("      ends in %.*s at 0x%llx\n",
                           (i32)f.frame.name.len, f.frame.name.data,
                           (u64)f.frame.offset);
                }
            }
            enough = waited>3 && inwasm>3 && (k<9 || gueststale-stale>100/SLOW);
        }
        printf("    step %d, want %d: %d in fd_read (%d stale), %d in Wasm, "
               "%d wrong\n", how, want, waited, gueststale-stale, inwasm, bad);
        wheres[k] = where;
        check(enough && !bad);
        guestclose(g);
    }
    guestrace = 0;
}

static void call1(Con *, Guest *, char const *, swashm_Val *, i32);

// Change a variable at a breakpoint, and time steps.
static void testwrite(Con *c)
{
    Guest *g = open("free32.wasm");
    configure(reset(c), g, 0, STUB_ZERO);
    swashm_Val a = vi32(123456789);
    call1(c, g, "count", &a, 1);
    GuestStatus s = gueststatus(g);
    check(s.results[0].as.i32==123456789 && s.writable);
    runkill(&c->run, 1000);
    c->mark                    = "count";
    c->stopon[SWASHM_EV_BREAK] = 1;
    c->stopon[SWASHM_EV_STEP]  = 1;
    check(call(c, g, exportof(g, "count"), &a, 1));
    settle(c, g, 0, 3000);
    go(c, g, SWASHM_STEP_NONE);
    settle(c, g, 0, 3000);
    a = vi32(1);
    check(call(c, g, exportof(g, "count"), &a, 1));
    s = settle(c, g, 0, 3000);
    check(s.state==GUEST_STOPPED && s.why==STOP_EVENT && s.writable &&
          c->dbg.halt==HALT_BREAK && inframe(s, 0, "count"));
    swashm_Str m = swashm_membytes(swashm_memoryof(s.instance, 0));
    i32 found = 0;
    for (iz i = 0; i+4 <= m.len; i += 4) {
        i32 v = 0, now = 1000;
        memcpy(&v, m.data+i, 4);
        if (v == 123456789) {
            memcpy(m.data+i, &now, 4);
            found++;
        }
    }
    go(c, g, SWASHM_STEP_NONE);
    s = settle(c, g, 0, 3000);
    check(found && s.why==END_RETURN && s.results[0].as.i32==1001);

    // Steps, each a round trip between the threads
    runkill(&c->run, 1000);
    configure(reset(c), g, 0, STUB_ZERO);
    c->mark                    = "spin";
    c->stopon[SWASHM_EV_BREAK] = 1;
    c->stopon[SWASHM_EV_STEP]  = 1;
    check(call(c, g, exportof(g, "spin"), 0, 0));
    s = settle(c, g, 0, 3000);
    double beg = msnow();
    i32    bad = 0;
    for (i32 i = 0; i < 20000; i++) {
        go(c, g, SWASHM_STEP_INTO);
        s = settle(c, g, 0, 3000);
        bad += s.state!=GUEST_STOPPED || !s.event ||
               c->dbg.halt!=HALT_STEP;
    }
    printf("    %.1f us a step\n", (msnow()-beg)/20);
    check(!bad);
    guestclose(g);
}

static void call1(Con *c, Guest *g, char const *name, swashm_Val *args, i32 n)
{
    check(call(c, g, exportof(g, name), args, n));
    settle(c, g, 0, 5000);
}

// Take what there is of talk's lines, by so many reads at most. Each is to be
// there once, and in order.
static void takelines(Guest *g, Con *c, i32 most)
{
    static u8 buf[1000];
    i32       stream = 0;
    for (iz n; most-- && (n = guestread(g, buf, sizeof(buf), &stream));) {
        for (iz i = 0; i < n; i++) {
            if (!c->line[c->linelen]) {
                snprintf(c->line, sizeof(c->line), "line %d\n", ++c->lines);
                c->linelen = 0;
            }
            c->bad += buf[i] != c->line[c->linelen++];
        }
    }
}

// Until it waits for input or for room, and nobody reads.
static GuestStatus filled(Con *c, Guest *g)
{
    GuestStatus s   = {};
    double      end = msnow() + 120000; // to format it all takes a while, too
    do {
        s = settle(c, g, WAIT_OUTPUT, 10, 0);
    } while (s.state==GUEST_RUNNING && !s.waits && msnow()<end);
    return s;
}

static void teststreams(Con *c)
{
    // A file is its input, from the start of it each time
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/mnt/input.txt", dir);
    Guest      *g  = open("echo.wasm");
    GuestStatus s  = {};
    GuestConfig gc = config(reset(c), g);
    gc.input = str(path);
    guestconfig(g, &gc);
    for (i32 i = 0; i < 2; i++) {
        c->outlen = 0;
        check(run(c, g));
        s = settle(c, g, 0, 5000);
        check(s.why==END_EXIT && s.exitcode==1);
        check(!strcmp(c->out, "name? 1: hello, some text in a file\nend of input after 1\n"));
        runkill(&c->run, 1000);
    }
    gc.input = str("no/such/file");
    guestconfig(g, &gc);
    check(run(c, g));
    s = settle(c, g, 0, 5000);
    check(s.why==END_LINK && same(s.message, "cannot read no/such/file"));
    guestclose(g);

    // Long writes, each paused amid it, as nobody takes what it writes
    g = open("talk.wasm");
    configure(reset(c), g);
    check(run(c, g));
    settle(c, g, WAIT_INPUT, 3000);
    check(guestwrite(g, str("m 200000\n"), 0));
    i32 stops = 0;
    for (;;) {
        s = filled(c, g);
        if (s.waits != WAIT_OUTPUT) {
            break;
        }
        guestpause(g);
        s = settle(c, g, 0, 3000, 0);
        if (s.state==GUEST_STOPPED && s.event && s.event->event==SWASHM_EV_PAUSE) {
            go(c, g, SWASHM_STEP_NONE);     // the last read had let it finish its write
            continue;
        } else if (s.state!=GUEST_STOPPED || s.why!=STOP_WAIT) {
            break;
        }
        stops++;
        takelines(g, c, stops%3 ? stops%40 : 0);
        go(c, g, SWASHM_STEP_NONE);
        takelines(g, c, stops%2);
    }
    takelines(g, c, 1<<20);
    printf("    %d stops amid writes, %d lines\n", stops, c->lines);
    check(stops>50 && c->lines==200001 && c->bad==3);   // the last is "done\n"
    check(s.waits == WAIT_INPUT);

    // One of more than there is room for, to an owner that looks only when
    // it's told to
    double beg = msnow();
    c->outtotal = 0;
    check(guestwrite(g, str("b 16384\n"), 0));
    while (c->outtotal<1<<24 && waitfor(c->changed, 5000)) {
        drain(c, g);
    }
    printf("    16 MiB by one write: %.0f ms\n", msnow()-beg);
    check(c->outtotal == 1<<24);

    // The owner's wait is over as the guest's begins, or its run ends, not
    // after 5 seconds
    beg = msnow();
    guestwait(g, 5000);
    check(msnow()-beg < 4000);
    check(guestwrite(g, str("q\n"), 0));
    nap(1);
    guestwait(g, 5000);
    s = settle(c, g, 0, 1000);
    check(s.why==END_EXIT && msnow()-beg<4000);
    guestwait(g, 5000);
    check(msnow()-beg < 4000);
    guestclose(g);
    g = open("loop.wasm");
    configure(reset(c), g);
    check(run(c, g));
    beg = msnow();
    guestwait(g, 100);
    double took = msnow() - beg;
    check(took>95 && took<1000 && gueststatus(g).state==GUEST_RUNNING);
    guestclose(g);
}

static void testexports(Con *c)
{
    char const *names[] = {"free32.wasm", "free64.wasm"};
    for (i32 k = 0; k < 2; k++) {
        printf("    %s\n", names[k]);
        Guest *g = open(names[k]);
        GuestConfig gc = config(reset(c), g);
        gc.stubs = STUB_ZERO;
        gc.pages = 1<<17;           // 8 GiB, for the 64-bit one
        guestconfig(g, &gc);
        check(guestentry(g) < 0);

        swashm_Val a[4] = {vi32(2), vi32(-5)};
        call1(c, g, "addi32", a, 2);
        GuestStatus s = gueststatus(g);
        check(s.why==END_RETURN && s.nresults==1 && s.results[0].as.i32==-3);

        a[0] = vi64((i64)1<<40), a[1] = vi64(1);
        call1(c, g, "addi64", a, 2);
        check(gueststatus(g).results[0].as.i64 == ((i64)1<<40)+1);

        a[0] = vf32(1.5f), a[1] = vf32(2);
        call1(c, g, "mulf32", a, 2);
        check(f64of(gueststatus(g).results[0]) == 3);

        a[0] = vf64(1), a[1] = vf64(8);
        call1(c, g, "divf64", a, 2);
        check(f64of(gueststatus(g).results[0]) == 0.125);

        a[0] = vi32(1), a[1] = vi64(2), a[2] = vf32(.5f), a[3] = vf64(.25);
        call1(c, g, "mixed", a, 4);
        check(f64of(gueststatus(g).results[0]) == 3.75);

        // State is kept between calls, and through a trap
        a[0] = vi32(1);
        call1(c, g, "count", a, 1);
        call1(c, g, "count", a, 1);
        check(gueststatus(g).results[0].as.i32 == 2);
        a[0] = vi32(0);
        call1(c, g, "fail", a, 1);
        s = gueststatus(g);
        check(s.why==END_FAULT && s.result.trap==SWASHM_TRAP_DIVZERO);
        a[0] = vi32(5);
        call1(c, g, "count", a, 1);
        check(gueststatus(g).results[0].as.i32 == 7);

        call1(c, g, "sizeofptr", 0, 0);
        check(gueststatus(g).results[0].as.i32 == (k ? 8 : 4));

        // Wrong arguments, and no such thing as a call at once
        check(!call(c, g, exportof(g, "count"), 0, 0));
        a[0] = vi64(1);
        check(call(c, g, exportof(g, "count"), a, 1));
        s = settle(c, g, 0, 5000);
        check(s.why==END_FAULT && s.result.status==SWASHM_BADCALL);

        check(call(c, g, exportof(g, "spin"), 0, 0));
        check(!call(c, g, exportof(g, "spin"), 0, 0));
        guestpause(g);
        s = settle(c, g, 0, 3000);
        check(s.state==GUEST_STOPPED && inframe(s, 0, "spin"));

        // Memory past 4 GiB, for those with addresses for it
        check(runkill(&c->run, 1000));
        a[0] = vi64(k ? 70000 : 60000);
        call1(c, g, "poke", a, 1);
        s = gueststatus(g);
        printf("    wrote and read back at 0x%llx, memory of %lld MiB\n",
               (u64)s.results[0].as.i64, (i64)swashm_membytes(
               swashm_export(s.instance, str("memory")).as.memory).len>>20);
        check(k ? s.results[0].as.i64>(i64)1<<32 : s.results[0].as.i64>0);
        guestclose(g);
    }

    printf("    simd.wasm\n");
    Guest *g = open("simd.wasm");
    configure(reset(c), g);
    swashm_Val v[2] = {{SWASHM_V128, {}}, {SWASHM_V128, {}}};
    i32 x[4] = {1, 2, 3, 4}, y[4] = {10, 20, 30, 40}, z[4] = {};
    memcpy(&v[0].as.v128, x, 16);
    memcpy(&v[1].as.v128, y, 16);
    call1(c, g, "addv", v, 2);
    memcpy(z, &gueststatus(g).results[0].as.v128, 16);
    check(z[0]==11 && z[1]==22 && z[2]==33 && z[3]==44);
    guestclose(g);

    printf("    reactor.wasm\n");
    g = open("reactor.wasm");
    configure(reset(c), g);
    check(guestentry(g) < 0);
    v[0] = vi32(5);
    call1(c, g, "check", v, 1);
    check(gueststatus(g).results[0].as.i32 == 7);
    call1(c, g, "say", v, 1);
    call1(c, g, "say", v, 1);
    check(gueststatus(g).results[0].as.i32 == 2);
    check(!strcmp(c->out, "say(5), call 1\nsay(5), call 2\n"));

    // An exit is one call's end, not the next one's as well
    for (i32 i = 0; i < 2; i++) {
        v[0] = vi32(7);
        call1(c, g, "leave", v, 1);
        GuestStatus s = gueststatus(g);
        check(s.why==END_EXIT && s.exitcode==7);
        check(c->events[SWASHM_EV_FAULT] == i);
        v[0] = vi32(0);
        call1(c, g, "leave", v, 1);
        s = gueststatus(g);
        check(s.why==END_FAULT && c->events[SWASHM_EV_FAULT]==i+1);
    }
    guestclose(g);
}

static void testimports(Con *c)
{
    // Stubs: stop at each call, give zeros, or trap
    Guest *g = open("free32.wasm");
    configure(reset(c), g, 0, STUB_STOP);
    swashm_Val five = vi32(5);
    check(call(c, g, exportof(g, "useask"), &five, 1));
    for (i32 i = 0; i < 2; i++) {
        GuestStatus s = settle(c, g, 0, 3000);
        swashm_Port p = swashm_importinfo(guestmodule(g), s.import);
        check(s.state==GUEST_STOPPED && s.why==STOP_IMPORT);
        printf("    stopped at a call of %.*s.%.*s\n", (i32)p.module.len,
               p.module.data, (i32)p.name.len, p.name.data);
        printstack(s, 3);
        check(same(p.name, i ? "ask" : "note") && inframe(s, 1, "useask"));
        go(c, g, SWASHM_STEP_NONE);
    }
    GuestStatus s = settle(c, g, 0, 3000);
    check(s.why==END_RETURN && s.results[0].as.i32==5);

    guestclose(g);

    // An imported memory and table
    g = open("imports.wasm");
    configure(reset(c), g);
    call1(c, g, "count", &five, 1);
    call1(c, g, "count", &five, 1);
    s = gueststatus(g);
    check(s.why==END_RETURN && s.results[0].as.i32==10);
    guestclose(g);

    printf("    a shared memory\n");
    g = open("shared.wasm");
    check(!g);

    // Globals, a table, a tag, references, a start function
    g = open("refs.wasm");
    configure(reset(c), g, 0, STUB_ZERO);
    call1(c, g, "startran", 0, 0);
    check(gueststatus(g).results[0].as.i32 == 41);
    swashm_Val r = vref(SWASHM_EXTERNREF, 0);
    call1(c, g, "isnull", &r, 1);
    check(gueststatus(g).results[0].as.i32 == 1);
    r = vref(SWASHM_EXTERNREF, swashm_externref(1234));
    call1(c, g, "isnull", &r, 1);
    check(gueststatus(g).results[0].as.i32 == 0);
    call1(c, g, "same", &r, 1);
    check(swashm_externpayload(gueststatus(g).results[0].as.ref) == 1234);
    call1(c, g, "stubref", 0, 0);
    check(gueststatus(g).results[0].as.i32 == 1);
    swashm_Val two[2] = {vi32(3), vi64(4)};
    call1(c, g, "swap", two, 2);
    s = gueststatus(g);
    check(s.nresults==2 && s.results[0].as.i64==4 && s.results[1].as.i32==3);
    call1(c, g, "null", 0, 0);
    s = gueststatus(g);
    check(s.results[0].type==SWASHM_FUNCREF && !s.results[0].as.func);
    call1(c, g, "throws", 0, 0);
    s = gueststatus(g);
    check(s.why==END_FAULT && s.result.status==SWASHM_EXCEPTION);

    // A breakpoint at the first instruction of the start function
    runkill(&c->run, 1000);
    configure(reset(c), g, 0, STUB_ZERO);
    c->mark                    = "init";
    c->stopon[SWASHM_EV_BREAK] = 1;
    check(call(c, g, exportof(g, "startran"), 0, 0));
    s = settle(c, g, 0, 3000);
    check(c->marked && s.state==GUEST_STOPPED && inframe(s, 0, "init") &&
          c->dbg.inst &&
          swashm_globalget(swashm_globalof(c->dbg.inst, 2)).as.i32==0);
    go(c, g, SWASHM_STEP_NONE);
    s = settle(c, g, 0, 3000);
    check(s.why==END_RETURN && s.results[0].as.i32==41);
    guestclose(g);
}

// A file "input.txt" that holds up whoever opens it, until it's let go, as
// one of a slow network's or cloud's would be.
#if _WIN32
struct Block {
    void      *h;
    Overlapped o;
};

static char const *hold(Block *b)   // gives its folder
{
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/mnt/input.txt", dir);
    // FSCTL_REQUEST_OPLOCK_LEVEL_1, exclusive, never acknowledged
    b->h       = CreateFileA(path, 0x80000000, 7, 0, 3, 0x40000000, 0);
    b->o.event = CreateEventA(0, 1, 0, 0);
    u32 got = 0;
    b32 r   = DeviceIoControl(b->h, 0x90000, 0, 0, 0, 0, &got, &b->o);
    u32 err = GetLastError();
    check(!r && err==997);          // pending: it's granted
    return "mnt";
}

static void letgo(Block *b)
{
    if (b->h) {
        CloseHandle(b->h);
        CloseHandle(b->o.event);
    }
    *b = {};
}
#else
struct Block {
    char path[1<<10];
};

static char const *hold(Block *b)   // a pipe, by name, that nobody writes to
{
    snprintf(b->path, sizeof(b->path), "%s/pipe", dir);
    mkdir(b->path, 0777);
    snprintf(b->path, sizeof(b->path), "%s/pipe/input.txt", dir);
    unlink(b->path);
    check(!mkfifo(b->path, 0666));
    return "pipe";
}

static void letgo(Block *b)
{
    if (b->path[0]) {
        i32 fd = ::open(b->path, O_WRONLY|O_NONBLOCK);
        if (fd >= 0) {              // it's being opened, or has been
            char text[] = "some text in a file\n";
            check(write(fd, text, sizeof(text)-1) == sizeof(text)-1);
            close(fd);
        }
        unlink(b->path);
    }
    *b = {};
}
#endif

static void testblocked(Con *c)
{
    for (i32 how = 0; how < 2; how++) {
        Block       b     = {};
        char const *mount = hold(&b);
        Guest *g = open("hello.wasm");
        configure(reset(c), g, "3", 0, mount);
        check(run(c, g));
        GuestStatus s = settle(c, g, 0, 300);
        check(s.state==GUEST_RUNNING && !s.waits);
        if (how == 0) {
            double beg = msnow();
            b32    ok  = runkill(&c->run, 2000);
            printf("    blocked as it opens a file: killed %d, %.3f ms\n", ok,
                   msnow()-beg);
            check(ok);
        } else {
            // A pause waits for the system call to end, whatever it returns
            guestpause(g);
            s = settle(c, g, 0, 300);
            check(s.state == GUEST_RUNNING);
            letgo(&b);
            s = settle(c, g, 0, 3000);
            check(s.state==GUEST_STOPPED && s.why==STOP_EVENT);
            go(c, g, SWASHM_STEP_NONE);
            s = settle(c, g, 0, 3000);
            check(s.why==END_EXIT && strstr(c->out, "file: some text"));
        }
        letgo(&b);
        guestclose(g);
    }
}

// A guest that can't be killed in time, given up: its thread frees it.
static void testorphan(Con *c)
{
    Usage before = usage();
    show("before", before);
    Guest *g = open("bulk.wasm");
    configure(reset(c), g);
    check(run(c, g));
    settle(c, g, 0, 200);           // in a fill of 4 GiB
    double beg = msnow();
    b32    ok  = runkill(&c->run, 0);
    printf("    killed at once: %d, %.3f ms\n", ok, msnow()-beg);
    check(!ok);
    guestclose(g, 0);
    printf("    closed: %.3f ms\n", msnow()-beg);
    show("closed", usage());

    // Another runs meanwhile
    g = open("hello.wasm");
    configure(reset(c), g, "3");
    check(run(c, g));
    GuestStatus s = settle(c, g, 0, 5000);
    check(s.why==END_EXIT && s.exitcode==3);
    guestclose(g);
    Usage after = usage();
    for (i32 i = 0; i<100 && after.priv-before.priv>=(4<<20); i++) {
        nap(100);
        after = usage();
    }
    printf("    %.1f s after:\n", (msnow()-beg)/1000);
    show("later", after);
    check(after.priv-before.priv<(4<<20) && after.handles<=before.handles+2);
}

// The owner paused it, and nothing else stopped it at that moment.
static b32 paused(Con *c, GuestStatus s)
{
    return s.state==GUEST_STOPPED && c->dbg.halt==HALT_PAUSE;
}

struct At {
    iz offset;
    iz depth;
};

struct Trip {
    char const *from;               // a breakpoint, to begin at
    i32         how;
    i32         want;
    i32         n;                  // two's argument
};

enum { DECLINED = 1, PAUSES = 2 };  // what is in the way

// Where steps stop, from the start of a function to the end of the call.
static i32 trace(Con *c, Guest *g, Trip t, i32 way, At *r, i32 cap, i32 *npauses)
{
    static DbgPoint points[2][1<<12];
    iz              npoints[2] = {};
    configure(reset(c), g, 0, STUB_ZERO);
    c->mark                    = t.from;
    c->stmts                   = t.want;
    c->stopon[SWASHM_EV_BREAK] = 1;
    c->stopon[SWASHM_EV_STEP]  = 1;
    swashm_Val v = vi32(t.n<100 ? t.n : t.n/SLOW);
    call(c, g, exportof(g, "two"), &v, 1);
    GuestStatus s = settle(c, g, 0, 3000);

    // Breakpoints everywhere, or none, that onevent declines
    swashm_Module *m    = guestmodule(g);
    iz             rare = startof(g, "rare");
    c->stopon[SWASHM_EV_BREAK] = 0;
    for (iz at = 0; (at = swashm_debugsite(m, at)) >= 0; at++) {
        for (i32 k = 0; k < 2; k++) {
            if (!!(way&DECLINED) ^ (k && at==rare)) {
                assert(npoints[k] < countof(points[k]));
                points[k][npoints[k]++].at = at;
            }
        }
    }
    dbgpoints(&c->dbg, {points[0], npoints[0], npoints[0]});

    u64 rng  = 1;
    i32 len  = 0;
    while (len<cap && s.state==GUEST_STOPPED) {
        go(c, g, t.how, t.want);
        for (i32 i = 0; way&PAUSES && i<200; i++) {
            double end = msnow() + rnd(&rng, 100)*.001;
            for (; msnow() < end;) {}
            guestpause(g);
            s = settle(c, g, 0, 100000);
            if (!paused(c, s)) {
                break;
            }
            i32 k = ++*npauses % 2;
            dbgpoints(&c->dbg, {points[k], npoints[k], npoints[k]});
            go(c, g, GUEST_GOON);
        }
        s = settle(c, g, 0, 100000);
        if (s.state == GUEST_STOPPED) {
            swashm_DebugFrame f = {};
            swashm_debugframes(s.exec, &f, 1);
            b32 step = s.event && c->dbg.halt==HALT_STEP;
            r[len++] = {step ? (iz)f.frame.offset : -1, depth(s)};
        }
    }
    runkill(&c->run, 3000);
    return len;
}

// Breakpoints that are declined, for their condition say, and pauses that
// are only to set marks, don't change where a step ends.
static void testway(Con *c)
{
    static At ref[1<<12];
    static At got[1<<12];
    Trip trips[] = {
        {"two",  SWASHM_STEP_INTO, 0,                30},
        {"two",  SWASHM_STEP_INTO, SWASHM_MARK_STMT, 30},
        {"two",  SWASHM_STEP_OVER, 0,                20000},
        {"two",  SWASHM_STEP_OVER, SWASHM_MARK_STMT, 20000},
        {"leaf", SWASHM_STEP_OUT,  0,                20000},
        {"leaf", SWASHM_STEP_OUT,  SWASHM_MARK_STMT, 20000},
    };
    char const *ways[] = {"", "declined breakpoints", "pauses", "both"};
    Guest *g = open("nest.wasm");
    for (iz i = 0; i < countof(trips); i++) {
        i32 npauses = 0;
        i32 len     = trace(c, g, trips[i], 0, ref, countof(ref), &npauses);
        printf("    from %s, step %d, want %d: %d steps\n", trips[i].from,
               trips[i].how, trips[i].want, len);
        check(len>1 && ref[0].offset>0);
        for (i32 way = 1; way < 4; way++) {
            // A pause may come too late, so go again until there were enough
            b32 many  = way&PAUSES && trips[i].how!=SWASHM_STEP_INTO;  // too short for any
            b32 same  = 1;
            i32 tries = 0;
            i32 n     = 0;
            i32 good  = 0;
            npauses   = 0;
            for (; same && tries<(many ? 100 : 1) && npauses<=20/SLOW; tries++) {
                n = trace(c, g, trips[i], way, got, countof(got), &npauses);
                for (good = 0; good<len && good<n; good++) {
                    if (got[good].offset!=ref[good].offset ||
                        got[good].depth !=ref[good].depth) {
                        break;
                    }
                }
                same = n==len && good==len;
            }
            printf("      %s: %d steps, %d right, %d pauses, %d tries\n", ways[way], n,
                   good, npauses, tries);
            check(same);
            check(!many || npauses>20/SLOW);
        }
    }

    // Set as it runs, a breakpoint is hit
    configure(reset(c), g, 0, STUB_ZERO);
    c->stopon[SWASHM_EV_BREAK] = 1;
    swashm_Val v    = vi32(1<<30);
    iz         leaf = startof(g, "leaf");
    i32        bad  = 0;
    double     ms   = 0;
    check(call(c, g, exportof(g, "two"), &v, 1));
    for (i32 i = 0; i < 100; i++) {
        double   beg = msnow();
        DbgPoint p   = {};
        p.at = leaf;
        runpoints(&c->run, {&p, 1, 1});
        for (; c->run.edited; runlook(&c->run)) {
            waitfor(c->changed, 3000);
        }
        ms += msnow() - beg;
        GuestStatus s = settle(c, g, 0, 3000);
        bad += s.state!=GUEST_STOPPED || !s.event ||
               c->dbg.halt!=HALT_BREAK || !inframe(s, 0, "leaf");
        runpoints(&c->run, {});
        go(c, g, SWASHM_STEP_NONE);
    }
    printf("    set a breakpoint as it ran 100 times: %.3f ms each\n", ms/100);
    check(!bad);
    guestclose(g);

    // The same as it waits, a step over the wait under way
    iz ends[2] = {};
    for (i32 k = 0; k < 2; k++) {
        g = open("echo.wasm");
        configure(reset(c), g);
        c->mark                    = "__original_main";
        c->stopon[SWASHM_EV_BREAK] = 1;
        c->stopon[SWASHM_EV_STEP]  = 1;
        check(run(c, g));
        GuestStatus s = settle(c, g, 0, 3000);
        for (i32 i = 0; i<1000 && s.state==GUEST_STOPPED; i++) {
            go(c, g, SWASHM_STEP_OVER);
            s = settle(c, g, WAIT_INPUT, 3000);
        }
        for (i32 i = 0; i < k*50; i++) {
            guestpause(g);
            s = settle(c, g, 0, 3000);
            check(s.why == STOP_WAIT);
            go(c, g, GUEST_GOON);
            settle(c, g, WAIT_INPUT, 3000);
        }
        guestwrite(g, str("bob\n"), 0);
        s = settle(c, g, 0, 3000);
        swashm_DebugFrame f = {};
        if (s.state==GUEST_STOPPED && inframe(s, 0, "__original_main")) {
            swashm_debugframes(s.exec, &f, 1);
        }
        ends[k] = (iz)f.frame.offset;
        guestclose(g);
    }
    check(ends[0] && ends[0]==ends[1]);
}

static void putleb(Buf *b, u64 v)
{
    for (; v >= 128; v >>= 7) {
        putbyte(b, (u8)(v | 128));
    }
    putbyte(b, (u8)v);
}

static void putsection(Buf *b, u8 id, Buf *body)
{
    putbyte(b, id);
    putleb(b, (u64)body->len);
    print(b, finish(body));
}

// A module that exports f, which does nothing, with so many imports whose
// names take so many bytes: of functions, or of tables of (ref func), which
// nothing can stand in for.
static Guest *openimports(i32 n, iz namelen, b32 funcs)
{
    Arena a = newarena(work);
    Buf   m = {&a};
    print(&m, Str{(u8 *)"\0asm\1\0\0", 8});
    Buf types = {&a};
    print(&types, Str{(u8 *)"\1\x60\0", 4});
    putsection(&m, 1, &types);
    Buf imports = {&a, n*(namelen + 16)};
    putleb(&imports, (u64)n);
    for (i32 i = 0; i < n; i++) {
        print(&imports, "\1m");
        putleb(&imports, (u64)namelen);
        for (iz k = 0; k < namelen; k++) {
            putbyte(&imports, 'n');
        }
        print(&imports, funcs ? Str{(u8 *)"\0", 2} : Str{(u8 *)"\1\x64\x70\0\1", 5});
    }
    putsection(&m, 2, &imports);
    Buf decls = {&a};
    print(&decls, Str{(u8 *)"\1", 2});
    putsection(&m, 3, &decls);
    Buf exports = {&a};
    print(&exports, Str{(u8 *)"\1\1f", 4});
    putleb(&exports, funcs ? (u64)n : 0);
    putsection(&m, 7, &exports);
    Buf code = {&a};
    print(&code, Str{(u8 *)"\1\2\0\x0b", 4});
    putsection(&m, 10, &code);
    Str       wasm = finish(&m);
    GuestOpen r    = guestopen(guestbytes(toswashm(wasm)));
    check(!!r.guest);
    return r.guest;
}

// What asks for more memory than there is mustn't end this process.
static void testlimits(Con *c)
{
    Guest *g = openimports(40000, 1, 1);
    configure(reset(c), g, 0, STUB_ZERO);
    for (i32 i = 0; i < 3; i++) {
        check(call(c, g, exportof(g, "f"), 0, 0));
        GuestStatus s = settle(c, g, 0, 3000);
        check(s.state==GUEST_IDLE && s.why==END_RETURN);
        runkill(&c->run, 1000);
    }

    static u8   big[1<<19];
    memset(big, 'x', sizeof(big));
    swashm_Str  arg = {big, sizeof(big)};
    GuestConfig gc  = config(reset(c), g);
    gc.args  = &arg;
    gc.nargs = 1;
    check(!guestconfig(g, &gc));
    arg.len -= 100;
    check(guestconfig(g, &gc));
    guestclose(g);

    g = openimports(1, 99000, 0);
    configure(reset(c), g, 0, STUB_ZERO);
    check(call(c, g, exportof(g, "f"), 0, 0));
    GuestStatus s = settle(c, g, 0, 3000);
    printf("    %.*s... (%lld bytes)\n", 48, (char *)s.message.data,
           (long long)s.message.len);
    check(s.why==END_LINK && s.message.len==1024 &&
          !memcmp(s.message.data, "cannot stand in for the import ", 31));
    guestclose(g);

    // Arguments as long as they may be reach the guest
    g = open("hello.wasm");
    swashm_Str two[] = {str("hello"), {big, 500000}};
    gc       = config(reset(c), g);
    gc.args  = two;
    gc.nargs = 2;
    check(guestconfig(g, &gc) && run(c, g));
    s = settle(c, g, 0, 3000);
    check(s.state==GUEST_IDLE && s.why!=END_LINK);
    guestclose(g);
}

// Whatever an owner may do, at any moment. It goes on until it has met each
// kind of stop, which takes longer on a machine that is busy.
static void teststress(Con *c)
{
    char const *names[] = {
        "loop.wasm", "clock.wasm", "sleeper.wasm", "echo.wasm", "poller.wasm",
        "flood.wasm", "fileio.wasm", "hello.wasm", "trap.wasm",
        "thrower.wasm", "files.wasm", "free32.wasm",
    };
    char const *marks[] = {"__original_main", "main", "printf", "ask", 0, 0};
    Guest *guests[countof(names)] = {};
    for (i32 i = 0; i < countof(names); i++) {
        guests[i] = open(names[i]);
    }
    Usage before = {};
    u64   rng    = 1;
    i32   seen[8] = {}, ends[8] = {}, bad = 0, n = SLOW>1 ? 1600 : 4000;
    i32   runs   = 0;
    b32   enough = 0;
    double beg   = msnow();
    for (; runs<n || (!enough && runs<8*n); runs++) {
        i32    k = rnd(&rng, countof(names));
        Guest *g = guests[k];
        configure(reset(c), g, rnd(&rng, 2) ? "3" : 0, rnd(&rng, 3));
        c->mark = marks[rnd(&rng, countof(marks))];
        for (i32 j = 1; j < 6; j++) {
            c->stopon[j] = rnd(&rng, 2);
        }
        swashm_Val v = vi32(runs);
        bad += k==11 ? !call(c, g, exportof(g, "useask"), &v, 1) : !run(c, g);
        for (i32 acts = rnd(&rng, 12); acts; acts--) {
            double end = msnow() + rnd(&rng, 200*SLOW)*.001;
            for (; msnow() < end;) {}
            switch (rnd(&rng, 6)) {
            case 0: guestpause(g); break;
            case 1: go(c, g, rnd(&rng, 4), rnd(&rng, 2)); break;
            case 2: guestwrite(g, str("hi\n"), !rnd(&rng, 8)); break;
            case 3: drain(c, g); break;
            case 4: settle(c, g, 0, 1); break;
            case 5: {
                GuestStatus s = gueststatus(g);
                if (s.state == GUEST_STOPPED) {
                    swashm_Val vals[64];
                    bad += depth(s)<1 || !c->dbg.halt || c->dbg.depth!=depth(s);
                    swashm_debuglocals(s.exec, 1, vals, countof(vals));
                    seen[s.why]++;
                }
                break;
            }
            }
        }
        GuestStatus s = gueststatus(g);
        ends[s.state==GUEST_IDLE ? s.why : 0]++;
        bad += !runkill(&c->run, 5000) || gueststatus(g).state!=GUEST_LOADED;
        if (runs == n/10) {
            before = usage();
        }
        enough = seen[1]>50/SLOW && seen[2]>10/SLOW && seen[3]>5/SLOW;
    }
    Usage after = usage();
    printf("    %d runs in %.1f s, %d problems\n", runs, (msnow()-beg)/1000, bad);
    printf("    looked at stops: %d event, %d wait, %d import; ended before "
           "the kill: %d returned, %d exited, %d faulted\n", seen[1], seen[2],
           seen[3], ends[1], ends[2], ends[3]);
    show("a tenth", before);
    show("all", after);
    check(!bad && enough);
    check(after.priv-before.priv<(1<<20) &&
          after.handles-before.handles<4);
    for (i32 i = 0; i < countof(names); i++) {
        guestclose(guests[i]);
    }
}

// A command line, its arguments between spaces
static GuestCommand command(Arena *a, char const *line)
{
    swashm_Str *args = alloc<swashm_Str>(a, 32);
    i32         n    = 0;
    for (Str rest = {(u8 *)line, (iz)strlen(line)}; rest.len;) {
        Cut c = cut(rest, ' ');
        args[n++] = {c.head.data, c.head.len};
        rest = c.tail;
    }
    iz need = guestcommandsize(args, n);
    return guestcommand(args, n, alloc<byte>(a, need), need);
}

// Command lines, as wasm-run has them
static void testcommands(Con *)
{
    Arena        a = newarena(work);
    GuestCommand r = command(&a, "-d C:/in::/in -r out -e A=b -e HOME -E -p 100 -s 65536 "
                                 "-R 8 dir/prog.wasm -d x --");
    GuestConfig *f = &r.conf;
    check(!r.message.len && same(r.path, "dir/prog.wasm"));
    check(f->nargs==4 && same(f->args[0], "dir/prog.wasm") && same(f->args[1], "-d") &&
          same(f->args[3], "--"));
    check(f->nmounts==2 && same(f->mounts[0].host, "C:/in") &&
          same(f->mounts[0].guest, "/in") && !f->mounts[0].ro);
    check(same(f->mounts[1].host, "out") && same(f->mounts[1].guest, "out") &&
          f->mounts[1].ro);
    check(f->nenvs==2 && same(f->envs[0], "A=b") && same(f->envs[1], "HOME") && f->allenv);
    check(f->pages==100 && f->stack==65536 && f->region==8<<20);
    r = command(&a, "-- -odd.wasm");
    check(!r.message.len && same(r.path, "-odd.wasm") && f->nargs);
    r = command(&a, "x.wasm");
    check(!r.message.len && !r.conf.nmounts && !r.conf.nenvs && r.conf.nargs==1);

    static struct { char const *line; char const *why; } bad[] = {
        {"",              "no FILE.wasm to run"},
        {"-E",            "no FILE.wasm to run"},
        {"-d .",          "no FILE.wasm to run"},
        {"--",            "no FILE.wasm to run"},
        {"-d",            "this option needs a value: -d"},
        {"-f 100 x.wasm", "no such option: -f"},
        {"--dap x.wasm",  "no such option: --dap"},
        {"--help",        "no such option: --help"},
        {"-x x.wasm",     "no such option: -x"},
        {"-d . -p 0 x",   "not a value for -p: 0"},
        {"-p ten x.wasm", "not a value for -p: ten"},
        {"-s 7 x.wasm",   "not a value for -s: 7"},
        {"-e =x x.wasm",  "not a value for -e: =x"},
        {"-d ::x x.wasm", "not a value for -d: ::x"},
    };
    for (i32 i = 0; i < countof(bad); i++) {
        r = command(&a, bad[i].line);
        printf("    %-16s %.*s\n", bad[i].line, (i32)r.message.len, (char *)r.message.data);
        check(same(r.message, bad[i].why));
    }
}

// The code as text: every place where the guest can stop is on a line
static void testlisting(Con *)
{
    static char const *names[] = {"free32.wasm", "free64.wasm", "refs.wasm", "hello.wasm",
                                  "simd.wasm"};
    for (i32 i = 0; i < countof(names); i++) {
        Guest *g = open(names[i]);
        if (!g) {
            continue;
        }
        GuestListing   l = guestlisting(g);
        swashm_Module *m = guestmodule(g);
        printf("    %s: %lld lines, %lld instructions\n", names[i], (long long)l.nlines,
               (long long)l.ninsts);
        i32 bad = 0;
        iz  at  = swashm_debugsite(m, 0);
        for (iz k = 0; k < l.ninsts; k++) {
            swashm_Str s = guestline(g, l.lines[k]);
            bad += s.data[0]!=' ' && !same(s, "end)");
            bad += k && (l.offsets[k]<=l.offsets[k-1] || l.lines[k]<=l.lines[k-1]);
            at   = l.offsets[k]==at ? swashm_debugsite(m, at+1) : at;
        }
        check(l.ninsts && !bad && at<0);
        check(guestlisting(g).offsets == l.offsets);

        i32 imports = 0;
        i32 funcs   = 0;
        i32 total   = 0;
        for (iz k = 0; k < l.nlines; k++) {
            swashm_Str s = guestline(g, k);
            imports += s.len>7 && !memcmp(s.data, "(import", 7);
            funcs   += s.len>5 && !memcmp(s.data, "(func", 5);
        }
        for (; swashm_debugfunc(m, imports+total).funcidx >= 0; total++) {}
        check(funcs && funcs==total);
        guestclose(g);
    }
}

// Go on from calls of note, an import that this isn't about.
static GuestStatus pastnotes(Con *c, Guest *g)
{
    GuestStatus s = settle(c, g, 0, 3000);
    while (s.state==GUEST_STOPPED && s.why==STOP_IMPORT &&
           same(swashm_importinfo(guestmodule(g), s.import).name, "note")) {
        go(c, g, GUEST_GOON);
        s = settle(c, g, 0, 3000);
    }
    return s;
}

// Calls of what nothing defines, answered
static void testanswers(Con *c)
{
    Guest *g   = open("free32.wasm");
    iz     ask = 0;
    for (; !same(swashm_importinfo(guestmodule(g), ask).name, "ask"); ask++) {}
    swashm_Val five = vi32(5);
    swashm_Val ans  = vi32(30);
    swashm_Val odd  = vi64(30);
    configure(reset(c), g);
    check(guestanswer(g, ask, 0, 0, 0));
    check(!guestanswer(g, ask, &odd, 1, 0));    // a type that isn't its
    check(!guestanswer(g, ask, &ans, 2, 0));
    check(!guestanswer(g, -1, 0, 0, 0) && !guestanswer(g, 1000, 0, 0, 0));
    static i32 wants[] = {0, 30, 0, 30};        // zeros, once, zeros, always
    i32 zero = -1;
    for (i32 i = 0; i < countof(wants); i++) {
        check(call(c, g, exportof(g, "useask"), &five, 1));
        GuestStatus s = pastnotes(c, g);
        check(s.state==GUEST_STOPPED && s.why==STOP_IMPORT && s.import==ask);
        check(s.nargs==1 && s.args[0].type==SWASHM_I32);
        printf("    asked with %d, ", s.args[0].as.i32);
        check(!wants[i] || guestanswer(g, ask, &ans, 1, i==3));
        go(c, g, GUEST_GOON);
        s = pastnotes(c, g);
        printf("    it returned %d\n", s.nresults ? s.results[0].as.i32 : -1);
        zero = i ? zero : s.results[0].as.i32;
        check(s.why==END_RETURN && s.results[0].as.i32==zero+wants[i]);
    }
    for (i32 i = 0; i < 2; i++) {               // though it's another instance
        check(call(c, g, exportof(g, "useask"), &five, 1));
        GuestStatus s = pastnotes(c, g);
        check(s.why==END_RETURN && s.results[0].as.i32==zero+30);
        runkill(&c->run, 1000);
        configure(reset(c), g);
    }
    check(guestanswer(g, ask, 0, 0, 0));        // and stops once more
    check(call(c, g, exportof(g, "useask"), &five, 1));
    check(!guestanswer(g, ask, 0, 0, 0) || gueststatus(g).state==GUEST_STOPPED);
    check(pastnotes(c, g).why == STOP_IMPORT);
    guestclose(g);
}

struct Test {
    char const *name;
    void (*fn)(Con *);
};

static Test tests[] = {
    {"run",     testrun},
    {"fault",   testfault},
    {"restart", testrestart},
    {"kill",    testkill},
    {"pause",   testpause},
    {"step",    teststep},
    {"write",   testwrite},
    {"streams", teststreams},
    {"exports", testexports},
    {"imports", testimports},
    {"command", testcommands},
    {"listing", testlisting},
    {"answers", testanswers},
    {"blocked", testblocked},
    {"orphan",  testorphan},
    {"way",     testway},
    {"limits",  testlimits},
    {"stress",  teststress},
};

int main(int argc, char **argv)
{
    static Con con;
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc < 2) {
        return 2;
    }
    dir  = argv[1];
    work = os_reserve((iz)1<<30);
    for (i32 i = 0; i < countof(tests); i++) {
        if (wanted(argc, argv, tests[i].name)) {
            printf("%s\n", tests[i].name);
            tests[i].fn(&con);
        }
    }
    printf("%d failed\n", failed);
    return !!failed;
}
