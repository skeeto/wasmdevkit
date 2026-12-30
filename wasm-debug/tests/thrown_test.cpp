// thrown_test: what is told of a throw, and whether that comes true
//
//   $ thrown_test GUESTS              compare with thrown/*.txt
//   $ thrown_test GUESTS write        have those be what it tells now
//   $ thrown_test GUESTS damage ROUNDS SEED
//                                     tell of them from memory that something
//                                     wrote over
//   $ thrown_test GUESTS NAME [ARG]   tell all of one guest
//   $ thrown_test GUESTS time NAME [ARG]
//                                     run it as the program does: what a
//                                     throw costs
//
// A guest throws in many ways. The debugger tells of each, before anything
// unwinds, what it is, which line threw it and who will take it. For one that
// isn't optimized a text has that, a line for each throw. Then it goes on,
// and here it is seen where the exception arrives, by marks on what takes
// one: __cxa_begin_catch, std::terminate and __wasm_setjmp_test. That has to
// be in the frame and at the instruction that were foretold.
//
// The same program optimized in other ways throws the same, and what is told
// has to come true there too.
//
// Then the reasons that are told of traps, against thrown/faults.txt.
//
// This is free and unencumbered software released into the public domain.
#define EXN_NOTES
#include "engine.cpp"
#include "highlight.cpp"
#include "tests/testos.cpp"
#include "tests/checks.cpp"

enum { MARK_LANDS = 1<<7 };         // the test's own

static Str libcxx =
#include "libcxx.views"
;

struct Flight {                     // a throw on its way
    u64  payload;
    u32  tag;
    i32  will;
    iz   at;                        // where it is to land,
    iz   depth;                     //   in a frame so deep
    b32  near;                      // it came there
    b32  over;
};

struct Con {
    Run           run;
    Dbg           dbg;
    Event        *changed;

    // The guest's thread's
    Arena         perm;
    Slice<Flight> flights;
    i32          *lands;            // which of the functions that take one each is
    b32           marked;
    i32           right;
    i32           wrong;
    i32           passed;           // on, by cleanups and clauses of other types
    i32           how;              // counts the events
    i32           rounds;           // of damage to do at each throw
    f64           most;             // ms for one
    i32           slow;             // types whose what() took too long
    i32           unread;           // handlers that aren't in the source as told
    i32           changes;          // atomic: how often onchange was called
    Buf           text;             // a line for each throw
};

enum { LANDS_CATCH = 1, LANDS_TERMINATE, LANDS_SETJMP };

static char const *guests;
static Region     *mem[4];
static ViewRules  *rules;
static b32         loud;


// On the guest's thread

static void judge(Con *c, b32 ok, char const *what, Flight *f, iz at)
{
    c->right += ok;
    c->wrong += !ok;
    if (!ok || loud) {
        printf("      %s: %s, at 0x%llx, foretold %d at 0x%llx, %d deep\n", ok ? "right" : "WRONG",
               what, (long long)at, f ? f->will : -1, f ? (long long)f->at : 0,
               f ? (int)f->depth : 0);
    }
}

static Flight *flightof(Con *c, u64 payload)  // the last that is still on its way
{
    for (iz i = c->flights.len; i--;) {
        if (c->flights[i].payload==payload && !c->flights[i].over) {
            return &c->flights[i];
        }
    }
    return 0;
}

static void marklands(Con *c, swashm_Instance *inst)
{
    static struct { Str name; i32 lands; } const names[] = {
        {"__cxa_begin_catch",       LANDS_CATCH},
        {"__cxa_get_exception_ptr", LANDS_CATCH},  // to copy it, for a catch by value
        {"std::terminate()",        LANDS_TERMINATE},
        {"_ZSt9terminatev",         LANDS_TERMINATE},
        {"__wasm_setjmp_test",      LANDS_SETJMP},
    };
    ExnCode *x = c->dbg.exn;
    c->lands = alloc<i32>(&c->perm, x->nfuncs);
    for (i32 i = x->nimports; i < x->nfuncs; i++) {
        swashm_DebugFunc f = swashm_debugfunc(x->module, i);
        for (iz k = 0; k < countof(names); k++) {
            if (fromswashm(f.name) == names[k].name) {
                c->lands[i] = names[k].lands;
                swashm_debugmark(inst, swashm_debugsite(x->module, f.start),
                                 (i32)MARK_LANDS|(i32)SWASHM_MARK_BREAK);
            }
        }
    }
    c->marked = 1;
}

// What is foretold, once more by the test itself.
static Flight foretell(Con *c, swashm_DebugEvent *e, u32 tag)
{
    Arena      a     = newarena(mem[1]);
    Arena      perm  = carve(&a, 1<<20);
    swashm_Val v[8]  = {};
    iz         n     = swashm_debugpayload(e->exec, v, countof(v));
    ExnView    g     = dbgexnview(&c->dbg, &a, c->dbg.depth);
    Flight     r     = {};
    r.payload = v[0].type==SWASHM_I32 ? (u32)v[0].as.i32 : (u64)v[0].as.i64;
    r.tag     = tag;
    r.will    = WILL_LEAVE;
    if (e->caught) {
        Exn      x = exnread(&g, tag, r.payload, (i32)n);
        Forecast f = exnforecast(&g, &x, &perm, a);
        r.will  = f.will;
        r.at    = f.at;
        r.depth = f.frame<0 ? 0 : g.nframes-f.frame;
        if (r.at) {
            swashm_Instance *inst = g.frames[f.frame].frame.instance;
            i32              had  = swashm_debugmark(inst, r.at, -1);
            assert(had >= 0);  // an instruction is there
            swashm_debugmark(inst, r.at, had|(i32)MARK_LANDS|(i32)SWASHM_MARK_BREAK);
        }
    }
    return r;
}

// Have its handler be at the line of its catch, as placecatch does.
static void placed(Con *c, Thrown *t)
{
    static Str was, text;
    Arena a   = newarena(mem[1]);
    Str   src = t->tryline ? c->dbg.src.files[t->to.file].path : Str{};
    if (!src.len) {
        return;
    } else if (src != was) {
        was  = clone(&c->perm, src);
        text = readfile(&c->perm, cstr(&a, src));
    }
    iz at = 0;
    for (i32 line = 1; line<t->tryline && at<text.len; line++) {
        at += cut(cuthead(text, at), '\n').head.len + 1;
    }
    at = hlcatch(text, hlsource(&a, text, 1), at+t->trycol-1, t->clause);
    c->unread += at < 0;
    for (iz i = 0; i < at; i++) {
        t->to.line = (i ? t->to.line : 1) + (text[i]=='\n');
    }
}

static void onthrow(Con *c, swashm_DebugEvent *e, b32 told)
{
    swashm_DebugFrame f = {};
    swashm_debugframes(e->exec, &f, 1);
    if (!c->marked) {
        marklands(c, f.frame.instance);
    }
    Inst   i   = instat(c->dbg.exn->ops, c->dbg.wasm, (iz)f.frame.offset);
    Flight now = foretell(c, e, (u32)i.a);
    if (!told) {  // the same as before
        Flight *was = flightof(c, now.payload);
        if (was && i.op==WASM_THROWREF) {
            now  = foretell(c, e, was->tag);
            *was = was->will==WILL_UNKNOWN ? now : *was;  // by now it may be known
        }
        c->passed++;
        judge(c, was && was->will==now.will && was->at==now.at && was->depth==now.depth,
              "passed on", was, (iz)f.frame.offset);
        return;
    }
    Thrown  is = c->dbg.thrown;
    Thrown *t  = &is;
    judge(c, t->will==now.will, "told", &now, (iz)f.frame.offset);
    c->flights = push(&c->perm, c->flights, now);
    placed(c, t);
    printthrown(&c->text, t);
    print(&c->text, t->again ? Str(", rethrown | ") : Str(" | "));
    print(&c->text, t->from.func);
    print(&c->text, " ");
    printspot(&c->text, &c->dbg.src, &t->from);
    print(&c->text, " | ");
    if (t->to.func.len) {
        print(&c->text, t->to.func);
        print(&c->text, " ");
    }
    printtaker(&c->text, &c->dbg.src, t);
    print(&c->text, "\n");
}

static void onland(Con *c, swashm_DebugEvent *e)
{
    swashm_DebugFrame f[2]  = {};
    iz                depth = swashm_debugframes(e->exec, f, 2);
    iz                at    = (iz)f[0].frame.offset;
    for (iz i = c->flights.len; i--;) {
        Flight *t = &c->flights[i];
        if (!t->over && t->at==at && t->depth==depth) {
            t->near = 1;
            break;
        }
    }
    i32 lands = c->lands[f[0].frame.funcidx];
    if (!lands || depth<2 ||
            at!=swashm_debugsite(c->dbg.module, swashm_debugfunc(c->dbg.module, f[0].frame.funcidx).start)) {
        return;
    }
    swashm_Val v[2] = {};
    swashm_debuglocals(e->exec, 0, v, 2);
    u64     first = (u32)v[0].as.i32;
    Flight *t     = 0;
    i32     will  = WILL_CATCH;
    if (lands == LANDS_CATCH) {
        t = flightof(c, first);
    } else if (lands == LANDS_TERMINATE) {
        will = WILL_TERMINATE;
        for (iz i = c->flights.len; i-- && !t;) {
            t = c->flights[i].over ? 0 : &c->flights[i];
        }
    } else {
        Arena   a = newarena(mem[1]);
        ExnView g = dbgexnview(&c->dbg, &a, 1);
        t = exnptr(&g, first)==(u32)v[1].as.i32 ? flightof(c, first+8) : 0;
    }
    if (t) {
        t->over = 1;
        judge(c, t->near && t->will==will && t->at==(iz)f[1].frame.offset && t->depth==depth-1,
              "landed", t, (iz)f[1].frame.offset);
    }
}


// Damage
//
// Whatever a program did before it throws, what is told has to end soon, and
// may only be wrong. So at a throw, what was read of memory to tell of it is
// written over, in some places at a time, with what does the most harm, and
// it is told again.

struct Note {
    u64 at;
    i64 size;
};
static Note notes[1<<12];
static iz   nnotes;
static b32  noting;
static u64  dice;                   // the random numbers' state
static f64  slowest;                // ms

static void exnnote(u64 at, i64 size)
{
    if (noting && nnotes<countof(notes)) {
        notes[nnotes++] = {at, size};
    }
}

static i32 roll(i64 n)
{
    return rnd(&dice, (i32)n);
}

static void telldamaged(Con *c, swashm_DebugEvent *e, u32 tag)
{
    Dbg       *d     = &c->dbg;
    Arena      a     = newarena(mem[1]);
    Arena      perm  = carve(&a, 1<<20);
    Arena      out   = carve(&a, 1<<16);
    swashm_Val v[8]  = {};
    iz         n     = swashm_debugpayload(e->exec, v, countof(v));
    ExnView    g     = dbgexnview(d, &a, DBG_FRAMES);
    u64        at    = v[0].type==SWASHM_I32 ? (u32)v[0].as.i32 : (u64)v[0].as.i64;
    f64        since = msnow();
    Exn        x     = exnread(&g, tag, at, (i32)n);
    Forecast   f     = exnforecast(&g, &x, &perm, a);
    Thrown     t     = dbgtell(d, a, &g, &x, &f, v, n, n);
    f64        took  = msnow() - since;
    slowest = took>slowest ? took : slowest;
    Buf        b(&out, 1<<10);
    printthrew(&b, &d->src, &t, 0);
    assert(f.frame < g.nframes);
}

static void damage(Con *c, swashm_DebugEvent *e, u32 tag)
{
    static u32 const bad[] = {0, 1, 2, 64, 0x7fffffff, 0x80000000, 0xffffffff, 0x80808080};
    swashm_DebugFrame f = {};
    swashm_debugframes(e->exec, &f, 1);
    swashm_Memory *m   = swashm_memoryof(f.frame.instance, 0);
    Str            all = m ? fromswashm(swashm_membytes(m)) : Str{};
    nnotes = 0;
    noting = 1;
    telldamaged(c, e, tag);
    noting = 0;
    for (i32 i = 0; i<c->rounds && nnotes; i++) {
        struct {
            iz  at;
            i32 size;
            u8  was[8];
        } undo[4] = {};
        i32 places = 1 + roll(countof(undo));
        for (i32 k = 0; k < places; k++) {
            Note o    = notes[roll(nnotes)];
            Note p    = notes[roll(nnotes)];  // another, for a circle
            i32  size = roll(4) ? 4 : 1;
            u64  to   = o.at + (o.size>size ? (u64)roll(o.size-size+1) : 0);
            u32  w[]  = {(u32)roll(0x7fffffff), bad[roll(countof(bad))], (u32)p.at,
                         (u32)p.at+(u32)roll(64)-32};
            if (to<=(u64)all.len && (u64)all.len-to>=(u64)size) {
                undo[k].at   = (iz)to;
                undo[k].size = size;
                copybytes(undo[k].was, all.data+to, size);
                copybytes(all.data+to, &w[roll(countof(w))], size);
            }
        }
        telldamaged(c, e, tag);
        for (i32 k = places; k--;) {
            copybytes(all.data+undo[k].at, undo[k].was, undo[k].size);
        }
    }
}


// Whether a throw was to stop it, if there was one to tell of. Where it isn't
// known who catches it, that is only so at first.
static b32 stopsright(Con *c, i32 how, b32 is, i32 r)
{
    i32 will = c->dbg.thrown.will;
    b32 want = is && (how==THROWS_ALL || (how==THROWS_UNCAUGHT && will!=WILL_CATCH));
    b32 once = is && how==THROWS_UNCAUGHT && will==WILL_UNKNOWN;
    return r==(want ? (i32)HALT_THROW : 0) || (once && !r);
}

static int onevent(void *ctx, swashm_DebugEvent *e, int pause)
{
    Con *c = (Con *)((Run *)ctx)->ctx;
    if (e->event == SWASHM_EV_BREAK) {
        onland(c, e);
        return 0;
    }
    i32 how = c->how++ % THROWS_COUNT;  // each way in turn, though it never does stop
    runthrows(&c->run, how);
    i64 n     = c->dbg.nthrown;
    f64 since = msnow();
    i32 r     = runevent(ctx, e, pause);
    if (e->event == SWASHM_EV_THROW) {
        f64 took = msnow() - since;
        c->most  = took>c->most ? took : c->most;
        check_(stopsright(c, how, c->dbg.nthrown!=n, r), "it stops as it's told to", __FILE__,
               __LINE__);
        onthrow(c, e, c->dbg.nthrown != n);
        if (c->rounds && c->dbg.nthrown!=n) {
            damage(c, e, c->flights[c->flights.len-1].tag);
        }
        return 0;
    }
    return r;
}


// On the window's thread

static void onchange(void *ctx)
{
    __atomic_fetch_add(&((Con *)ctx)->changes, 1, __ATOMIC_RELAXED);
    os_signal(((Con *)ctx)->changed);
}

// Begin to run a guest, 0 if it can't be loaded.
static b32 begin(Con *c, Arena *perm, char const *name, char const *arg, b32 plain = 0,
                 i32 rounds = 0)
{
    static char path[1<<12];
    snprintf(path, sizeof(path), "%s/%s.wasm", guests, name);
    GuestOpen o = guestopen(guestfile(toswashm(strof(path))));
    if (!o.guest) {
        printf("    cannot load %s\n", path);
        return 0;
    }
    *c = {};
    c->rounds  = rounds;
    c->changed = newevent();
    c->perm    = newarena(mem[0]);
    c->text    = Buf(perm, 1<<20);
    runload(&c->run, o.guest, &c->dbg);
    c->dbg.rules    = rules;
    c->run.onchange = onchange;
    runthrows(&c->run, THROWS_NONE);
    c->run.ctx      = c;
    swashm_Str  args[] = {swashm_str("guest.wasm"), toswashm(strof(arg))};
    GuestConfig conf   = runconfig(&c->run);
    conf.args    = args;
    conf.nargs   = 1 + !!*arg;
    conf.onevent = plain ? conf.onevent : onevent;  // what the program has
    guestconfig(o.guest, &conf);
    return runcall(&c->run, guestentry(o.guest), 0, 0);
}

static GuestStatus settle(Con *c, RunSeen *seen)  // until it stops or ends
{
    for (;;) {
        static u8   out[1<<12];
        GuestStatus s = runlook(&c->run);
        for (int stream = 0; guestread(c->run.guest, out, sizeof(out), &stream);) {}
        runthrown(&c->run, seen, newarena(mem[2]));
        if (s.state != GUEST_RUNNING) {
            return s;
        }
        waitfor(c->changed, 1000);
    }
}

static iz distinct(Str s)           // how many of its lines there are, each once
{
    iz r = 0;
    while (s.len) {
        Cut l     = cut(s, '\n');
        b32 again = 0;
        s = l.tail;
        for (Str t = s; t.len && !again;) {
            Cut m = cut(t, '\n');
            again = m.head == l.head;
            t     = m.tail;
        }
        r += !again;
    }
    return r;
}

// Run a guest to its end, or to where it traps: what was told, null if it
// can't be loaded.
static Str run(Con *c, Arena *perm, char const *name, char const *arg, i32 rounds = 0)
{
    static RunSeen seen;
    seen = {};
    if (!begin(c, perm, name, arg, 0, rounds)) {
        return {};
    }
    GuestStatus s = settle(c, &seen);
    i64 n    = 0;
    b32 last = seen.last ? seen.last->n==c->dbg.nthrown : !seen.len;
    for (iz i = 0; i < seen.len; i++) {
        n    += seen.sorted[i]->count;
        last &= !i || seen.sorted[i-1]->first<seen.sorted[i]->first;
    }
    if (n!=c->dbg.nthrown || !last) {
        printf("    the list has %lld of %lld\n", (long long)n, (long long)c->dbg.nthrown);
        c->wrong++;
    }
    b32 traps = s.state == GUEST_STOPPED;    // as nothing else stops it here
    b32 left  = traps || s.result.status;
    for (iz i = c->flights.len; i--;) {  // inline, nothing shows where it lands
        Flight *f    = &c->flights[i];
        b32     ends = f->will == WILL_LEAVE;
        if (!f->over) {
            judge(c, ends ? left : f->near && (traps || f->will!=WILL_TERMINATE), "at the end", f, 0);
            left &= !ends;               // and only the last can have done that
        }
    }
    Str r = finish(&c->text);
    if (seen.len<RUN_THROWN && seen.len<distinct(r)) {
        printf("    the list has %lld rows, for %lld different ones\n", (long long)seen.len,
               (long long)distinct(r));
        c->wrong++;
    }
    c->slow = c->dbg.exn ? c->dbg.exn->nslow : 0;
    runclose(&c->run);
    return r;
}

struct Text {
    char const *guest;              // without its level
    char const *args;               // a letter for each run
    char const *levels;             // others than O0
};

static Text texts[] = {
    {"catches", "0123678", "O1 O2 O3 Og Os Oz lto"},
    {"resumes", "-",      "O2 Os lto"},
    {"jumps",   "-1",     "O2 Os lto"},
    {"jumpers", "-1",     "O2 Os lto"},
    {"tags",    "-",      ""},
    {"nonnull", "-",      ""},
    {"ownbase", "-",      ""},
    {"whats",   "-1",     "O2 Os"},
    {"foreign", "-",      ""},
    {"kinds",   "-123579abc", "O2 Os lto"},
    {"onetry",  "-!",     ""},          // as a release is built
    {"onelto",  "-!",     ""},
    {"inlined", "0",      ""},          // by wasm-opt
    {"plain",   "-",      ""},          // with names, but no debug info
    {"pads",    "-",      ""},
    {"nameless", "-",     ""},          // the same without names
    {"type64",  "-",      ""},
    {"eh64",    "-",      ""},
};

// Something thrown and caught without end: it shows once, and the guest can
// be paused, and ended.
static void testspins(Arena a)
{
    static Con     c;
    static RunSeen seen;
    seen = {};
    if (!begin(&c, &a, "spins", "", 1)) {
        check(0);
        return;
    }
    i32 torn = 0;
    for (f64 end = msnow()+200; msnow() < end;) {
        waitfor(c.changed, 20);
        runlook(&c.run);
        runthrown(&c.run, &seen, newarena(mem[2]));
        torn += seen.len && (seen.all[0].count!=seen.n || seen.all[0].n!=seen.n);
    }
    check(!torn);                   // each time it's the list as of one throw
    i32 was = __atomic_load_n(&c.changes, __ATOMIC_RELAXED);
    nap(30);                        // and it's told of what is new once, until it looks
    check(__atomic_load_n(&c.changes, __ATOMIC_RELAXED) <= was+1);
    runpause(&c.run);
    GuestStatus s = settle(&c, &seen);
    i64         n = seen.len ? seen.all[0].count : 0;
    Buf b(&a, 256);
    if (seen.last) {
        printthrown(&b, &seen.last->what);
        print(&b, " | ");
        printtaker(&b, &c.dbg.src, &seen.last->what);
    }
    Str is = finish(&b);
    printf("    %lld throws, %lld rows: %.*s\n", (long long)n, (long long)seen.len, (int)is.len,
           (char *)is.data);
    check(s.state==GUEST_STOPPED && c.dbg.halt==HALT_PAUSE);
    check(seen.len==1 && n>100 && n==c.dbg.nthrown);
    check(runkill(&c.run, 20000));
    runclose(&c.run);
}

// The list, as the window's thread copies it while the guest goes on to throw:
// it's always how it was after one of the throws.
static void testlist(Arena a)
{
    static Con     c;
    static RunSeen seen;
    seen = {};
    if (!begin(&c, &a, "kinds-O0", "8", 1)) {
        check(0);
        return;
    }
    i32 looks = 0;
    i32 torn  = 0;
    f64 end   = msnow() + 20000;
    for (; (looks<200000 || seen.len<300) && msnow()<end; looks++) {  // at any moment
        runlook(&c.run);
        runthrown(&c.run, &seen, newarena(mem[2]));
        i64 n = 0;
        for (iz i = 0; i < seen.len; i++) {
            n += seen.all[i].count;
        }
        torn += n != seen.n;
    }
    printf("    %d looks at %lld rows, %d of them torn\n", looks, (long long)seen.len, torn);
    check(!torn && seen.len==300);
    check(runkill(&c.run, 20000));
    runclose(&c.run);
}

static Str letter(Arena *a, char c)  // of an argument
{
    return c=='-' ? Str{} : clone(a, Str{(u8 *)&c, 1});
}

static Str masked(Arena *a, Str s)  // with 0x* for the addresses that a build changes
{
    Buf b(a, s.len+1);
    for (iz i = 0; i < s.len;) {
        iz n = 2;
        for (; startswith(cuthead(s, i), "0x") && i+n<s.len &&
               (digit(s[i+n]) || (s[i+n]>='a' && s[i+n]<='f')); n++) {}
        print(&b, n>2 ? Str("0x*") : takehead(cuthead(s, i), 1));
        i += n>2 ? n : 1;
    }
    return finish(&b);
}

// The exceptions and what takes them, the same for each level of optimization,
// which moves where they come from, and where a cleanup ends the program.
static Str exceptions(Arena *a, Str s)
{
    static Str const same[] = {", catch", ", setjmp", " std::terminate, from "};
    Buf b(a, s.len+1);
    while (s.len) {
        Cut l = cut(s, '\n');
        s = l.tail;
        iz bar[2] = {};
        for (iz i = 0, n = 0; i<l.head.len && n<countof(bar); i++) {
            bar[n] = i;
            n += startswith(cuthead(l.head, i), " | ");
        }
        Str to = cuthead(l.head, bar[1]);
        i32 is = 0;
        for (; is<countof(same) && find(to, same[is])<0; is++) {}
        print(&b, takehead(l.head, bar[0]));
        print(&b, is<countof(same) ? to : Str{});
        print(&b, "\n");
    }
    return finish(&b);
}

static i32 differences(char const *name, Str is, Str want)  // it prints the first
{
    i32 r = 0;
    for (i32 line = 1; is.len || want.len; line++) {
        Cut a = cut(is, '\n');
        Cut b = cut(want, '\n');
        is    = a.tail;
        want  = b.tail;
        if (a.head!=b.head && r++<10) {
            printf("    %s:%d\n      is: %.*s\n    want: %.*s\n", name, line,
                   (int)a.head.len, (char *)a.head.data, (int)b.head.len, (char *)b.head.data);
        }
    }
    return r;
}

static void told(Con *c, char const *name, Str arg)
{
    printf("    %s %.*s: %lld throws, %d right, %d wrong, %d passed on, %d not in the source, "
           "%.2f ms at most\n", name, (int)arg.len, (char *)arg.data, (long long)c->dbg.nthrown,
           c->right, c->wrong, c->passed, c->unread, c->most);
    check(!c->wrong);
}

static void testtext(Arena a, Text *t, b32 write)
{
    static Con c;
    char       name[64];
    char       file[64];
    Buf        all(&a, 1<<20);
    Arena      keep = newarena(mem[3]);
    snprintf(file, sizeof(file), "thrown/%s.txt", t->guest);
    for (char const *p = t->args; *p; p++) {
        Arena b   = a;
        Str   arg = letter(&b, *p);
        snprintf(name, sizeof(name), "%s%s", t->guest, *t->levels ? "-O0" : "");
        Str is = clone(&keep, run(&c, &b, name, cstr(&b, arg)));
        told(&c, name, arg);
        check(is.len || c.dbg.nthrown==0);
        check(c.slow == (find(is, "Slow {")>=0));  // it isn't tried again
        print(&all, "== ");
        print(&all, arg);
        print(&all, "\n");
        print(&all, masked(&b, is));
        for (Str rest = strof(t->levels); rest.len;) {
            Arena l = b;
            Cut   w = cut(rest, ' ');
            rest = w.tail;
            snprintf(name, sizeof(name), "%s-%.*s", t->guest, (int)w.head.len, (char *)w.head.data);
            Str now = run(&c, &l, name, cstr(&l, arg));
            told(&c, name, arg);
            Str x = exceptions(&l, masked(&l, now));
            Str y = exceptions(&l, masked(&l, is));
            check(!differences(name, x, y));
        }
    }
    Str now = finish(&all);
    if (write) {
        FILE *f = fopen(cstr(&a, concat(&a, concat(&a, TESTS, "/"), strof(file))), "wb");
        check(f && fwrite(now.data, 1, (uz)now.len, f)==(uz)now.len && !fclose(f));
    } else {
        check(!differences(file, now, testfile(TESTS, file)));
    }
}

// What is told of traps, by the number that has a guest trap so.
static void testfaults(Arena a, b32 write)
{
    static struct { char const *guest; i32 n; } const all[] = {
        {"faults-O0", 28}, {"faults-O2", 28}, {"checks-O0", 18}, {"checks-O2", 18},
        {"deep64", 1},
    };
    static Con     c;
    static RunSeen seen;
    char const    *file = "thrown/faults.txt";
    Buf            b(&a, 1<<20);
    for (iz i = 0; i < countof(all); i++) {
        print(&b, "== ");
        print(&b, strof(all[i].guest));
        print(&b, "\n");
        for (i32 k = 0; k < all[i].n; k++) {
            Arena t = a;
            char  arg[16];
            snprintf(arg, sizeof(arg), "%d", (int)k);
            seen = {};
            if (!begin(&c, &t, all[i].guest, arg)) {
                break;
            }
            GuestStatus s = settle(&c, &seen);
            print(&b, k);
            if (s.state==GUEST_STOPPED && c.dbg.halt==HALT_TRAP) {
                Slice<DbgFrame> f  = dbgframes(&c.dbg, &t);
                iz              at = 0;
                for (; at<f.len-1 && !(f[at].own && f[at].line); at++) {}
                DbgSpot spot = dbgspot(&f[at]);
                print(&b, " It ");
                print(&b, dbgwhy(&c.dbg, &t, s.event));
                print(&b, dbgmerged(&c.dbg) ? Str(" (merged) | ") : Str(" | "));
                print(&b, spot.func);
                print(&b, " ");
                printspot(&b, &c.dbg.src, &spot);
            } else {
                print(&b, " no fault");
            }
            print(&b, "\n");
            runkill(&c.run, 20000);
            runclose(&c.run);
        }
    }
    Str now = finish(&b);
    if (write) {
        FILE *f = fopen(cstr(&a, concat(&a, concat(&a, TESTS, "/"), strof(file))), "wb");
        check(f && fwrite(now.data, 1, (uz)now.len, f)==(uz)now.len && !fclose(f));
    } else {
        check(!differences(file, now, testfile(TESTS, file)));
    }
}

// Some of the texts' runs again, with damage at each throw.
static void testdamage(Arena a, i32 rounds)
{
    static Con c;
    static struct { char const *guest; char const *arg; } const all[] = {
        {"catches-O0", "0"}, {"catches-O2", "0"}, {"catches-lto", "0"}, {"catches-O0", "6"},
        {"resumes-O0", ""},  {"resumes-O2", ""},  {"jumps-O0", ""},     {"jumpers-O0", "1"},
        {"tags", ""},        {"ownbase", ""},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena b = a;
        slowest = 0;
        run(&c, &b, all[i].guest, all[i].arg, rounds);
        check(!c.wrong);  // of what is told without
        check(slowest < 1000);
        printf("    %s %s: %lld throws, %.1f ms at most for one\n", all[i].guest, all[i].arg,
               (long long)c.dbg.nthrown, slowest);
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return 2;
    }
    guests = argv[1];
    for (iz i = 0; i < countof(mem); i++) {
        mem[i] = os_reserve((iz)1<<30);
    }
    Arena   perm = newarena(os_reserve((iz)1<<30));
    b32     write = argc>2 && strof(argv[2])=="write";
    ViewErr e     = {};
    rules = viewparse(&perm, 0, libcxx, &e, 0);
    if (argc>3 && strof(argv[2])=="time") {
        static Con     c;
        static RunSeen seen;
        f64 since = msnow();
        if (!begin(&c, &perm, argv[3], argc>4 ? argv[4] : "", 1)) {
            return 2;
        }
        f64 ran = msnow();
        settle(&c, &seen);
        f64 ms = msnow() - ran;
        printf("%lld throws in %.1f ms, after %.1f ms to load it\n", (long long)c.dbg.nthrown, ms,
               ran-since);
        runclose(&c.run);
        return 0;
    } else if (argc>4 && strof(argv[2])=="damage") {
        dice = (u64)parseint(strof(argv[4])).val;
        testdamage(perm, (i32)parseint(strof(argv[3])).val);
        printf("%d ok, %d failed\n", passed, failed);
        return !!failed;
    } else if (argc>2 && !write) {
        static Con c;
        loud = 1;
        Str s = run(&c, &perm, argv[2], argc>3 ? argv[3] : "");
        printf("%.*s", (int)s.len, (char *)s.data);
        told(&c, argv[2], {});
        return !!c.wrong;
    }
    for (iz i = 0; i < countof(texts); i++) {
        printf("%s\n", texts[i].guest);
        testtext(perm, &texts[i], write);
    }
    printf("spins\n");
    testspins(perm);
    printf("list\n");
    testlist(perm);
    printf("faults\n");
    testfaults(perm, write);
    printf("%d ok, %d failed\n", passed, failed);
    return !!failed;
}
