// run.cpp: a guest (guest.cpp) that is debugged by its source (steps.cpp)
//
// The joint of the two. guest.cpp has the threads and the stops, steps.cpp
// why the guest stops and how it goes on, and here the one calls the other:
// on the guest's thread by runconfig's functions, on the window's by the
// rest.
//
// The Dbg is the window's thread's only while the guest isn't running, so
// all that is here asks for that first. What the user changes as it runs is
// kept, and set at the next stop. For breakpoints that is a pause that
// nobody sees and that the step under way outlives (runpoints, runlook). It
// lasts until the window's thread looks, so that should be as it's told
// (onchange), and not only once a frame.
//
// What the guest throws the user is to see as it runs. So that is in a list
// of its own, under the guest's lock, and not only in the Dbg.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    RUN_POINTS = 4096,              // breakpoints
    RUN_THROWN = 512,               // different things thrown that are kept
};

struct RunThrown {
    Thrown what;
    u64    key;                     // the same for all that would show the same
    i64    count;                   // how often it was
    i64    first;                   // which of all that were thrown it was first,
    i64    n;                       //   from 1, and which it was last
};

struct RunList {                    // under the guest's lock
    i64       n;                    // thrown so far in this run
    iz        len;
    RunThrown all[RUN_THROWN];      // in no order: a new one takes the place
                                    //   of that last thrown the longest ago,
    i64       lost;                 // as so many have
    b32       told;                 // the window's thread was, and has yet to look
};

struct Run {
    Guest   *guest;
    Dbg     *dbg;
    Region  *work;                  // the window's thread's scratch
    Region  *info[7];               // the module's, for dbg
    RunList *thrown;
    i32      throws;                // atomic: THROWS_*, from the next one on
    b32      pausing;               // the user wants it to stop
    b32      edited;                // these are yet to be dbg's points:
    iz       npoints;
    DbgPoint lists[2][RUN_POINTS];  //   in the one that dbg doesn't have
    i32      list;
    void   (*onchange)(void *ctx);  // PostMessage, on the guest's thread
    void    *ctx;
};


// On the guest's thread

static void runbegin(void *ctx, swashm_Exec *x)
{
    dbgbegin(((Run *)ctx)->dbg, x);
}

static void runcalling(void *ctx, swashm_Instance *inst)
{
    dbgcalling(((Run *)ctx)->dbg, inst);
}

static u64 runkey(Thrown *t)
{
    i64 is[] = {t->kind, t->will, t->again, t->from.at, t->from.line, t->to.at, t->to.line};
    u64 r    = hash({(u8 *)is, sizeof(is)});
    r = r*31 ^ hash(brieftext(&t->type));
    r = r*31 ^ hash(brieftext(&t->what));
    return r*31 ^ hash(brieftext(&t->taken));
}

// Add what was thrown to the list. The window's thread is to be told, unless
// it was since it looked last, or will be of the stop.
static void runthrew(Run *r, b32 stops)
{
    Thrown  *t   = &r->dbg->thrown;
    u64      key = runkey(t);
    RunList *l   = r->thrown;
    guestlock(r->guest);
    iz at = 0;
    for (; at<l->len && l->all[at].key!=key; at++) {}
    if (at == RUN_THROWN) {
        at = 0;
        for (iz i = 1; i < l->len; i++) {
            at = l->all[i].n<l->all[at].n ? i : at;
        }
        l->all[at].key = 0;
        l->lost++;
    }
    RunThrown *e = &l->all[at];
    b32 again = at<l->len && e->key==key;
    e->n     = ++l->n;
    e->first = again ? e->first : e->n;
    e->count = again ? e->count+1 : 1;
    e->key   = key;
    e->what  = *t;
    l->len  += at == l->len;
    b32 tell = !l->told && !stops;
    l->told |= tell;
    guestunlock(r->guest);
    if (tell) {
        r->onchange(r->ctx);
    }
}

static int runevent(void *ctx, swashm_DebugEvent *e, int pause)
{
    Run *r = (Run *)ctx;
    i64  n = r->dbg->nthrown;
    if (e->event == SWASHM_EV_THROW) {
        r->dbg->throws = __atomic_load_n(&r->throws, __ATOMIC_RELAXED);
    }
    i32 kind = dbgevent(r->dbg, e, pause);
    if (r->dbg->nthrown != n) {
        runthrew(r, kind);
    }
    return kind;
}

static void runhost(void *ctx, int why)
{
    dbghost(((Run *)ctx)->dbg, why==STOP_IMPORT ? HALT_IMPORT : HALT_PAUSE);
}

static void runended(void *ctx)
{
    dbgended(((Run *)ctx)->dbg);
}

static void runchanged(void *ctx)
{
    Run *r = (Run *)ctx;
    r->onchange(r->ctx);
}

// A configuration for guestconfig, with the debugger's functions.
static GuestConfig runconfig(Run *r, GuestConfig c = {})
{
    c.onbegin  = runbegin;
    c.oncall   = runcalling;
    c.onevent  = runevent;
    c.onhost   = runhost;
    c.onend    = runended;
    c.onchange = runchanged;
    c.ctx      = r;
    return c;
}


// On the window's thread

static b32 runidle(Run *r)          // the Dbg is this thread's
{
    return gueststatus(r->guest).state != GUEST_RUNNING;
}

static void runset(Run *r)          // the breakpoints as the user has them
{
    r->edited = 0;
    r->list   = !r->list;
    dbgpoints(r->dbg, {r->lists[r->list], r->npoints, RUN_POINTS});
}

// Replace the breakpoints by these, or the first RUN_POINTS of them: at once,
// or at the next chance.
static void runpoints(Run *r, Slice<DbgPoint> points)
{
    r->npoints = points.len<RUN_POINTS ? points.len : RUN_POINTS;
    copybytes(r->lists[!r->list], points.data, r->npoints*(iz)sizeof(DbgPoint));
    r->edited = 1;
    if (runidle(r)) {
        runset(r);
    } else {
        guestpause(r->guest);
    }
}

// Go on from a stop (GO_*). HALT_* if it is at another at once.
static i32 rungo(Run *r, i32 how)
{
    if (gueststatus(r->guest).state != GUEST_STOPPED) {
        return HALT_NONE;
    } else if (r->edited) {
        runset(r);
    }
    i32 kind = dbggo(r->dbg, newarena(r->work), how);
    r->pausing = 0;
    if (!kind) {
        guestgo(r->guest);
    }
    return kind;
}

// Give it a moment to stop again or to end, so that nobody need see that it
// ran: most steps take no longer.
static void runwait(Run *r)
{
    enum : i32 { MS = 50 };
    guestwait(r->guest, MS);
}

static void runpause(Run *r)
{
    r->pausing = 1;
    guestpause(r->guest);
}

// The guest's state, for each onchange. If it's stopped, dbg says why, and
// that is for the user to see: a stop that was only for breakpoints to be
// set is over before this returns. By then it may have stopped again.
static GuestStatus runlook(Run *r)
{
    for (;;) {
        GuestStatus s = gueststatus(r->guest);
        if (s.state!=GUEST_RUNNING && r->edited) {
            runset(r);
        }
        if (s.state!=GUEST_STOPPED || r->dbg->halt!=HALT_PAUSE || r->pausing ||
                rungo(r, GO_ASWAS)) {
            return s;
        }
    }
}

static void runthrows(Run *r, i32 how)  // which throws are to stop it (THROWS_*)
{
    __atomic_store_n(&r->throws, how, __ATOMIC_RELAXED);
}

// The window's copy of what was thrown.
struct RunSeen {
    i64        run;                 // in which of all runs, of any module
    i64        n;
    i64        lost;
    iz         len;
    RunThrown *sorted[RUN_THROWN];  // as they came first, so that none moves
    RunThrown *last;                // the one thrown last, or null
    RunThrown  all[RUN_THROWN];
};

static b32 runlessthrown(RunThrown **a, RunThrown **b)
{
    return (*a)->first < (*b)->first;
}

// Both of these, as another run is about to begin, or another module's first.
static void runclear(Run *r, RunSeen *seen)
{
    RunList *l = r->thrown;
    guestlock(r->guest);
    l->n    = 0;
    l->len  = 0;
    l->lost = 0;
    l->told = 0;
    guestunlock(r->guest);
    seen->run++;
    seen->n    = 0;
    seen->len  = 0;
    seen->lost = 0;
    seen->last = 0;
}

static b32 runthrown(Run *r, RunSeen *seen, Arena scratch)  // whether there is anything new
{
    RunList *l = r->thrown;
    guestlock(r->guest);
    b32 is = l->n != seen->n;
    seen->last = is ? 0 : seen->last;
    for (iz i = 0; i<l->len && is; i++) {
        if (l->all[i].n > seen->n) {
            seen->all[i] = l->all[i];
        }
        seen->sorted[i] = &seen->all[i];
        seen->last      = seen->all[i].n==l->n ? &seen->all[i] : seen->last;
    }
    seen->n    = l->n;
    seen->lost = l->lost;
    seen->len  = l->len;
    l->told    = 0;
    guestunlock(r->guest);
    if (is) {
        sort(seen->sorted, seen->len, runlessthrown, scratch);
    }
    return is;
}

static b32 runcall(Run *r, iz exp, swashm_Val *args, i32 nargs)  // an export (guestcall)
{
    i32 state = gueststatus(r->guest).state;
    if (state!=GUEST_LOADED && state!=GUEST_IDLE) {
        return 0;
    } else if (r->edited) {
        runset(r);
    }
    r->pausing = 0;
    return guestcall(r->guest, exp, args, nargs);
}

// End it (guestkill): 0 if that takes longer, and then the Dbg isn't this
// thread's yet.
static b32 runkill(Run *r, i32 ms)
{
    if (!guestkill(r->guest, ms)) {
        return 0;
    }
    dbgdropped(r->dbg);
    r->pausing = 0;
    return 1;
}

// Join them: all that the guest needs to run, with nothing known yet of its
// source.
static void runjoin(Run *r, Guest *g, Dbg *d)
{
    swashm_Module *m = guestmodule(g);
    r->guest   = g;
    r->dbg     = d;
    r->work    = os_reserve((iz)1<<30);
    r->info[0] = os_reserve((iz)1<<30);
    r->info[1] = os_reserve((iz)1<<30);
    r->info[2] = os_reserve((iz)1<<30);
    Arena a = newarena(r->info[0]);
    r->thrown      = alloc<RunList>(&a);
    d->module      = m;
    d->wasm        = dbgbytes(m);
    d->code        = linewalk(d->wasm);
    d->frames.data = alloc<swashm_DebugFrame>(&a, DBG_FRAMES);
    d->frames.cap  = DBG_FRAMES;
    d->work        = r->info[1];
    d->exn         = exncode(newarena(r->info[2]), m);
    d->sp          = globalnamed(m, "__stack_pointer");
}

static void runfree(Run *r)         // what it has, but for the guest
{
    for (iz i = 0; i < countof(r->info); i++) {
        if (r->info[i]) {
            os_release(r->info[i]);
        }
    }
    if (r->work) {
        os_release(r->work);
    }
    r->guest = 0;
}

// Free the guest, or leave it to its thread, which knows the Dbg no more.
static void runclose(Run *r, i32 ms = 1000)
{
    guestclose(r->guest, ms);
    runfree(r);
}

// Join them, and read the module's lines, functions, variables and places,
// for the guest that runs it. Any thread may do it before that. Why there
// are none, or null: without, steps are by instruction.
static Str runload(Run *r, Guest *g, Dbg *d)
{
    runjoin(r, g, d);
    swashm_Module *m = d->module;
    r->info[3] = os_reserve((iz)1<<30);
    Arena a = newarena(r->info[3]);

    LineInput in = {};
    in.code    = d->code.off;
    in.codelen = d->code.len;
    in.funcs   = linefuncs(&a, d->wasm, d->code);
    for (iz i = 0; i < swashm_customcount(m); i++) {
        swashm_Custom c = swashm_customat(m, i);
        linesection(&in, fromswashm(c.name), fromswashm(c.data));
    }

    LineSize ls = linesize(in.line.len, in.map.len);
    Region  *lw = os_reserve(ls.scratch);
    r->info[4] = os_reserve(ls.perm);
    Arena    lp = newarena(r->info[4]);
    d->src = lineinfo(&lp, newarena(lw), &in);
    d->src.funcs = in.funcs;        // though it has no lines
    os_release(lw);

    DwSize  ds = dwsize(&in);
    Region *dw = os_reserve(ds.scratch);
    r->info[5] = os_reserve(ds.perm);
    Arena   dp = newarena(r->info[5]);
    d->vars = dwindex(&dp, newarena(dw), &in, &d->src);
    os_release(dw);

    iz      most = dbgmost(&d->src, &d->vars, d->wasm);
    DbgSize ps   = dbgsize(most, &d->src, &d->vars);
    Region *pw   = os_reserve(ps.scratch);
    r->info[6] = os_reserve(ps.perm);
    Arena   pp   = newarena(r->info[6]);
    d->places = dbgplaces(&pp, newarena(pw), &d->src, &d->vars, m, most);
    d->scopes = dbgscopes(&pp, newarena(pw), &d->src, &d->vars, d->places);
    os_release(pw);
    return d->src.err.len ? d->src.err : d->vars.err;
}
