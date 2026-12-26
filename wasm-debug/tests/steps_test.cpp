// steps_test.cpp: what Prospero's debugger lacks, or does by its plugins
//
// A run to a line, the first line, traps and throws, breakpoints that
// change as the guest runs, a pause, instructions, and an end by force.
//
// This is free and unencumbered software released into the public domain.
static DbRig *strig(Arena *a, Str wasm, Str at, Str tool)
{
    DbRig *r = dbrig(a, wasm);
    dbload(r);
    if (at.len) {
        dbbreak(r, at);
    }
    dbtool(r, tool);
    return r;
}

// Let it run, but not until it stops.
static void stfree(DbRig *r)
{
    rigfree(r->p);
}

static Str stwait(DbRig *r)
{
    rigwait(r->p);
    return dbstop(r);
}

// How many of its sites have a mark.
static i64 stmarks(Plugin *p, i32 mark)
{
    i64 r = 0;
    for (iz at = swashm_debugsite(p->module, 0); at >= 0; at = swashm_debugsite(p->module, at+1)) {
        i32 m = swashm_debugmark(p->inst, at, -1);
        r += m>0 && m&mark;
    }
    return r;
}

static void testlines(Test *t, Arena *a, Str wasm)
{
    i32    file = 0;
    DbRig *r    = strig(a, wasm, "toloop", "loop");
    dbrun(r);
    file = linesource(&r->p->src, DB_SOURCE);
    pluggo(r->p, r->x, GO_LINE, file, dbnumber("less"));
    expect(t, "line", dbrun(r), "line less");
    dbgo(r, GO_ON);
    expect(t, "line.once", dbrun(r), "");  // though it runs again
    // One that the call never comes to leaves no mark behind
    dbtool(r, "loop");
    dbrun(r);
    pluggo(r->p, r->x, GO_LINE, file, dbnumber("twice"));
    expect(t, "line.never", dbrun(r), "");
    dbtool(r, "library");
    expect(t, "line.gone", dbrun(r), "");
    // Nor does a step, though it had some amid it
    dbbreak(r, "toloop");
    dbtool(r, "loop");
    dbrun(r);
    static i32 hows[] = {GO_INTO, GO_OVER, GO_OUT};
    for (iz i = 0; i<countof(hows) && plugheld(r->p); i++) {
        dbgo(r, hows[i]);
        b32 some = stmarks(r->p, MARK_STEP) > 0;
        dbrun(r);
        expect(t, "line.marks", istr(a, some*10 + stmarks(r->p, MARK_STEP)), "10");
    }
    expect(t, "line.marks.at", dbstop(r), "step toloop");
    dbunbreak(r);
    dbgo(r, GO_ON);
    dbrun(r);
    expect(t, "line.marks.end", istr(a, stmarks(r->p, MARK_STEP|MARK_POINT|MARK_ONCE)), "0");
    // One at a breakpoint is that
    dbbreak(r, "less");
    dbtool(r, "loop");
    dbrun(r);
    pluggo(r->p, r->x, GO_LINE, file, dbnumber("less"));
    expect(t, "line.break", dbrun(r), "breakpoint less");
    plugfree(r->p);
}

static void testentries(Test *t, Arena *a, Str wasm)
{
    Arena  b = *a;
    DbRig *r = dbrig(&b, wasm);
    r->p->entered = 1;
    dbload(r);
    expect(t, "entry", dbrun(r), "entry initialize");
    dbgo(r, GO_OVER);
    expect(t, "entry.over", dbrun(r), "step initialized");
    dbgo(r, GO_ON);
    expect(t, "entry.on", dbrun(r), "");
    plugfree(r->p);

    b = *a;
    r = dbrig(&b, dbstarts(&b, wasm));  // with a start function
    r->p->entered = 1;
    dbload(r);
    expect(t, "entry.start", dbrun(r), "entry start");
    dbgo(r, GO_ON);
    expect(t, "entry.start.on", dbrun(r), "");
    plugfree(r->p);
}

static void testtraps(Test *t, Arena *a, Str wasm)
{
    static struct { Str tool; Str at; Str stack; } traps[] = {
        {"trap",    "trap trap",       "prospero_tool:trap"},
        {"libtrap", "trap tolibtrap",  "(fail) < prospero_tool:tolibtrap"},
    };
    for (iz i = 0; i < countof(traps); i++) {
        for (i32 how = GO_ON; how <= GO_OUT1; how++) {
            Arena  b    = *a;
            Str    name = concat(&b, "trap.", traps[i].tool);
            DbRig *r    = strig(&b, wasm, {}, traps[i].tool);
            expect(t, name, dbrun(r), traps[i].at);
            expect(t, concat(&b, name, ".stack"), dbstack(r), traps[i].stack);
            pluggo(r->p, r->x, how, 0, dbnumber("done"));
            expect(t, concat(&b, name, ".on"), dbrun(r), "");
            expect(t, concat(&b, name, ".result"), dbresult(r), "it trapped: unreachable");
            dbtool(r, "library");
            expect(t, concat(&b, name, ".next"), dbrun(r), "");
            expect(t, concat(&b, name, ".next.result"), dbresult(r), "9");
            plugfree(r->p);
        }
    }
}

static void testthrows(Test *t, Arena *a)
{
    Arena  b = *a;
    DbRig *r = dbrig(&b, db_throws);
    dbload(r);
    dbjudge(r);
    expect(t, "throw.caught", dbrun(r), "");
    r->p->throws = 1;
    dbjudge(r);
    expect(t, "throw.first", dbrun(r), "throw (none)");
    dbgo(r, GO_ON);
    expect(t, "throw.first.on", dbrun(r), "");
    r->p->throws = 0;
    u8 pad[500];
    for (iz i = 0; i < countof(pad); i++) {
        pad[i] = i && i<countof(pad)-1 ? 'x' : '"';
    }
    dbjudge(r, 2, {pad, countof(pad)});
    expect(t, "throw.uncaught", dbrun(r), "trap (none)");
    dbgo(r, GO_ON);
    expect(t, "throw.uncaught.on", dbrun(r), "");
    expect(t, "throw.uncaught.result", dbresult(r), "it failed: uncaught exception");
    plugfree(r->p);
}

// The offsets it comes to by instruction are those of its code in order.
static void testinsns(Test *t, Arena *a, Str wasm)
{
    DbRig *r = strig(a, wasm, "toother", "other");
    Buf    b(a, 256);
    expect(t, "insn.at", dbrun(r), "breakpoint toother");
    Plugin *p    = r->p;
    i64     at   = p->frames[0].frame.offset;
    i32     bad  = 0;
    i64     call = 0;
    for (i32 i = 0; i<20 && !call; i++) {  // to the call and past it
        i64 next = swashm_debugsite(p->module, (iz)at+1);
        call = p->wasm[(iz)at]==0x10 ? at : 0;
        dbgo(r, GO_OVER1);
        dbrun(r);
        bad += !plugheld(p) || p->frames[0].frame.offset!=next;
        at   = plugheld(p) ? p->frames[0].frame.offset : -1;
    }
    expect(t, "insn.over", istr(a, call>0 && !bad), "1");
    dbgo(r, GO_ON);
    dbrun(r);

    // Into the call, and out of it, to the one after it
    dbunbreak(r);
    DbgPoint point = {};
    point.at  = call;
    p->points = push(&p->scratch, p->points, point);
    dbgmark(p);
    dbtool(r, "other");
    expect(t, "insn.break", dbrun(r), "breakpoint toother");
    expect(t, "insn.break.at", istr(a, p->frames[0].frame.offset), istr(a, call));
    dbgo(r, GO_INTO1);
    dbrun(r);
    expect(t, "insn.into", istr(a, p->frames[0].frame.offset),
           istr(a, swashm_debugfunc(p->module, p->frames[0].frame.funcidx).start));
    expect(t, "insn.into.depth", istr(a, p->depth), "2");
    dbgo(r, GO_OUT1);
    dbrun(r);
    expect(t, "insn.out", istr(a, p->frames[0].frame.offset),
           istr(a, swashm_debugsite(p->module, (iz)call+1)));
    // By line again from amid it
    dbgo(r, GO_OVER);
    expect(t, "insn.line", dbrun(r), "step digit");
    plugfree(p);
}

// To go on with nothing stopped does nothing: the next call runs freely.
static void dbgo_none(Test *t, DbRig *r)
{
    static i32 hows[] = {GO_ON, GO_OVER, GO_INTO, GO_OUT, GO_OVER1, GO_INTO1, GO_OUT1};
    for (iz i = 0; i < countof(hows); i++) {
        pluggo(r->p, r->x, hows[i]);
        dbjob(r, "spin", {});
        expect(t, "none", dbrun(r), "");
    }
}

static Str st_free32 = testfile(GUESTS, "exports32.wasm");
static Str st_free64 = testfile(GUESTS, "exports64.wasm");

// One of its variables, by the address that it exports.
static i32 volatile *stvar(Plugin *p, Str name)
{
    swashm_Extern e   = swashm_export(p->inst, {name.data, name.len});
    swashm_Val    at  = e.kind==SWASHM_EXTERN_GLOBAL ? swashm_globalget(e.as.global) : swashm_Val{};
    Str           mem = fromswashm(swashm_membytes(swashm_memoryof(p->inst, 0)));
    u64           off = at.type==SWASHM_I64 ? (u64)at.as.i64 : (u32)at.as.i32;
    return off && off<(u64)mem.len-3 ? (i32 volatile *)(mem.data + off) : 0;
}

// "KIND FUNCTION:LINE" of its stop, or null.
static Str stat(DbRig *r)
{
    PlugHalt        *h = plugheld(r->p);
    Slice<PlugFrame> f = h ? plugframes(r->p, r->a) : Slice<PlugFrame>{};
    Buf              b(r->a, 128);
    if (f.len) {
        print(&b, halts[h->kind]);
        print(&b, " ");
        print(&b, f[0].name);
        print(&b, ":");
        print(&b, (i64)f[0].line);
    }
    return finish(&b);
}

// The tests look at the guest's variables as it runs, and set them, which
// a debugger doesn't.
#if __clang__
#  define PEEKS __attribute((no_sanitize("thread")))
#else
#  define PEEKS
#endif

// Wait, but not for ever, until a variable of the guest's isn't a value.
PEEKS static b32 stchange(i32 volatile *var, i32 value)
{
    for (i32 n = 0; n<300 && *var==value; n++) {
        nap(n < 100 ? 0 : 1);
    }
    return *var != value;
}

// Change its breakpoints as it runs, to this one alone, and see to it until
// that is done.
static void stpoint(Plugin *p, DbgPoint point)
{
    runpoints(&p->run, {&point, 1, 1});
    while (p->run.edited) {
        hear(&p->changed, -1);
        runlook(&p->run);
    }
}

static void stgo(DbRig *r)  // on, without waiting for where it stops
{
    pluggo(r->p, r->x, GO_ON);
    stfree(r);
}

// From another thread than its own, as it runs: a module of no WASI, with
// an export that runs until it is told not to.
PEEKS static void testrunning(Test *t, Arena *a, Str wasm)
{
    enum { ADD = 6, WHILE = 13, TURN = 14, CALLS = 21 };
    DbRig  *r = dbrig(a, wasm);
    Plugin *p = r->p;
    dbload(r);
    expect(t, "free.none", dbrun(r), "");  // it has no _initialize, nor what plugins have
    i32 volatile *started = stvar(p, "started");
    i32 volatile *stop    = stvar(p, "stop");
    if (!expect(t, "free.vars", started && stop ? Str("both") : Str("none"), "both")) {
        plugfree(p);
        return;
    }

    // Any export, with arguments, as often as is wanted
    DbgPoint sum = {};
    sum.file = linesource(&p->src, p->src.files[0].path);
    sum.line = dbgsettle(p->scopes, p->places, sum.file, ADD+1, {});
    p->points = push(&p->scratch, p->points, sum);
    dbgmark(p);
    for (i32 i = 0; i < 2; i++) {
        Job add = {"add", {}};
        add.nargs = 2;
        for (i32 k = 0; k < 2; k++) {
            add.args[k].type   = SWASHM_I32;
            add.args[k].as.i32 = i*100 + k + 2;
        }
        p->jobs = push(a, p->jobs, add);
        dbrun(r);
        expect(t, "free.add", stat(r), "breakpoint add:7");
        Arena            x = r->x;
        Slice<PlugFrame> f = plugframes(p, &x);
        DwView           v = plugview(p, &x, &f[0]);
        Slice<DwRow>  rows = dwlistvars(&v, &x, carve(&x, 1<<20), {});
        Buf              b(&x, 256);
        for (iz k = 0; k < rows.len; k++) {
            print(&b, rows[k].name);
            print(&b, "=");
            print(&b, rows[k].value);
            print(&b, " ");
        }
        expect(t, "free.add.vars", finish(&b), i ? Str("a=102 b=103 r=205 ") : Str("a=2 b=3 r=5 "));
        dbgo(r, GO_OUT);
        expect(t, "free.add.out", dbrun(r), "");
        expect(t, "free.add.is", istr(a, p->ret.as.i32), i ? Str("205") : Str("5"));
    }
    dbunbreak(r);

    dbjob(r, "spin", {});
    stfree(r);
    stchange(started, 0);
    runpause(&p->run);
    stwait(r);
    Str at = stat(r);
    b32 in = at=="pause spin:13" || at=="pause spin:14";
    expect(t, "pause", in ? Str("in its loop") : at, "in its loop");
    // By line from wherever in one that was
    dbgo(r, GO_OVER);
    dbrun(r);
    at = stat(r);
    in = at=="step spin:13" || at=="step spin:14";
    expect(t, "pause.over", in ? Str("in its loop") : at, "in its loop");

    // A breakpoint that it is then to come to
    stgo(r);
    DbgPoint point = {};
    point.file = linesource(&p->src, p->src.files[0].path);
    point.line = dbgsettle(p->scopes, p->places, point.file, TURN, {});
    runpoints(&p->run, {&point, 1, 1});
    stwait(r);
    expect(t, "edited", stat(r), "breakpoint spin:14");
    dbgo(r, GO_ON);
    dbrun(r);
    expect(t, "edited.again", stat(r), "breakpoint spin:14");
    // A pause that came just after it had stopped is over with that stop
    static i32 hows[] = {GO_ON, GO_OVER, GO_OVER1};
    static Str goes[] = {"breakpoint spin:14", "step spin:13", "step spin:14"};
    for (iz i = 0; i < countof(hows); i++) {
        for (i32 n = 0; n<9 && stat(r)!="breakpoint spin:14"; n++) {
            dbgo(r, GO_ON);
            dbrun(r);
        }
        runpause(&p->run);
        swashm_debugpause(p->exec);
        dbgo(r, hows[i]);
        dbrun(r);
        expect(t, "pause.late", stat(r), goes[i]);
    }

    // To its end, by its own variable
    dbunbreak(r);
    *stop = 1;
    dbgo(r, GO_OVER);
    dbrun(r);
    expect(t, "told", stat(r), "step spin:13");
    dbgo(r, GO_OVER);
    dbrun(r);
    expect(t, "told.end", stat(r), "step spin:16");
    dbgo(r, GO_ON);
    expect(t, "told.over", dbrun(r), "");
    expect(t, "told.why", p->why, "");
    dbgo_none(t, r);

    // A step by instruction isn't over for a breakpoint that changes amid
    // it, over a call (0) or out of one (1)
    for (i32 how = 0; how < 2; how++) {
        *stop    = how;
        *started = 0;
        p->points = {};
        DbgPoint call = {};
        call.file = point.file;
        call.line = dbgsettle(p->scopes, p->places, call.file, how ? (i32)WHILE : (i32)CALLS, {});
        p->points = push(&p->scratch, p->points, call);
        dbgmark(p);
        dbjob(r, "outer", {});
        dbrun(r);
        expect(t, "insn.at", stat(r), how ? Str("breakpoint spin:13") : Str("breakpoint outer:21"));
        *stop = 0;
        dbunbreak(r);
        for (i32 n = 0; n<20 && !how && p->wasm[(iz)p->frames[0].frame.offset]!=0x10; n++) {
            dbgo(r, GO_OVER1);  // to the call
            dbrun(r);
        }
        i64 depth = p->depth;
        i32 had   = *started;
        pluggo(p, r->x, how ? GO_OUT1 : GO_OVER1);
        stfree(r);
        expect(t, "insn.begun", stchange(started, had) ? Str("runs") : stat(r), "runs");
        DbgPoint odd = {};  // that it never comes to
        odd.file = point.file;
        odd.line = dbgsettle(p->scopes, p->places, odd.file, ADD, {});
        stpoint(p, odd);
        had = *started;
        expect(t, "insn.edited", stchange(started, had) ? Str("runs") : stat(r), "runs");
        *stop = 1;
        stwait(r);
        expect(t, "insn.edited.end", stat(r), "step outer:21");
        expect(t, "insn.edited.depth", istr(a, p->depth), istr(a, how ? depth-1 : depth));
        dbunbreak(r);
        dbgo(r, GO_ON);
        expect(t, "insn.edited.over", dbrun(r), "");
        expect(t, "insn.edited.is", istr(a, p->ret.as.i32), "8");
    }

    // And its end by force
    *stop    = 0;
    *started = 0;
    dbjob(r, "spin", {});
    stfree(r);
    stchange(started, 0);
    expect(t, "killed", runkill(&p->run, 10000) ? Str("interrupted") : Str("runs"), "interrupted");
    plugfree(p);
}

static void test_steps(Test *t)
{
    static struct { Str name; Str wasm; } mods[] = {
        {"stops",   db_stops},
        {"stops64", db_stops64},
    };
    for (iz i = 0; i < countof(mods); i++) {
        Arena a = t->perm;
        testlines(t, &a, mods[i].wasm);
        a = t->perm;
        testentries(t, &a, mods[i].wasm);
        a = t->perm;
        testtraps(t, &a, mods[i].wasm);
        a = t->perm;
        testinsns(t, &a, mods[i].wasm);
    }
    Arena a = t->perm;
    testthrows(t, &a);
    if (st_free32.len && st_free64.len) {  // the kit was there to make them
        a = t->perm;
        testrunning(t, &a, st_free32);
        a = t->perm;
        testrunning(t, &a, st_free64);
    }
}
