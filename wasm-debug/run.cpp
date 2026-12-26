// run.cpp: a guest (guest.cpp) that is debugged by its source (steps.cpp)
//
// The joint of the two, and the one file that knows both. guest.cpp has the
// threads and the stops, steps.cpp why the guest stops and how it goes on,
// and here the one calls the other: on the guest's thread by runconfig's
// functions, on the window's by the rest.
//
// The Dbg is the window's thread's only while the guest isn't running, so
// all that is here asks for that first. What the user changes as it runs is
// kept, and set at the next stop. For breakpoints that is a pause that
// nobody sees and that the step under way outlives (runpoints, runlook). It
// lasts until the window's thread looks, so that should be as it's told
// (onchange), and not only once a frame.
//
// This is free and unencumbered software released into the public domain.

enum : iz { RUN_POINTS = 256 };     // breakpoints

struct Run {
    Guest   *guest;
    Dbg     *dbg;
    Region  *work;                  // the window's thread's scratch
    Region  *info[4];               // the module's, for dbg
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

static int runevent(void *ctx, swashm_DebugEvent *e, int pause)
{
    return dbgevent(((Run *)ctx)->dbg, e, pause);
}

static void runhost(void *ctx, int why)
{
    dbghost(((Run *)ctx)->dbg, why==STOP_IMPORT ? HALT_IMPORT
                             : why==STOP_EXIT   ? HALT_EXIT : HALT_PAUSE);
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

// What guestconfig needs of the debugger's. The rest is the caller's.
static GuestConfig runconfig(Run *r)
{
    GuestConfig c = {};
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

// Set the breakpoints, all that there are to be, up to RUN_POINTS: at once,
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
static i32 rungo(Run *r, i32 how, i32 file = 0, i32 line = 0)
{
    if (gueststatus(r->guest).state != GUEST_STOPPED) {
        return HALT_NONE;
    } else if (r->edited) {
        runset(r);
    }
    i32 kind = dbggo(r->dbg, newarena(r->work), how, file, line);
    r->pausing = 0;
    if (!kind) {
        guestgo(r->guest);
    }
    return kind;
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

// Call an export (guestcall), and with entry stop at the first line of the
// user's own that it comes to.
static b32 runcall(Run *r, iz exp, swashm_Val *args, i32 nargs, b32 entry = 0)
{
    i32 state = gueststatus(r->guest).state;
    if (state!=GUEST_LOADED && state!=GUEST_IDLE) {
        return 0;
    } else if (r->edited) {
        runset(r);
    }
    r->pausing    = 0;
    r->dbg->entry = entry;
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

// Free the guest, or leave it to its thread, which knows the Dbg no more.
static void runclose(Run *r, i32 ms = 1000)
{
    guestclose(r->guest, ms);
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

// Read the module's lines, functions, variables and places, for the guest
// that runs it. Any thread may do it before that. Why there are none, or
// null: without, steps are by instruction.
static Str runload(Run *r, Guest *g, Dbg *d)
{
    swashm_Module *m = guestmodule(g);
    r->guest   = g;
    r->dbg     = d;
    r->work    = os_reserve((iz)1<<30);
    r->info[0] = os_reserve((iz)1<<30);
    Arena a = newarena(r->info[0]);
    d->module      = m;
    d->wasm        = dbgbytes(m);
    d->code        = linewalk(d->wasm);
    d->frames.data = alloc<swashm_DebugFrame>(&a, DBG_FRAMES);
    d->frames.cap  = DBG_FRAMES;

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
    r->info[1] = os_reserve(ls.perm);
    Arena    lp = newarena(r->info[1]);
    d->src = lineinfo(&lp, newarena(lw), &in);
    d->src.funcs = in.funcs;        // though it has no lines
    os_release(lw);

    DwSize  ds = dwsize(&in);
    Region *dw = os_reserve(ds.scratch);
    r->info[2] = os_reserve(ds.perm);
    Arena   dp = newarena(r->info[2]);
    d->vars = dwindex(&dp, newarena(dw), &in, &d->src);
    os_release(dw);

    iz      most = dbgmost(&d->src, &d->vars, d->wasm);
    DbgSize ps   = dbgsize(most, &d->src, &d->vars);
    Region *pw   = os_reserve(ps.scratch);
    r->info[3] = os_reserve(ps.perm);
    Arena   pp   = newarena(r->info[3]);
    d->places = dbgplaces(&pp, newarena(pw), &d->src, &d->vars, m, most);
    d->scopes = dbgscopes(&pp, newarena(pw), &d->src, &d->vars, d->places);
    os_release(pw);
    return d->src.err.len ? d->src.err : d->vars.err;
}
