// joint_test: the guest's thread and the window's, stepping by line
//
//   $ joint_test DIR [TEST]... [WALKS]
//
// Where a step ends is a matter of the program alone. So each walk through
// one is taken again with all that may come in its way: breakpoints that are
// declined, pauses that nobody asked for, breakpoints that change as it runs,
// and threads that dawdle (guestjitter). It has to stop at the same places.
//
// This is free and unencumbered software released into the public domain.
#include "engine.cpp"
#include "tests/testos.cpp"
#include "tests/checks.cpp"

enum {                              // what is in the way
    WAY_DECLINED = 1,               // breakpoints everywhere, all declined
    WAY_STALE    = 2,               // pauses that nobody asked for
    WAY_EDITS    = 4,               // breakpoints that change, at a pause
    WAY_LATE     = 8,               // the same from the other thread
};

enum { REAL = 1, DECLINED = 2 };    // DbgPoint.id
enum { POINTS = 256 };              // breakpoints at once

struct Con {
    Event   *changed;
    Dbg      dbg;
    Run      run;
    i32      way;
    u64      rng;                   // the guest's thread's
    i32      every;                 // sites from one edit to the next
    i64      sites;
    i64      stale;                 // pauses that nobody asked for,
    i64      quiet;                 //   and those that nobody saw
    i64      declined;
    i64      taught;                // steps that a site changed that isn't theirs
    DbgPoint points[2][POINTS];     // REAL ones first, then declined
    iz       npoints[2];
    i32      flip;
    char     out[1<<12];
    iz       outlen;
    b32      (*when)(Con *, DbgPoint *);    // or by id
};

static char const *dir;
static Region     *work;
static i32         nwalks = 40;     // through each guest


// On the guest's thread

static Con *conof(void *ctx)
{
    return (Con *)((Run *)ctx)->ctx;
}

static void onchange(void *ctx)
{
    os_signal(((Con *)ctx)->changed);
}

static b32 onwhen(void *ctx, Dbg *, DbgPoint *p)
{
    Con *c = (Con *)ctx;
    if (c->when) {
        return c->when(c, p);
    }
    c->declined += p->id == DECLINED;
    return p->id == REAL;
}

// With pauses in the way, one follows another, so that this sees each site
// that the guest comes to, and has it stop at some.
static int onevent(void *ctx, swashm_DebugEvent *e, int pause)
{
    Con *c = conof(ctx);
    c->stale += e->event==SWASHM_EV_PAUSE && !pause;
    c->sites++;
    Dbg    *d     = &c->dbg;
    DbgStep was   = d->step;
    iz      depth = swashm_debugframes(e->exec, 0, 0);
    b32     asked = d->starting || (d->how && (e->marks & d->want)==d->want && depth<=d->deepest);
    i32     r     = dbgevent(d, e, pause);
    // Where its step doesn't end, whatever there is teaches that nothing
    c->taught += e->marks>=0 && !asked && !r && __builtin_memcmp(&was, &d->step, sizeof(was));
    if (c->way & (WAY_STALE|WAY_EDITS)) {
        swashm_debugpause(e->exec);
    }
    if (!r && c->way&WAY_EDITS && !rnd(&c->rng, c->every)) {
        guestpause(c->run.guest);   // as the owner may at any moment
    }
    return r;
}


// On the window's thread

static void drain(Con *c)
{
    static u8 buf[1<<12];
    int stream = 0;
    for (iz n; (n = guestread(c->run.guest, buf, sizeof(buf), &stream));) {
        iz room = countof(c->out)-1 - c->outlen;
        iz take = n<room ? n : room;
        copybytes(c->out+c->outlen, buf, take);
        c->outlen += take;
        c->out[c->outlen] = 0;
    }
}

// The next set of breakpoints: the real ones, and declined ones or none.
static void flip(Con *c)
{
    c->flip = !c->flip;
    runpoints(&c->run, {c->points[c->flip], c->npoints[c->flip], POINTS});
}

// Until there is something to see, or for so long.
static GuestStatus settle(Con *c, i32 ms = 20000, i32 waits = 0)
{
    f64 end = msnow() + ms;
    for (;;) {
        GuestStatus s = gueststatus(c->run.guest);
        drain(c);
        if (s.state==GUEST_STOPPED && c->dbg.halt==HALT_PAUSE && !c->run.pausing) {
            c->quiet++;
            if (c->way & (WAY_EDITS|WAY_LATE)) {
                flip(c);
            }
        }
        s = runlook(&c->run);
        if (s.state!=GUEST_RUNNING || (waits && s.waits==waits) || msnow()>end) {
            drain(c);               // what it wrote since
            return s;
        }
        waitfor(c->changed, 100);
    }
}

static Guest *load(Con *c, char const *name)
{
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    GuestOpen o = guestopen(guestfile(toswashm(strof(path))));
    if (!o.guest) {
        printf("    cannot load %s\n", path);
        failed++;
        return 0;
    }
    c->changed = c->run.guest ? c->changed : newevent();
    runload(&c->run, o.guest, &c->dbg);
    c->dbg.when     = onwhen;
    c->dbg.whenctx  = c;
    c->run.onchange = onchange;
    c->run.ctx      = c;
    return o.guest;
}

// Set the guest up to run from its start, with a word of input. The first
// arg is its name.
static void ready(Con *c, char const *arg = 0, char const *in = 0)
{
    Guest *g = c->run.guest;
    swashm_Str args[] = {swashm_str("guest.wasm"), {}};
    if (arg) {
        args[1] = toswashm(strof(arg));
    }
    GuestConfig conf = runconfig(&c->run);
    conf.args    = args;
    conf.nargs   = 1 + !!arg;
    conf.onevent = onevent;
    b32 ended = runkill(&c->run, 20000) && guestconfig(g, &conf);
    if (!ended) {
        check(ended);
    }
    if (in) {
        guestwrite(g, toswashm(strof(in)), 1);
    }
    c->outlen = 0;
    c->out[0] = 0;
}

static b32 start(Con *c)
{
    return runcall(&c->run, guestentry(c->run.guest), 0, 0);
}

// Start it, up to the first line of the user's own that it comes to.
static void startin(Con *c)
{
    Arena            a   = newarena(work);
    Slice<DbgPoint>  all = {};
    Slice<DbgPlace> *l   = &c->dbg.places;
    for (iz i = 0; i < l->len; i++) {
        all = push(&a, all, DbgPoint{l->data[i].file, l->data[i].line, 0, 0, REAL, 0});
    }
    runpoints(&c->run, all);
    start(c);
    settle(c);
    runpoints(&c->run, {});
}

static i32 fileof(Dbg *d, Str name)
{
    for (iz i = 0; i < d->src.files.len; i++) {
        if (basename(d->src.files[i].path) == name) {
            return (i32)i;
        }
    }
    return -1;
}

static DbgPoint pointat(Dbg *d, char const *file, i32 line, i32 id = REAL)
{
    DbgPoint p = {};
    p.file = fileof(d, strof(file));
    p.line = dbgsettle(d->scopes, d->places, p.file, line, {});
    p.id   = id;
    return p;
}

// Whether it has stopped so, in a function's line.
static b32 at(Con *c, GuestStatus s, i32 kind, Str func, i32 line)
{
    Arena a = newarena(work);
    if (s.state!=GUEST_STOPPED || c->dbg.halt!=kind) {
        printf("         state %d, halt %d\n", s.state, c->dbg.halt);
        return 0;
    }
    Slice<DbgFrame> f = dbgframes(&c->dbg, &a);
    iz k = 0;
    for (; k<f.len && !f[k].own; k++) {}
    b32 r = k<f.len && f[k].name==func && f[k].line==line;
    if (!r && k<f.len) {
        printf("         at %.*s:%d\n", (int)f[k].name.len, (char *)f[k].name.data, f[k].line);
    }
    return r;
}


// A session, as a user has one

// An integer that a path is to, in the first frame with variables, and
// with set, once it's given another value. why says if it can't be.
static i64 value(Con *c, Str path, Str *why, b32 set = 0, i64 to = 0)
{
    Arena        a = newarena(work);
    Arena        s = carve(&a, (iz)8 << 20);
    Arena        t = carve(&a, (iz)8 << 20);
    Slice<DbgFrame> f = dbgframes(&c->dbg, &a);
    iz           k = 0;
    for (; k<f.len && f[k].call<0; k++) {}
    if (k == f.len) {
        *why = "no frame has variables";
        return 0;
    }
    DwView v = frameview(&c->dbg, &a, s, &f[k]);
    Str    w = {};
    if (set) {
        w = gueststatus(c->run.guest).writable ? framestore(&v, t, path, (u64)to)
                                               : Str("it can't be written to here");
    }
    if (w.len) {
        *why = w;
        return 0;
    }
    DwObj o = dwreferred(&v, dwfind(&v, &t, path));
    *why = {};
    return (i64)dwinteger(&v, &o, why);
}

static b32 wrote(Con *c, char const *text)  // all that the guest did since
{
    drain(c);
    b32 r = !strcmp(c->out, text);
    if (!r) {
        printf("         it wrote: %s\n", c->out);
    }
    c->outlen = 0;
    c->out[0] = 0;
    return r;
}

static void testsession(Con *c)
{
    static struct { char const *guest; i32 into; i32 over; i32 caught; } levels[] = {
        {"session-O0.wasm", 32, 38, 35},
        {"session-O2.wasm", 34, 38, 35},
        {"session-Og.wasm", 34, 38, 35},
    };
    for (iz i = 0; i < countof(levels); i++) {
        printf("    %s\n", levels[i].guest);
        load(c, levels[i].guest);
        Dbg     *d   = &c->dbg;
        Guest   *g   = c->run.guest;
        Str      why = {};
        DbgPoint p   = pointat(d, "session.cpp", 55);
        ready(c);

        // A local's new value at a breakpoint, which the program uses
        runpoints(&c->run, {&p, 1, 1});
        start(c);
        check(at(c, settle(c), HALT_BREAK, "main", 55) && value(c, "limit", &why)==7);
        check(value(c, "limit", &why, 1, 3)==3 && !why.len);
        p = pointat(d, "session.cpp", 58);
        runpoints(&c->run, {&p, 1, 1});
        rungo(&c->run, GO_ON);
        check(at(c, settle(c), HALT_BREAK, "main", 58));
        runpoints(&c->run, {});
        rungo(&c->run, GO_OVER);
        check(at(c, settle(c), HALT_STEP, "main", 59) && wrote(c, "limit 3, sum 14\n"));

        // By line into a function, by instruction, and out
        rungo(&c->run, GO_INTO);
        check(at(c, settle(c), HALT_STEP, "guarded", levels[i].into));
        for (i32 k = 0; k < 2; k++) {
            i64 pc = d->frames[0].frame.offset;
            rungo(&c->run, GO_INTO1);
            GuestStatus s = settle(c);
            check(s.state==GUEST_STOPPED && d->halt==HALT_STEP && d->frames[0].frame.offset!=pc);
            if (d->depth > 4) {
                rungo(&c->run, GO_OUT1);
                settle(c);
            }
            check(d->depth==4 && d->frames[0].frame.offset>pc);
        }
        rungo(&c->run, GO_OVER);
        check(at(c, settle(c), HALT_STEP, "guarded", levels[i].over));
        rungo(&c->run, GO_OUT1);
        GuestStatus s = settle(c);
        check(s.state==GUEST_STOPPED && d->halt==HALT_STEP && d->depth==3);

        // At a throw, where nothing may be written to, and to its handler
        d->throws = THROWS_ALL;
        rungo(&c->run, GO_ON);
        s = settle(c);
        check(at(c, s, HALT_THROW, "check", 25) && !s.writable);
        value(c, "n", &why, 1, 5);
        check(why == "it can't be written to here");
        rungo(&c->run, GO_OVER);
        check(at(c, settle(c), HALT_STEP, "guarded", levels[i].caught));
        d->throws = THROWS_UNCAUGHT;

        // To where it waits for input, and what that gives another value
        p = pointat(d, "session.cpp", 66);
        runpoints(&c->run, {&p, 1, 1});
        rungo(&c->run, GO_ON);
        s = settle(c, 20000, WAIT_INPUT);
        check(s.state==GUEST_RUNNING && s.waits==WAIT_INPUT && wrote(c, "guarded -796\n"));
        guestwrite(g, swashm_str("5\n"), 0);
        check(at(c, settle(c), HALT_BREAK, "main", 66) && value(c, "n", &why)==5);
        check(value(c, "n", &why, 1, 2000000000)==2000000000 && !why.len);

        // Paused as it runs, a step from there, and a breakpoint as it runs
        do {
            rungo(&c->run, GO_OVER);
            nap(3);
            runpause(&c->run);
            s = settle(c);          // perhaps before it was in work
        } while (s.state==GUEST_STOPPED && d->halt==HALT_PAUSE && d->depth==3);
        check(s.state==GUEST_STOPPED && d->halt==HALT_PAUSE && d->depth>3);
        i64 pc = d->frames[0].frame.offset;
        rungo(&c->run, GO_INTO1);
        s = settle(c);
        check(s.state==GUEST_STOPPED && d->halt==HALT_STEP && d->frames[0].frame.offset!=pc);
        rungo(&c->run, GO_OVER);
        s = settle(c);
        check(s.state==GUEST_STOPPED && (d->halt==HALT_STEP || d->halt==HALT_BREAK) &&
              dbgmine(&d->src, &d->vars, d->places, d->frames[0].frame.offset));
        runpoints(&c->run, {});
        rungo(&c->run, GO_ON);
        nap(3);
        check(settle(c, 0).state == GUEST_RUNNING);
        p = pointat(d, "session.cpp", 46);
        runpoints(&c->run, {&p, 1, 1});
        check(at(c, settle(c), HALT_BREAK, "work", 46));
        for (i32 k = 0; k < 3; k++) {
            rungo(&c->run, GO_ON);      // each turn
            check(at(c, settle(c), HALT_BREAK, "work", 46));
        }

        // Its end by a variable of its own, and what comes of that
        check(value(c, "stop", &why, 1, 1)==1 && !why.len);
        runpoints(&c->run, {});
        rungo(&c->run, GO_OUT);
        s = settle(c);
        check(s.state==GUEST_STOPPED && d->halt==HALT_STEP && d->depth==3);
        rungo(&c->run, GO_ON);
        s = settle(c);
        check(s.state==GUEST_IDLE && s.why==END_RETURN && !strncmp(c->out, "work ", 5));

        // Again from its start, and killed as it's stopped and as it runs
        for (i32 k = 0; k < 3; k++) {
            ready(c, 0, "2000000000\n");
            p = pointat(d, "session.cpp", k<2 ? 66 : 53);
            runpoints(&c->run, {&p, 1, 1});
            start(c);
            check(at(c, settle(c), HALT_BREAK, "main", p.line) &&
                  wrote(c, k<2 ? "limit 7, sum 68\nguarded -796\n" : ""));
            if (k == 1) {
                rungo(&c->run, GO_OVER);
                nap(3);
                check(settle(c, 0).state == GUEST_RUNNING);
            }
            check(runkill(&c->run, 20000) && gueststatus(g).state==GUEST_LOADED && !d->halt);
        }
        runclose(&c->run);
    }
}


// Walks

struct Walk {
    char const *guest;
    char const *source;
    char const *arg;
    char const *in;
};

struct Stop {
    i32 kind;
    i32 call;
    i64 at;
    iz  depth;
};

enum { MOST = 120 };                // stops of a walk

// Set the real breakpoints, and in the second set declined ones as well, on
// each line there is and some of the instructions.
static void setwalk(Con *c, char const *source, u64 *rng)
{
    Dbg *d = &c->dbg;
    iz   n = 0;
    for (i32 i = 1+rnd(rng, 4); i; i--) {
        DbgPlace *p = &d->places[rnd(rng, (i32)d->places.len)];
        if (basename(d->src.files[p->file].path) == strof(source)) {
            DbgPoint t = {};
            t.file = p->file;
            t.line = p->line;
            t.id   = REAL;
            c->points[0][n] = c->points[1][n] = t;
            n++;
        }
    }
    c->npoints[0] = n;
    for (iz i = 0; i<d->places.len && n<POINTS*3/4; i++) {
        DbgPoint t = {};
        t.file = d->places[i].file;
        t.line = d->places[i].line;
        t.id   = DECLINED;
        c->points[1][n++] = t;
    }
    swashm_DebugInfo m = swashm_debuginfo(d->module);
    while (n < POINTS) {        // in functions of all kinds, own or not
        i32 k = m.nfuncimports + rnd(rng, m.nfuncs-m.nfuncimports);
        swashm_DebugFunc f = swashm_debugfunc(d->module, k);
        DbgPoint t = {};
        t.at = swashm_debugsite(d->module, f.start + rnd(rng, (i32)f.size));
        t.id = DECLINED;
        if (t.at > 0) {
            c->points[1][n++] = t;
        }
    }
    c->npoints[1] = n;
}

// Take a walk, with what is in the way: where it stops.
static i32 walk(Con *c, Walk *w, u64 seed, i32 way, Stop *r)
{
    static i32 ways[][6] = {
        {GO_OVER, GO_INTO, GO_OUT, GO_OVER, GO_INTO, GO_OVER},
        {GO_OVER, GO_INTO, GO_OUT, GO_ON, GO_INTO, GO_INTO},
        {GO_OVER1, GO_INTO1, GO_OUT1, GO_OVER1, GO_INTO1, GO_INTO1},
        {GO_OVER, GO_INTO, GO_OUT, GO_OVER1, GO_INTO1, GO_OUT1},
        {GO_INTO, GO_INTO, GO_INTO, GO_INTO1, GO_OVER, GO_INTO},
        {GO_OVER, GO_OUT, GO_OVER, GO_OVER, GO_ON, GO_ON},
    };
    u64 rng = seed;
    rnd(&rng, 2);
    ready(c, w->arg, w->in);
    b32 in = rnd(&rng, 2);
    if (in) {
        startin(c);
    }
    setwalk(c, w->source, &rng);
    c->way   = way;
    c->rng   = seed;
    c->every = 1 + rnd(&rng, 60);
    c->flip  = !(way & WAY_DECLINED);
    c->dbg.throws = rnd(&rng, 4) ? THROWS_UNCAUGHT : THROWS_ALL;
    flip(c);
    i32 *hows = ways[rnd(&rng, countof(ways))];
    i32  n    = 0;
    u64  own  = seed ^ 0x5555;      // for what isn't of the walk
    if (!in) {
        start(c);
    }
    while (n < MOST) {
        for (i32 k = 0; way&WAY_LATE && k<8; k++) {
            for (f64 end = msnow()+rnd(&own, 30)*.001; msnow() < end;) {}
            flip(c);                // at once, or as it runs
            if (gueststatus(c->run.guest).state == GUEST_STOPPED) {
                break;
            }
        }
        GuestStatus s = settle(c);
        if (s.state != GUEST_STOPPED) {
            r[n++] = {-s.state, s.why, (i64)s.exitcode, 0};
            break;
        }
        Dbg *d = &c->dbg;
        for (;;) {                  // more than one, if it goes on at once
            r[n++] = {d->halt, d->haltcall, d->frames[0].frame.offset, d->depth};
            if (n == MOST) {
                break;
            }
            i32 how = hows[rnd(&rng, 6)];
            if (way&(WAY_STALE|WAY_EDITS) && rnd(&own, 2)) {
                swashm_debugpause(d->exec);
            }
            if (!rungo(&c->run, how)) {
                break;
            }
        }
    }
    c->way = 0;
    runkill(&c->run, 20000);
    return n;
}

// Whether two walks are the same, but for the breakpoint's reason of a stop
// where the other had the same place: there may be a new one there.
static i32 samesteps(Stop *a, i32 na, Stop *b, i32 nb)
{
    i32 k = 0;
    for (; k<na && k<nb && a[k].kind==b[k].kind && a[k].at==b[k].at && a[k].depth==b[k].depth &&
            a[k].call==b[k].call; k++) {}
    return k;
}

static void testwalks(Con *c, i32 count)
{
    static Walk walks[] = {
        {"app-O0.wasm",     "app.cpp",     0,       0},
        {"app-O2.wasm",     "app.cpp",     0,       0},
        {"app-Og.wasm",     "app.cpp",     0,       0},
        {"session-O0.wasm", "session.cpp", 0,       "40\n"},
        {"session-O2.wasm", "session.cpp", 0,       "40\n"},
        {"session-Og.wasm", "session.cpp", 0,       "40\n"},
        {"session-O2.wasm", "session.cpp", "x",     "400\n"},
        {"spin-O0.wasm",    "spin.cpp",    "trap",  0},
        {"spin-O2.wasm",    "spin.cpp",    "throw", 0},
        {"loops-O2.wasm",   "loops.cpp",   0,       0},
        {"calls-O0.wasm",   "calls.cpp",   0,       0},
        {"calls-O2.wasm",   "calls.cpp",   0,       0},
        {"throws-O2.wasm",  "throws.cpp",  0,       0},
    };
    static struct { char const *name; i32 way; } ways[] = {
        {"declined",                   WAY_DECLINED},
        {"stale pauses",               WAY_STALE},
        {"stale, declined",            WAY_STALE|WAY_DECLINED},
        {"edits",                      WAY_EDITS},
        {"edits, declined",            WAY_EDITS|WAY_DECLINED},
        {"late edits",                 WAY_LATE},
    };
    static Stop ref[MOST];
    static Stop got[MOST];
    for (iz i = 0; i < countof(walks); i++) {
        Walk *w = &walks[i];
        if (!load(c, w->guest)) {
            continue;
        }
        i64 total[countof(ways)] = {}, right[countof(ways)] = {}, n0 = 0;
        i64 stale = 0, quiet = 0, declined = 0;
        c->stale = c->quiet = c->declined = c->taught = 0;
        for (i32 k = 0; k < count; k++) {
            u64 seed = (u64)k*7919 + (u64)i*104729 + 1;
            i32 n    = walk(c, w, seed, 0, ref);
            n0 += n;
            for (iz j = 0; j < countof(ways); j++) {
                i32 m = walk(c, w, seed, ways[j].way, got);
                i32 s = samesteps(ref, n, got, m);
                total[j] += n;
                right[j] += s;
                if (s!=n || m!=n) {
                    printf("      %s %s: walk %d differs at %d of %d (%d): "
                           "kind %d call %d @%lld depth %d, not kind %d call %d @%lld depth %d\n",
                           w->guest, ways[j].name, k, s, n, m, got[s].kind, got[s].call,
                           (long long)got[s].at, (int)got[s].depth, ref[s].kind, ref[s].call,
                           (long long)ref[s].at, (int)ref[s].depth);
                }
            }
        }
        stale = c->stale, quiet = c->quiet, declined = c->declined;
        printf("    %s %s: %d walks, %lld stops; %lld stale pauses, %lld quiet ones, "
               "%lld declined\n", w->guest, w->arg ? w->arg : "", count, (long long)n0,
               (long long)stale, (long long)quiet, (long long)declined);
        for (iz j = 0; j < countof(ways); j++) {
            printf("      %-16s %lld of %lld\n", ways[j].name, (long long)right[j],
                   (long long)total[j]);
            check(right[j]==total[j]);
        }
        check(!c->taught);
        runclose(&c->run);
    }
}

static void testsame(Con *c)
{
    testwalks(c, nwalks);
}

// A line that a call has come to, where its breakpoint stops.
struct Passed {
    iz  depth;                      // the call's
    i32 func;
    i32 file;
    i32 line;
    i32 call;
    i64 at;
};

// Take note of a step's stop, at a place or amid a line. A call that is over
// is forgotten, and so is what a loop has come to that turns. Returns the
// place if the line's breakpoint wouldn't have stopped there nor on the way,
// unless that only jumps, as an arm's end does.
static DbgPlace *newline(Dbg *d, Slice<Passed> *had, Arena *a)
{
    i64       at    = d->frames[0].frame.offset;
    i32       func  = d->frames[0].frame.funcidx;
    DbgPlace *p     = dbgplaceat(d->places, at);
    iz        n     = 0;
    b32       known = 0;
    for (; p && p->call!=d->haltcall; p = dbgdeeper(d->places, p)) {}
    for (iz i = 0; i < had->len; i++) {
        Passed t = (*had)[i];
        if (t.depth<d->depth || (t.depth==d->depth && t.func==func && t.at<=at)) {
            (*had)[n++] = t;
            known |= p && t.depth==d->depth && t.file==p->file && t.line==p->line &&
                     t.call==p->call;
        }
    }
    had->len = n;
    if (p && p->flags&PLACE_BREAK) {
        *had = push(a, *had, Passed{d->depth, func, p->file, p->line, p->call, at});
    }
    return p && !known && !(p->flags & (PLACE_BREAK|PLACE_JUMP)) ? p : 0;
}

// Whichever way a program comes to a line, a breakpoint there stops it.
static void testlines(Con *c)
{
    static struct { char const *guest; char const *in; } all[] = {
        {"lines-O0.wasm",   0},      {"lines-Og.wasm",   0},      {"lines-O2.wasm",   0},
        {"app-O0.wasm",     0},      {"app-Og.wasm",     0},      {"app-O2.wasm",     0},
        {"session-O0.wasm", "40\n"}, {"session-Og.wasm", "40\n"}, {"session-O2.wasm", "40\n"},
        {"calls-O0.wasm",   0},      {"calls-Og.wasm",   0},      {"calls-O2.wasm",   0},
        {"loops-O0.wasm",   0},      {"loops-Og.wasm",   0},      {"loops-O2.wasm",   0},
        {"throws-O0.wasm",  0},      {"throws-Og.wasm",  0},      {"throws-O2.wasm",  0},
        {"first-O0.wasm",   0},      {"first-Og.wasm",   0},      {"first-O2.wasm",   0},
    };
    enum { STOPS = 20000 };
    Region *mem = os_reserve((iz)1<<30);
    for (iz i = 0; i < countof(all); i++) {
        if (!load(c, all[i].guest)) {
            continue;
        }
        Arena         a      = newarena(mem);
        Slice<Passed> had    = {};
        Dbg          *d      = &c->dbg;
        i32           n      = 0;
        i32           missed = 0;
        i32           last   = 0;
        ready(c, 0, all[i].in);
        startin(c);
        for (; n < STOPS; n++) {
            GuestStatus s = settle(c);
            if (s.state != GUEST_STOPPED) {
                break;
            }
            do {
                DbgPlace *p = newline(d, &had, &a);
                missed += !!p;
                if (p && p->line!=last) {
                    Str f = basename(d->src.files[p->file].path);
                    printf("      %s %.*s:%d at %06x\n", all[i].guest, (int)f.len,
                           (char *)f.data, p->line, p->at);
                    last = p->line;
                }
            } while (rungo(&c->run, GO_INTO));
        }
        printf("    %s: %d steps, %d missed\n", all[i].guest, n, missed);
        check(!missed);
        runclose(&c->run);
    }
    os_release(mem);
}

struct Visits {   // of a line of visits.cpp
    i32 line;
    i32 want;     // as it says there, //@N
    b32 direct;   // steps over the lines of what main calls come as often
};

// The lines that have it at a level: without a dash if that is optimized, and
// with a plus if it is by more than -Og.
static Slice<Visits> visitsof(Arena *a, i32 level)
{
    Slice<Visits> r    = {};
    Str           text = readfile(a, TESTS "/guests/visits.cpp");
    for (i32 line = 1; text.len; line++) {
        Cut l    = cut(text, '\n');
        Str tag  = trim(l.head);
        iz  at   = find(tag, "//@");
        tag      = at<0 ? Str{} : cuthead(tag, at+3);
        text     = l.tail;
        b32 dash = startswith(tag, "-");
        b32 plus = tag.len && tag[tag.len-1]=='+';
        tag      = cuthead(tag, dash);
        Int n    = parseint(takehead(tag, tag.len-plus));
        if (n.ok && !(dash && level) && (plus || level<2)) {
            r = push(a, r, Visits{line, (i32)n.val, 0});
        }
    }
    return r;
}

// A breakpoint stops as often as its line runs, and so do steps over the lines
// of a function, however optimized. But they are over a line's copies at once,
// and come back to the first of several that are one statement.
static void testvisits(Con *c)
{
    static struct { char const *guest; i32 level; iz lines; } all[] = {
        {"visits-O0.wasm",   0, 50}, {"visits-Og.wasm",   1, 40}, {"visits-O2.wasm",   2, 6},
        {"visits-O0ub.wasm", 0, 50}, {"visits-Ogub.wasm", 1, 40}, {"visits-O2ub.wasm", 2, 6},
    };
    enum { STOPS = 5000 };
    Region *mem = os_reserve((iz)1<<30);
    for (iz i = 0; i < countof(all); i++) {
        if (!load(c, all[i].guest)) {
            continue;
        }
        Arena         a   = newarena(mem);
        Dbg          *d   = &c->dbg;
        i32           bad = 0;
        Slice<Visits> lines = visitsof(&a, all[i].level);
        for (iz k = 0; k < lines.len; k++) {
            Visits  *v = &lines[k];
            DbgPoint p = pointat(d, "visits.cpp", v->line);
            i32      n = 0;
            ready(c);
            runpoints(&c->run, {&p, 1, 1});
            start(c);
            for (; settle(c).state==GUEST_STOPPED && n<STOPS; n++) {
                Arena           t = a;
                Slice<DbgFrame> f = dbgframes(d, &t);
                v->direct = f.len>1 && f[1].name=="main" && f[0].name!="turns" &&
                            f[0].name!="lines";
                rungo(&c->run, GO_ON);
            }
            if (p.line!=v->line || n!=v->want) {
                printf("      %s:%d stops %d times at %d, not %d\n", all[i].guest, v->line, n,
                       p.line, v->want);
                bad++;
            }
        }

        i32 *count = alloc<i32>(&a, 1<<12);
        i32  steps = 0;
        ready(c);
        startin(c);
        for (; settle(c).state==GUEST_STOPPED && steps<STOPS; steps++) {
            Arena           t   = a;
            Slice<DbgFrame> f   = dbgframes(d, &t);
            b32             top = f[0].name == "main";
            count[f[0].line & (i32)((1<<12)-1)] += !top;
            rungo(&c->run, top ? GO_INTO : GO_OVER);
        }
        for (iz k = 0; k < lines.len; k++) {
            Visits *v = &lines[k];
            if (v->direct && count[v->line]!=v->want) {
                printf("      %s:%d is stepped on %d times, not %d\n", all[i].guest, v->line,
                       count[v->line], v->want);
                bad++;
            }
        }
        printf("    %s: %d lines, %d steps, %d wrong\n", all[i].guest, (i32)lines.len, steps, bad);
        check(!bad && lines.len>=all[i].lines && steps>80);
        runclose(&c->run);
    }
    os_release(mem);
}

// The same with the threads' steps mixed up.
static void testjitter(Con *c)
{
    jitters = 40;
    testwalks(c, nwalks/6);
    jitters = 0;
}


// One at a time

// A breakpoint set at the very instruction where the guest was paused for
// it stops it there, once.
static i64 herest;                  // where to pause it

static int onhere(void *ctx, swashm_DebugEvent *e, int pause)
{
    Con *c = conof(ctx);
    swashm_DebugFrame f = {};
    swashm_debugframes(e->exec, &f, 1);
    b32 here = f.frame.offset==herest && !c->way;
    if (here && !pause) {           // as if it came just now
        c->way = 1;
        guestpause(c->run.guest);
        pause = 1;
    }
    i32 r = dbgevent(&c->dbg, e, pause);
    swashm_debugpause(e->exec);
    return r;
}

static void onherebegin(void *ctx, swashm_Exec *x)
{
    runbegin(ctx, x);
    swashm_debugpause(x);           // the first of them
}

static void testhere(Con *c)
{
    load(c, "session-O0.wasm");
    DbgPoint first = pointat(&c->dbg, "session.cpp", 56);
    i32 count[3] = {};
    for (i32 k = 0; k < 3; k++) {
        // On the instruction, on its line, or on none
        ready(c, 0, "40\n");
        GuestConfig conf = runconfig(&c->run);
        conf.onevent = onhere;
        conf.onbegin = onherebegin;
        guestconfig(c->run.guest, &conf);
        DbgPlace *p = 0;
        for (iz i = 0; !p && i<c->dbg.places.len; i++) {
            DbgPlace *q = &c->dbg.places[i];
            p = q->line==first.line && q->file==first.file && q->flags&PLACE_BREAK ? q : 0;
        }
        herest = p->at;
        c->way = 0;
        runpoints(&c->run, {});
        start(c);
        for (;;) {
            GuestStatus s = gueststatus(c->run.guest);
            if (s.state==GUEST_STOPPED || s.state==GUEST_IDLE) {
                break;
            }
            waitfor(c->changed, 100);
        }
        check(gueststatus(c->run.guest).state==GUEST_STOPPED && c->dbg.halt==HALT_PAUSE);
        check(c->dbg.frames[0].frame.offset == herest);
        DbgPoint t = {};
        t.id = REAL;
        if (k == 0) {
            t.at = herest;
        } else if (k == 1) {
            t.file = first.file;
            t.line = first.line;
        }
        runpoints(&c->run, {&t, 1, 1});
        for (GuestStatus s = settle(c); s.state==GUEST_STOPPED; s = settle(c)) {
            count[k]++;
            check(c->dbg.halt==HALT_BREAK && c->dbg.frames[0].frame.offset==herest);
            rungo(&c->run, GO_ON);
        }
    }
    printf("    stops: %d on the instruction, %d on its line, %d without\n", count[0], count[1],
           count[2]);
    check(count[0]==7 && count[1]==7 && !count[2]);     // each turn of the loop
    c->way = 0;
    runclose(&c->run);
}

// A step by line over a call that waits for input, with pauses in the wait:
// quiet ones, which change breakpoints, and one of the user's.
static void testwaits(Con *c)
{
    static char const *guests[] = {"session-O0.wasm", "session-O2.wasm", "session-Og.wasm"};
    for (iz i = 0; i < countof(guests); i++) {
        load(c, guests[i]);
        i32 line[2] = {};
        for (i32 k = 0; k < 4; k++) {
            ready(c);
            DbgPoint p = pointat(&c->dbg, "session.cpp", 63);
            runpoints(&c->run, {&p, 1, 1});
            start(c);
            GuestStatus s = settle(c);
            check(at(c, s, HALT_BREAK, "main", 63));
            runpoints(&c->run, {});
            rungo(&c->run, GO_OVER);
            s = settle(c, 20000, WAIT_INPUT);
            check(s.state==GUEST_RUNNING && s.waits==WAIT_INPUT);
            for (i32 n = 0; n < k*20; n++) {
                DbgPoint odd = pointat(&c->dbg, "session.cpp", 24, DECLINED);
                runpoints(&c->run, {&odd, n%2, 1});
                while (c->run.edited) {
                    waitfor(c->changed, 100);
                    runlook(&c->run);
                }
            }
            if (k == 3) {           // and the user has a look, then steps on
                runpause(&c->run);
                s = settle(c);
                check(s.state==GUEST_STOPPED && s.why==STOP_WAIT && c->dbg.halt==HALT_PAUSE);
                check(s.writable && c->dbg.depth>5 && c->dbg.frames[0].frame.funcidx<0);
                check(runlook(&c->run).state == GUEST_STOPPED);    // it stays so
                rungo(&c->run, GO_OVER);
                settle(c, 20000, WAIT_INPUT);
                runpoints(&c->run, {});     // and nobody sees this again
                s = settle(c, 20000, WAIT_INPUT);
                check(s.state==GUEST_RUNNING && s.waits==WAIT_INPUT);
            }
            guestwrite(c->run.guest, swashm_str("12\n"), 0);
            s = settle(c);
            Arena a = newarena(work);
            Slice<DbgFrame> f = dbgframes(&c->dbg, &a);
            check(s.state==GUEST_STOPPED && c->dbg.halt==HALT_STEP && f.len && f[0].name=="main");
            line[!!k] = line[!!k] ? line[!!k] : f[0].line;
            check(f[0].line == line[!!k]);
        }
        printf("    %s: ends at line %d\n", guests[i], line[1]);
        check(line[0]>63 && line[0]==line[1]);
        runclose(&c->run);
    }
}

// A pause by the user while a step is under way, and then each way to go on.
static void testpause(Con *c)
{
    static char const *guests[] = {"session-O0.wasm", "session-O2.wasm", "session-Og.wasm"};
    for (iz i = 0; i < countof(guests); i++) {
        load(c, guests[i]);
        i32 in = 0;
        for (i32 how = GO_ON; how <= GO_ASWAS; how++) {
            ready(c, 0, "2000000000\n");        // work is without end
            DbgPoint p = pointat(&c->dbg, "session.cpp", 66);
            runpoints(&c->run, {&p, 1, 1});
            start(c);
            GuestStatus s = settle(c);
            check(at(c, s, HALT_BREAK, "main", 66));
            runpoints(&c->run, {});
            i64 depth = c->dbg.depth;
            b32 in1   = 0;
            rungo(&c->run, GO_OVER);
            do {                        // until it is in work itself
                nap(1);
                runpause(&c->run);
                s = settle(c);
                if (s.state!=GUEST_STOPPED || c->dbg.halt!=HALT_PAUSE) {
                    break;
                }
                Arena a = newarena(work);
                in1 = dbgframes(&c->dbg, &a)[0].name == "work";
            } while (!in1 && !rungo(&c->run, GO_ASWAS));
            check(in1 && s.state==GUEST_STOPPED && c->dbg.halt==HALT_PAUSE &&
                  c->dbg.depth==depth+1);
            check(c->dbg.step.how);     // it may still go on
            rungo(&c->run, how);
            if (how==GO_ON || how==GO_OUT || how==GO_OUT1 || how==GO_ASWAS) {
                nap(2);                 // on, until the function returns
                s = gueststatus(c->run.guest);
                in += s.state == GUEST_RUNNING;
                if (s.state != GUEST_RUNNING) {
                    printf("         state %d, halt %d after %d\n", s.state, c->dbg.halt, how);
                }
                check(s.state == GUEST_RUNNING);
                check(runkill(&c->run, 20000));
            } else {
                s = settle(c);
                b32 deep = how==GO_INTO || how==GO_INTO1;
                check(s.state==GUEST_STOPPED && c->dbg.halt==HALT_STEP &&
                      (c->dbg.depth==depth+1 || (deep && c->dbg.depth==depth+2)));
            }
        }
        check(in == 4);
        runclose(&c->run);
    }
}

// A step out of a function, and one over the call of it, last until its own
// variable ends it, with what else is done meanwhile. On a machine that is
// busy, less is, so then it takes more of them.
static void testlong(Con *c)
{
    enum { STEPS = SLOW>1 ? 3 : 6, QUIET = SLOW>1 ? 4 : 30 };
    static char const *guests[] = {"session-O0.wasm", "session-O2.wasm", "session-Og.wasm"};
    static i32 hows[] = {GO_OVER, GO_OUT, GO_OVER1, GO_OUT1};
    jitters = 20;
    for (iz i = 0; i < countof(guests); i++) {
        load(c, guests[i]);
        for (iz k = 0; k < countof(hows); k++) {
            b32 out = hows[k]==GO_OUT || hows[k]==GO_OUT1;
            i64 depth = 0;
            i64 where = 0;
            i64 quiet = 0;
            for (i32 n = 0; n<STEPS || (quiet<=QUIET && n<10*STEPS); n++) {
                ready(c, 0, SLOW>1 ? "40000\n" : "400000\n");
                DbgPoint p = pointat(&c->dbg, "session.cpp", out ? 46 : 66);
                runpoints(&c->run, {&p, 1, 1});
                start(c);
                GuestStatus s = settle(c);
                check(s.state==GUEST_STOPPED && c->dbg.halt==HALT_BREAK);
                runpoints(&c->run, {});
                for (i32 j = 0; hows[k]==GO_OVER1 && j<50; j++) {   // to the call
                    i64 pc = c->dbg.frames[0].frame.offset;
                    if (c->dbg.wasm[(iz)pc] == 0x10) {
                        break;
                    }
                    rungo(&c->run, GO_OVER1);
                    settle(c);
                }
                c->quiet = 0;
                rungo(&c->run, hows[k]);
                u64 rng = (u64)n + 1;
                for (i32 j = 0; n && j<200 && !runidle(&c->run); j++) {
                    DbgPoint odd = pointat(&c->dbg, "session.cpp", 18+rnd(&rng, 30), DECLINED);
                    runpoints(&c->run, {&odd, rnd(&rng, 2), 1});
                    for (f64 end = msnow()+rnd(&rng, 100)*.001; msnow() < end;) {}
                    if (gueststatus(c->run.guest).state==GUEST_STOPPED &&
                            c->dbg.halt==HALT_PAUSE) {
                        c->quiet++;
                        runlook(&c->run);
                    }
                }
                s = settle(c, 60000);
                quiet += c->quiet;
                check(s.state==GUEST_STOPPED && c->dbg.halt==HALT_STEP);
                i64 pc = s.state==GUEST_STOPPED ? c->dbg.frames[0].frame.offset : 0;
                depth = n ? depth : c->dbg.depth;
                where = n ? where : pc;
                check(pc==where && c->dbg.depth==depth);
            }
            printf("    %s, step %d: ends at 0x%llx, depth %d, past %lld quiet pauses\n",
                   guests[i], hows[k], (long long)where, (int)depth, (long long)quiet);
            check(quiet > QUIET);
        }
        runclose(&c->run);
    }
    jitters = 0;
}

// Breakpoints that change while the guest is held in the hook, at a throw,
// and each way to go on from there.
static void testthrow(Con *c)
{
    static char const *guests[] = {"session-O0.wasm", "session-O2.wasm", "session-Og.wasm"};
    for (iz i = 0; i < countof(guests); i++) {
        load(c, guests[i]);
        for (i32 how = GO_ON; how <= GO_OUT1; how++) {
            ready(c, "x", "300\n");
            c->dbg.throws = THROWS_ALL;
            runpoints(&c->run, {});
            start(c);
            GuestStatus s = settle(c);
            check(at(c, s, HALT_THROW, "check", 25) && s.event &&
                  s.event->event==SWASHM_EV_THROW && !s.writable);
            DbgPoint p = pointat(&c->dbg, "session.cpp", 36);   // in its handler
            runpoints(&c->run, {&p, 1, 1});
            rungo(&c->run, how);
            s = settle(c);
            Arena a = newarena(work);
            Slice<DbgFrame> f = dbgframes(&c->dbg, &a);
            iz k = 0;
            for (; k<f.len && !f[k].own; k++) {}
            check(s.state==GUEST_STOPPED && k<f.len && f[k].name=="guarded");
            if (how == GO_ON) {
                check(at(c, s, HALT_BREAK, "guarded", 36));
            } else {
                check(c->dbg.halt==HALT_STEP || c->dbg.halt==HALT_BREAK);
            }
            check(gueststatus(c->run.guest).writable);
            // The second is caught by nothing: it can only end
            c->dbg.throws = THROWS_UNCAUGHT;
            runpoints(&c->run, {});
            rungo(&c->run, GO_ON);
            s = settle(c);
            check(at(c, s, HALT_THROW, "check", 25) && !s.writable);
            rungo(&c->run, how);
            s = settle(c);
            check(s.state==GUEST_IDLE && s.why==END_FAULT && s.result.status==SWASHM_EXCEPTION);
        }
        runclose(&c->run);
    }
}

// Out of a function whose call a loop follows at once, in optimized code,
// one that begins an inlined function: to the line that calls that.
static void testreturn(Con *c)
{
    static char const *guests[] = {"loops-O0.wasm", "loops-O2.wasm", "loops-Og.wasm"};
    static i32 hows[] = {GO_OVER, GO_INTO, GO_OUT};
    for (iz i = 0; i < countof(guests); i++) {
        for (iz k = 0; k < countof(hows); k++) {
            load(c, guests[i]);
            ready(c);
            DbgPoint p = pointat(&c->dbg, "loops.cpp", 18);
            runpoints(&c->run, {&p, 1, 1});
            start(c);
            check(at(c, settle(c), HALT_BREAK, "ping", 18));
            rungo(&c->run, hows[k]);
            check(at(c, settle(c), HALT_STEP, "main", 28));
            rungo(&c->run, GO_OVER);
            check(at(c, settle(c), HALT_STEP, "main", 29));
            runclose(&c->run);
        }
    }
}

// Steps from a throw, which any of the frames may catch: to where it lands,
// a destructor's on its way too, and not on until the program is over.
static void testunwind(Con *c)
{
    static struct { char const *guest; i32 how; char const *lines; } falls[] = {
        {"throws-O0.wasm", GO_OVER, "21 34 35 36"},
        {"throws-O0.wasm", GO_INTO, "21 4 21 34 35"},
        {"throws-O0.wasm", GO_OUT,  "21 34 43"},
        {"throws-O2.wasm", GO_OVER, "21 34 36 37"},
        {"throws-O2.wasm", GO_INTO, "21 4 34 36"},
        {"throws-O2.wasm", GO_OUT,  "21 34 43"},
    };
    for (iz i = 0; i < countof(falls); i++) {
        for (i32 way = 0; way < 2; way++) {     // and stopped at the throw
            load(c, falls[i].guest);
            ready(c);
            c->dbg.throws = THROWS_UNCAUGHT;
            DbgPoint p = pointat(&c->dbg, "throws.cpp", 11);
            runpoints(&c->run, {&p, 1, 1});
            start(c);
            GuestStatus s = settle(c);
            check(at(c, s, HALT_BREAK, "thrower", 11));
            runpoints(&c->run, {});
            c->dbg.throws = way ? THROWS_ALL : THROWS_UNCAUGHT;
            for (Str rest = strof(falls[i].lines); rest.len;) {
                Cut k = cut(rest, ' ');
                rest = k.tail;
                rungo(&c->run, falls[i].how);
                s = settle(c);
                if (s.state==GUEST_STOPPED && c->dbg.halt==HALT_THROW) {
                    rungo(&c->run, falls[i].how);
                    s = settle(c);
                }
                Arena a = newarena(work);
                Slice<DbgFrame> f = s.state==GUEST_STOPPED ? dbgframes(&c->dbg, &a) : Slice<DbgFrame>{};
                i32 line = f.len ? f[0].line : 0;
                if (line != (i32)parseint(k.head).val) {
                    printf("         %s, step %d: %d, not %.*s\n", falls[i].guest, falls[i].how,
                           line, (int)k.head.len, (char *)k.head.data);
                }
                check(c->dbg.halt==HALT_STEP && line==(i32)parseint(k.head).val);
            }
            c->dbg.throws = THROWS_UNCAUGHT;
            runclose(&c->run);
        }
    }
}

// Conditions, asked on the guest's thread with the frames there.
static i32 turn;

static b32 onturn(Con *, DbgPoint *p)
{
    return p->id==REAL && ++turn==5;
}

static void testcount(Con *c)
{
    load(c, "session-O2.wasm");
    ready(c, 0, "40\n");
    c->when = onturn;
    turn    = 0;
    DbgPoint p = pointat(&c->dbg, "session.cpp", 46);
    runpoints(&c->run, {&p, 1, 1});
    start(c);
    GuestStatus s = settle(c);
    check(at(c, s, HALT_BREAK, "work", 46) && turn==5 && c->dbg.haltpoint==REAL);
    volatile i64 *sites = &c->sites;
    i64 had = *sites;
    rungo(&c->run, GO_ON);
    s = settle(c);
    check(s.state==GUEST_IDLE && turn==40 && *sites-had<200);
    c->when = 0;
    runclose(&c->run);
}

// An end by force at any moment, of a guest that steps by line, and a run
// anew, which stops where the first did.
static void testkill(Con *c)
{
    static char const *guests[] = {"session-O0.wasm", "session-O2.wasm"};
    static i32 hows[] = {GO_ON, GO_OVER, GO_INTO, GO_OUT, GO_OVER1, GO_INTO1, GO_OUT1};
    jitters = 20;
    for (iz i = 0; i < countof(guests); i++) {
        load(c, guests[i]);
        u64 rng  = 1;
        i32 bad  = 0;
        i32 seen[4] = {};
        i64 where = 0;
        f64 beg  = msnow();
        for (i32 n = 0; n < 400; n++) {
            ready(c, 0, n%3 ? "2000000000\n" : 0);
            DbgPoint p = pointat(&c->dbg, "session.cpp", 53);
            runpoints(&c->run, {&p, 1, 1});
            start(c);
            GuestStatus s = settle(c);
            i64 pc = s.state==GUEST_STOPPED ? c->dbg.frames[0].frame.offset : 0;
            where = where ? where : pc;
            bad  += s.state!=GUEST_STOPPED || c->dbg.halt!=HALT_BREAK || pc!=where;
            for (i32 k = rnd(&rng, 12); k; k--) {
                s = gueststatus(c->run.guest);
                switch (rnd(&rng, 5)) {
                case 0: runpause(&c->run);                    break;
                case 1: runpoints(&c->run, {&p, rnd(&rng, 2), 1}); break;
                case 2:                         // though it may be running
                    for (i32 j = 0; j < 50; j++) {
                        rungo(&c->run, GO_INTO);
                    }
                    break;
                default:
                    s = runlook(&c->run);
                    if (s.state == GUEST_STOPPED) {
                        bad += !c->dbg.halt || c->dbg.depth!=swashm_debugframes(s.exec, 0, 0);
                        rungo(&c->run, hows[rnd(&rng, countof(hows))]);
                    }
                }
                for (f64 end = msnow()+rnd(&rng, 60)*.001; msnow() < end;) {}
            }
            seen[gueststatus(c->run.guest).state]++;
            bad += !runkill(&c->run, 20000);
            bad += c->dbg.halt || c->dbg.inst || c->dbg.frames.len;
        }
        printf("    %s: 400 ends in %.1f s: %d as it ran, %d stopped, %d idle; %d problems\n",
               guests[i], (msnow()-beg)/1000, seen[GUEST_RUNNING], seen[GUEST_STOPPED],
               seen[GUEST_IDLE], bad);
        check(!bad && seen[GUEST_RUNNING]>20 && seen[GUEST_STOPPED]>20);
        runclose(&c->run);
    }
    jitters = 0;
}

// The Dbg's memory may go once runclose has returned, though the guest was
// given up as one of the debugger's functions was at work, and a guest that
// can't be ended yet isn't the window's.
static i32 slowstate;               // 1 as onslow is at work, 2 as it may end, 3 past it

static b32 onslow(Con *, DbgPoint *)
{
    __atomic_store_n(&slowstate, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&slowstate, __ATOMIC_SEQ_CST) == 1) {
        nap(0);
    }
    for (f64 end = msnow()+30; msnow() < end;) {}
    __atomic_store_n(&slowstate, 3, __ATOMIC_SEQ_CST);
    return 1;
}

static void testclose(Con *c)
{
    for (i32 k = 0; k < 3; k++) {
        load(c, "session-O0.wasm");
        ready(c, 0, "40\n");
        c->when = onslow;
        __atomic_store_n(&slowstate, 0, __ATOMIC_SEQ_CST);
        DbgPoint p = pointat(&c->dbg, "session.cpp", 53);
        runpoints(&c->run, {&p, 1, 1});
        start(c);
        while (!__atomic_load_n(&slowstate, __ATOMIC_SEQ_CST)) {
            nap(0);
        }
        f64 beg = msnow();
        if (k) {
            check(!runkill(&c->run, 0));
            GuestStatus s = gueststatus(c->run.guest);
            check(s.state==GUEST_RUNNING);      // so the Dbg isn't ours
            check(!rungo(&c->run, GO_ON));
        }
        __atomic_store_n(&slowstate, 2, __ATOMIC_SEQ_CST);
        if (k == 2) {
            check(runkill(&c->run, 20000));     // in time, now
        }
        runclose(&c->run, 0);
        printf("    closed in %.1f ms\n", msnow()-beg);
        check(__atomic_load_n(&slowstate, __ATOMIC_SEQ_CST) == 3);
        c->when = 0;
    }
}

// A guest that is to die, but hasn't yet, never looks stopped, since what it
// has of the debugger's isn't the window's. It was in a wait, or stopped.
static void testdying(Con *c)
{
    load(c, "session-O0.wasm");
    jitters = 60;
    for (i32 k = 0; k < 2; k++) {
        i32 late = 0;
        i32 bad  = 0;
        for (i32 n = 0; n < 300; n++) {
            ready(c);
            DbgPoint p = pointat(&c->dbg, "session.cpp", 53);
            runpoints(&c->run, {&p, k, 1});
            start(c);
            GuestStatus s = settle(c, 20000, WAIT_INPUT);
            bad += k ? s.state!=GUEST_STOPPED : s.waits!=WAIT_INPUT;
            if (!runkill(&c->run, 0)) {
                late++;
                do {
                    s = gueststatus(c->run.guest);
                    bad += s.state == GUEST_STOPPED;
                } while (s.state!=GUEST_IDLE && s.state!=GUEST_LOADED);
            }
            bad += !runkill(&c->run, 20000);
        }
        printf("    %s: 300 ends, %d of them late, %d wrong\n", k ? "stopped" : "waiting",
               late, bad);
        check(!bad && late>20);
    }
    jitters = 0;
    runclose(&c->run);
}

// Breakpoints on instructions leave no mark behind.
static void testmarks(Con *c)
{
    load(c, "session-O0.wasm");
    ready(c, 0, "40\n");
    DbgPoint p = pointat(&c->dbg, "session.cpp", 53);
    runpoints(&c->run, {&p, 1, 1});
    start(c);
    settle(c);
    Dbg *d = &c->dbg;
    static DbgPoint many[POINTS];
    i32 bad = 0;
    for (i32 round = 0; round < 4; round++) {
        iz  n  = 0;
        i64 at = p.line;
        for (at = swashm_debugsite(d->module, round*37); at>=0 && n<POINTS && round<3;
                at = swashm_debugsite(d->module, (iz)at+1+round)) {
            many[n].at = at;
            many[n].id = DECLINED;
            n++;
        }
        runpoints(&c->run, {many, n, POINTS});
        i32 marks = 0;
        for (at = swashm_debugsite(d->module, 0); at >= 0; at = swashm_debugsite(d->module, (iz)at+1)) {
            marks += !!(swashm_debugmark(d->inst, (iz)at, -1) & ((i32)MARK_ADDR|(i32)SWASHM_MARK_BREAK));
        }
        bad += marks != n;
    }
    check(!bad);

    // A step by line marks its function's first instruction, and the one
    // after the call of it. A breakpoint on either is still there after
    for (i32 k = 0; k < 2; k++) {
        ready(c, 0, "40\n");
        i64 at = 0;
        swashm_DebugInfo m = swashm_debuginfo(d->module);
        for (i32 i = m.nfuncimports; i < m.nfuncs; i++) {
            swashm_DebugFunc f = swashm_debugfunc(d->module, i);
            at = find(fromswashm(f.name), "work")>=0 ? f.start : at;
        }
        p = pointat(d, "session.cpp", k ? 46 : 45);
        runpoints(&c->run, {&p, 1, 1});
        start(c);
        settle(c);
        if (k) {
            at = d->frames[1].frame.offset;
            at = swashm_debugsite(d->module, (iz)at+1);
        }
        DbgPoint one = {};
        one.at = at;
        one.id = REAL;
        runpoints(&c->run, {&one, 1, 1});
        for (i32 i = 0; i < 3; i++) {
            rungo(&c->run, GO_OVER);
            settle(c);
        }
        i32 marks = swashm_debugmark(d->inst, (iz)at, -1);
        check(at>0 && marks==((i32)MARK_ADDR|(i32)SWASHM_MARK_BREAK));
        rungo(&c->run, GO_ON);
        GuestStatus s = settle(c);
        if (k) {
            check(s.state==GUEST_STOPPED && d->halt==HALT_BREAK && d->frames[0].frame.offset==at);
        } else {
            check(s.state == GUEST_IDLE);   // work is called once
        }
    }
    runclose(&c->run);
}

// Swashm's own steps, to the next statement, through frames that have none:
// from one that returns to such, and from a host function that one called.
// Pauses that nobody asked for are to change nothing, whether there is one
// as it goes on, or one at each site, where the debugger then sees all.
static void testraw(Con *c)
{
    static struct { char const *call; char const *from; i32 how; char const *want; } raws[] = {
        {"top",  "leaf", SWASHM_STEP_OVER, "leaf"},     // its second instruction,
        {"top",  "leaf", SWASHM_STEP_OVER, "other"},    // then from there
        {"top",  "leaf", SWASHM_STEP_OUT,  "top"},
        {"top2", 0,      SWASHM_STEP_OVER, "top2"},     // from the host's
        {"top2", 0,      SWASHM_STEP_OUT,  "top2"},
        {"top2", 0,      SWASHM_STEP_INTO, "other"},
    };
    load(c, "raw.wasm");
    Dbg             *d = &c->dbg;
    swashm_DebugInfo m = swashm_debuginfo(d->module);
    for (i32 stale = 0; stale < 3; stale++) {
        for (iz i = 0; i < countof(raws); i++) {
            ready(c);
            DbgPoint p = {};
            p.id = REAL;
            for (i32 k = m.nfuncimports; k < m.nfuncs; k++) {
                swashm_DebugFunc f = swashm_debugfunc(d->module, k);
                b32 is = raws[i].from && fromswashm(f.name)==strof(raws[i].from);
                p.at = is ? f.start : p.at;
            }
            runpoints(&c->run, {&p, !!p.at, 1});
            c->way = stale==2 ? WAY_STALE : 0;
            Str name = strof(raws[i].call);
            runcall(&c->run, swashm_exportindex(d->module, {name.data, name.len}), 0, 0);
            GuestStatus s = settle(c);
            check(s.state==GUEST_STOPPED && d->halt==(p.at ? HALT_BREAK : HALT_IMPORT));
            for (i32 k = m.nfuncimports; k < m.nfuncs; k++) {
                swashm_DebugFunc f = swashm_debugfunc(d->module, k);
                Str n = fromswashm(f.name);
                for (iz at = f.start; n!="lib" && n!="held" && at>=0 && at<f.body+f.size;
                        at = swashm_debugsite(d->module, at+1)) {
                    swashm_debugmark(d->inst, at, SWASHM_MARK_STMT);
                }
            }
            i32 steps = i==1 ? 3 : 1;   // past leaf's other instruction and its end
            for (i32 k = 0; k<steps && s.state==GUEST_STOPPED; k++) {
                dbggo(d, newarena(work), GO_ON);
                dbgarm(d, raws[i].how, SWASHM_MARK_STMT);
                if (stale) {
                    swashm_debugpause(d->exec);
                }
                guestgo(c->run.guest);
                s = settle(c);
            }
            check(s.state==GUEST_STOPPED && d->halt==HALT_STEP &&
                  fromswashm(d->frames[0].frame.name)==strof(raws[i].want));
        }
    }
    c->way = 0;
    runclose(&c->run);
}

// What it costs.
static Str cond;

static b32 onnothing(Con *, DbgPoint *) { return 0; }

static b32 oncond(Con *c, DbgPoint *)   // what a condition takes: i == 0
{
    static Region *own;
    own = own ? own : os_reserve((iz)1<<28);
    Arena        a = newarena(own);
    Arena        s = carve(&a, (iz)8 << 20);
    Arena        t = carve(&a, (iz)8 << 20);
    Slice<DbgFrame> f = dbgframes(&c->dbg, &a);
    DwView       v = frameview(&c->dbg, &a, s, &f[0]);
    DwObj        o = dwfind(&v, &t, cond);
    Str        why = {};
    u64         is = dwinteger(&v, &o, &why);
    return !why.len && !is;
}

static void testcost(Con *c)
{
    static struct { char const *name; b32 (*when)(Con *, DbgPoint *); } whens[] = {
        {"no breakpoint", 0}, {"declined at once", onnothing}, {"with a condition", oncond},
    };
    load(c, "session-O0.wasm");
    f64 base = 0;
    i32 n    = 20000;
    for (iz i = 0; i < countof(whens); i++) {
        ready(c, 0, "20000\n");
        c->when = whens[i].when;
        cond    = "n";              // which is never 0
        DbgPoint p[] = {pointat(&c->dbg, "session.cpp", 66), pointat(&c->dbg, "session.cpp", 46)};
        c->when = 0;
        runpoints(&c->run, {p, 1, 1});
        start(c);
        settle(c);
        c->when = whens[i].when;
        runpoints(&c->run, {p+1, !!whens[i].when, 1});
        f64 beg = msnow();
        rungo(&c->run, GO_ON);
        GuestStatus s = settle(c, 60000);
        f64 took = msnow() - beg;
        base = i ? base : took;
        printf("    %-17s %.2f ms, %.2f us a hit\n", whens[i].name, took, (took-base)*1000/n);
        check(s.state == GUEST_IDLE);
        c->when = 0;
    }
    static struct { char const *name; i32 how; } hows[] = {
        {"by line", GO_INTO}, {"by instruction", GO_INTO1},
    };
    for (iz i = 0; i < countof(hows); i++) {
        ready(c, 0, "2000000000\n");
        DbgPoint p = pointat(&c->dbg, "session.cpp", 66);
        runpoints(&c->run, {&p, 1, 1});
        start(c);
        settle(c);
        runpoints(&c->run, {});
        f64 beg = msnow();
        i32 bad = 0;
        for (i32 k = 0; k < 5000; k++) {
            rungo(&c->run, hows[i].how);
            bad += settle(c).state!=GUEST_STOPPED || c->dbg.halt!=HALT_STEP;
        }
        printf("    a step %s: %.1f us\n", hows[i].name, (msnow()-beg)/5);
        check(!bad);
    }
    runclose(&c->run);
}

struct Test {
    char const *name;
    void (*fn)(Con *);
};

static Test tests[] = {
    {"session", testsession},
    {"raw",    testraw},
    {"here",   testhere},
    {"waits",  testwaits},
    {"pause",  testpause},
    {"throw",  testthrow},
    {"return", testreturn},
    {"unwind", testunwind},
    {"count",  testcount},
    {"marks",  testmarks},
    {"lines",  testlines},
    {"visits", testvisits},
    {"close",  testclose},
    {"dying",  testdying},
    {"long",   testlong},
    {"kill",   testkill},
    {"same",   testsame},
    {"jitter", testjitter},
    {"cost",   testcost},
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
    if (argc>2 && digit((u8)argv[argc-1][0])) {
        nwalks = (i32)parseint(strof(argv[--argc])).val;
    }
    for (iz i = 0; i < countof(tests); i++) {
        if (wanted(argc, argv, tests[i].name)) {
            f64 beg = msnow();
            printf("%s\n", tests[i].name);
            tests[i].fn(&con);
            con.way = 0;
            printf("    %.1f s\n", (msnow()-beg)/1000);
        }
    }
    printf("%d ok, %d failed\n", passed, failed);
    return !!failed;
}
