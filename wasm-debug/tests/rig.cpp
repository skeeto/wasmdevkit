// rig.cpp: a freestanding guest to debug, for the tests
//
// It has the names that Prospero's tests use, over the debugger's own guest
// and steps: a Plugin is a Dbg with the Run that joins it to a guest. The
// guests are Prospero's plugins, so their imports are stubs here, and their
// exports are called one after another (jobs).
//
// This is free and unencumbered software released into the public domain.
typedef DbgFrame PlugFrame;
struct Os;
struct Plugin;

struct PlugSlot { Plugin *p; };

struct PlugHalt {  // a stop, as Prospero's has it
    i32                kind;
    PlugSlot          *slot;
    swashm_DebugFrame *frames;
    iz                 nframes;
    iz                 depth;
};

static Str halts[] = {"", "breakpoint", "line", "step", "pause", "entry", "trap", "throw",
                      "import", "exit"};

struct DbgBreak {
    i64 id;
    Str source;  // the file, as its line info names it
    Str text;    // the line's (dbgtext)
    i32 line;
    b32 off;
};

struct PlugDebug {
    Plugin          *p;
    Slice<DbgBreak>  breaks;
    i64              ids;
};

struct Job {
    Str        name;       // the export that it calls, null to instantiate
    Str        input;      // its argument is the length of, or
    swashm_Val args[4]={};
    i32        nargs = 0;  // so many of these
};

struct Plugin : Dbg {
    PlugHalt         halt;     // hides Dbg's
    PlugSlot         slot;
    PlugDebug       *dbg;
    Str              problem;
    Slice<LineFunc>  funcs;
    Run              run;
    Bell             changed;
    Region          *regions[16];
    i32              nregions;
    Arena            scratch;  // for the stack views
    Slice<Job>       jobs;
    iz               job;      // the next
    b32              busy;     // it is at the one before
    b32              entered;  // to stop at the first line
    Str              input;    // its job's
    Str              reply;
    u8               replies[4096];
    Str              why;      // its last job failed
    swashm_Val       ret;      // what it returned
};

struct DbRig {
    Arena     *a;
    Arena      x;
    Os        *os;
    Plugin    *p;
    PlugDebug  d;
    Str        wasm;
    Str        source;
    Str        file;
};

static Region *rigregion(Plugin *p, iz cap)
{
    Region *r = os_reserve(cap);
    assert(p->nregions < countof(p->regions));
    p->regions[p->nregions++] = r;
    return r;
}

// Its imports, by name: input, json_text of /name, and reply. The rest
// give 0.
static int rigimport(void *ctx, swashm_Size import, swashm_Call *c)
{
    Plugin *p    = (Plugin *)((Run *)ctx)->ctx;
    Str     name = fromswashm(swashm_importinfo(guestmodule(p->run.guest), import).name);
    Str     mem  = fromswashm(swashm_membytes(swashm_memoryof(c->caller, 0)));
    u64    *s    = (u64 *)c->slots;
    if (name == "input") {
        iz n = (iz)(i32)s[1];
        n = p->input.len<n ? p->input.len : n;
        copybytes(mem.data+s[0], p->input.data, n);
        s[0] = (u32)p->input.len;
    } else if (name == "reply") {
        iz n = (iz)(i32)s[1];
        n = n<countof(p->replies) ? n : countof(p->replies);
        copybytes(p->replies, mem.data+s[0], n);
        p->reply = {p->replies, n};
        s[0] = 0;
    } else if (name == "json_text") {
        Str key  = {mem.data+s[2], (iz)(i32)s[3]};
        Str text = {};
        iz  at   = find(p->input, "\"name\":\"");
        if (key=="/name" && at>=0) {
            text = cut(cuthead(p->input, at+8), '"').head;
        }
        iz n = (iz)(i32)s[5];
        n = text.len<n ? text.len : n;
        copybytes(mem.data+s[4], text.data, n);
        s[0] = (u32)text.len;
    } else if (c->nresults) {
        s[0] = 0;
    }
    return SWASHM_OK;
}

static void rigchanged(void *ctx)
{
    ring(&((Plugin *)ctx)->changed);
}

// Begin its next job, past those that call what it doesn't have. What it
// is to call first is called as it is made.
static b32 rignext(Plugin *p)
{
    for (; p->job < p->jobs.len; p->job++) {
        Job *j   = &p->jobs[p->job];
        iz   exp = j->name.len ? swashm_exportindex(p->module, {j->name.data, j->name.len}) : -1;
        if (j->name.len && (exp<0 || j->name=="_initialize")) {
            continue;
        }
        swashm_Val args[4] = {};
        i32        nargs   = 0;
        if (exp >= 0) {
            nargs = swashm_exportinfo(p->module, exp).type.sig.nparams;
            args[0].type   = SWASHM_I32;
            args[0].as.i32 = (i32)j->input.len;
        }
        for (i32 i = 0; i < j->nargs; i++) {
            args[i] = j->args[i];
        }
        assert(nargs <= countof(args));
        p->input = j->input;
        p->busy  = 1;
        p->job++;
        b32 ok = runcall(&p->run, exp, args, nargs, p->job==1 ? p->entered : p->entry);
        assert(ok);
        return ok;
    }
    return 0;
}

// Let it run on from a stop that is over, or to its next job.
static void rigfree(Plugin *p)
{
    GuestStatus s = gueststatus(p->run.guest);
    if (s.state==GUEST_STOPPED && !((Dbg *)p)->halt) {
        guestgo(p->run.guest);
    } else if (s.state==GUEST_IDLE || s.state==GUEST_LOADED) {
        rignext(p);
    }
}

// Wait until it stops, or nothing is left to do.
static void rigwait(Plugin *p)
{
    for (;;) {
        GuestStatus s = runlook(&p->run);
        if (s.state == GUEST_STOPPED) {
            return;
        } else if (s.state == GUEST_RUNNING) {
            hear(&p->changed, -1);
            continue;
        } else if (p->busy) {
            i32 e  = s.result.status;
            p->why = e==SWASHM_TRAP      ? Str("it trapped: unreachable") :
                     e==SWASHM_EXCEPTION ? Str("it failed: uncaught exception") :
                     e                   ? fromswashm(swashm_statusname(e)) : Str{};
            p->ret  = s.nresults ? s.results[0] : swashm_Val{};
            p->busy = 0;
        }
        if (!rignext(p)) {
            return;
        }
    }
}

static PlugHalt *plugheld(Plugin *p)
{
    b32 is   = p->run.guest && gueststatus(p->run.guest).state==GUEST_STOPPED;
    i32 kind = is ? ((Dbg *)p)->halt : 0;
    if (!kind) {
        return 0;
    }
    PlugHalt *h = &p->halt;
    h->kind    = kind;
    h->slot    = &p->slot;
    p->slot.p  = p;
    h->frames  = p->frames.data;
    h->nframes = p->frames.len;
    h->depth   = p->depth;
    return h;
}

// Its breakpoints, each where it goes in this build.
static void rigpoints(Plugin *p)
{
    PlugDebug       *d   = p->dbg;
    Slice<DbgPoint>  all = {};
    for (iz i = 0; i < d->breaks.len; i++) {
        DbgBreak *b = &d->breaks[i];
        DbgPoint  t = {};
        t.file = linesource(&p->src, b->source);
        t.line = t.file<0 ? 0 : dbgsettle(p->scopes, p->places, t.file, b->line, b->text);
        t.off  = b->off;
        t.id   = (i32)b->id;
        all = push(&p->scratch, all, t);
    }
    runpoints(&p->run, all);
}

static void dbgkeep(Os *, PlugDebug *d, Slice<DbgBreak> all, Arena)
{
    d->breaks = all;
    if (d->p && d->p->module) {
        rigpoints(d->p);
    }
}

static void plugfree(Plugin *p)
{
    if (p->run.guest) {
        guestclose(p->run.guest, 10000);
        p->run.guest = 0;
        freebell(&p->changed);
    }
    for (i32 i = 0; i < p->nregions; i++) {
        os_release(p->regions[i]);
    }
    p->nregions = 0;
}

static DbRig *dbrig(Arena *a, Str wasm, iz = 0)
{
    DbRig *r = alloc<DbRig>(a);
    r->a      = a;
    r->x      = carve(a, 4<<20);
    r->p      = alloc<Plugin>(a);
    r->p->dbg = &r->d;
    r->d.p    = r->p;
    r->wasm   = wasm;
    return r;
}

static void dbjob(DbRig *r, Str name, Str input)
{
    Job j = {name, clone(r->a, input)};
    r->p->jobs = push(r->a, r->p->jobs, j);
}

static void plugplaces(Plugin *p, Arena)  // from its rows, as they are now
{
    iz      most = dbgmost(&p->src, &p->vars, p->wasm);
    DbgSize need = dbgsize(most, &p->src, &p->vars);
    Arena   perm = newarena(rigregion(p, need.perm));
    Region *work = os_reserve(need.scratch);
    p->places = dbgplaces(&perm, newarena(work), &p->src, &p->vars, p->module, most);
    p->scopes = dbgscopes(&perm, newarena(work), &p->src, &p->vars, p->places);
    os_release(work);
    rigpoints(p);
}

static void dbload(DbRig *r, Str mode = {})
{
    Plugin *p = r->p;
    p->scratch = newarena(rigregion(p, (iz)64<<20));
    GuestOpen o = guestopen(guestbytes({r->wasm.data, r->wasm.len}), SWASHM_LOAD_DEBUG);
    if (!o.guest) {
        p->problem = fromswashm(o.load.message);
        return;
    }
    p->changed      = newbell();
    p->run.guest    = o.guest;
    p->run.dbg      = p;
    p->run.work     = rigregion(p, (iz)256<<20);
    p->run.onchange = rigchanged;
    p->run.ctx      = p;
    GuestConfig conf = runconfig(&p->run);
    conf.onimport = rigimport;
    guestconfig(o.guest, &conf);
    p->module      = o.load.module;
    p->wasm        = dbgbytes(p->module);
    p->code        = linewalk(p->wasm);
    p->frames.data = alloc<swashm_DebugFrame>(r->a, DBG_FRAMES);
    p->frames.cap  = DBG_FRAMES;

    Arena     perm = newarena(rigregion(p, (iz)256<<20));
    LineInput in   = {};
    in.code    = p->code.off;
    in.codelen = p->code.len;
    in.funcs   = p->funcs = linefuncs(&perm, p->wasm, p->code);
    for (iz i = 0; i < swashm_customcount(p->module); i++) {
        swashm_Custom c = swashm_customat(p->module, i);
        linesection(&in, fromswashm(c.name), fromswashm(c.data));
    }
    LineSize ls = linesize(in.line.len, in.map.len);
    Region  *lw = os_reserve(ls.scratch);
    p->src = lineinfo(&perm, newarena(lw), &in);
    os_release(lw);
    p->src.funcs = p->funcs;  // though it has no lines
    DwSize  ds = dwsize(&in);
    Region *dw = os_reserve(ds.scratch);
    p->vars = dwindex(&perm, newarena(dw), &in, &p->src);
    os_release(dw);
    plugplaces(p, r->x);

    dbjob(r, {}, {});
    dbjob(r, "_initialize", {});
    dbjob(r, "prospero_init", concat(r->a, concat(r->a, "{\"mode\":\"", mode), "\"}"));
}

static void dbjudge(DbRig *r, i64 = 1, Str input = "{}")
{
    Str t = concat(r->a, "{\"sid\":\"s1\",\"call\":\"c1\",\"name\":\"shell\",\"input\":", input);
    dbjob(r, "prospero_on_tool_call", concat(r->a, t, "}"));
}

static void dbtool(DbRig *r, Str name, i64 = 1)
{
    Str t = concat(r->a, "{\"sid\":\"s1\",\"call\":\"c1\",\"name\":\"", name);
    dbjob(r, "prospero_tool", concat(r->a, t, "\",\"input\":{}}"));
}

static Str dbstop(DbRig *r);

// Run until its call stops or nothing is left to do: the stop.
static Str dbrun(DbRig *r)
{
    Plugin *p = r->p;
    if (p->run.guest && !plugheld(p)) {
        rigfree(p);
        rigwait(p);
    }
    return dbstop(r);
}

// How it is to go on from its stop, as dbrun next lets it.
static void pluggo(Plugin *p, Arena x, i32 how, i32 file = 0, i32 line = 0)
{
    if (plugheld(p)) {
        dbggo(p, x, how, file, line);
        p->run.pausing = 0;
    }
}

static void dbunbreak(DbRig *r)  // take its breakpoints away
{
    dbgkeep(r->os, &r->d, {}, r->x);
}

// The result of its last job: its reply, else why it failed.
static Str dbresult(DbRig *r)
{
    return r->p->why.len ? r->p->why : r->p->reply;
}

static Str plugstr(swashm_Str s) { return fromswashm(s); }

static Slice<PlugFrame> plugframes(Plugin *p, Arena *a) { return dbgframes(p, a); }

static DwView plugview(Plugin *p, Arena *a, PlugFrame *f)
{
    return frameview(p, a, p->scratch, f);
}

static WasmView plugwasm(Plugin *p, Arena *a, Arena scratch, PlugFrame *f)
{
    return framewasm(p, gueststatus(p->run.guest).store, a, scratch, f);
}
