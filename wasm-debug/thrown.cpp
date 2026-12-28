// thrown.cpp: what a guest threw and why it trapped, in the user's terms
//
// The first is told as it throws, on the guest's thread, which is held there:
// what it is, which line of the user's threw it, and where it will be caught
// (exn.cpp). That decides whether it stops. The second is told at the stop, on
// the window's: what the trap's instruction was given, and what of the runtime
// it is in.
//
// This is free and unencumbered software released into the public domain.

static void briefly(Brief *b, Str s)
{
    b32 cut = s.len > countof(b->data);
    s = utf8head(s, countof(b->data) - 3*cut);
    copybytes(b->data, s.data, s.len);
    b->len = (i32)s.len;
    for (i32 i = 0; i<3 && cut; i++) {
        b->data[b->len++] = '.';
    }
}

static Str brieftext(Brief *b)
{
    return {b->data, b->len};
}

// The guest for exn.cpp, with so many of its frames at most.
static ExnView dbgexnview(Dbg *d, Arena *a, iz most)
{
    ExnView g = {};
    g.code    = d->exn;
    g.exec    = d->exec;
    g.nframes = d->depth<most ? d->depth : most;
    g.frames  = alloc<swashm_DebugFrame>(a, g.nframes);
    g.ptr     = 4;
    swashm_debugframes(d->exec, g.frames, g.nframes);
    swashm_Extern mem = {};
    mem.kind = SWASHM_EXTERN_MEMORY;
    for (iz i = 0; i<g.nframes && !mem.as.memory; i++) {
        swashm_Instance *inst = g.frames[i].frame.instance;
        mem.as.memory = inst ? swashm_memoryof(inst, 0) : 0;
    }
    if (mem.as.memory) {
        g.mem = fromswashm(swashm_membytes(mem.as.memory));
        g.ptr = swashm_externtype(mem).flags&SWASHM_ADDR64 ? 8 : 4;
    }
    return g;
}


// What is thrown

static DbgSpot dbgspot(DbgFrame *f)
{
    return {f->at, f->file, f->line, f->name};
}

// Where the user's code threw: the innermost frame with a line of their own,
// else the first past the runtime's functions for it.
static DbgSpot dbgthrownat(Dbg *d, Arena a, ExnView *g)
{
    iz              from = 0;
    Slice<DbgFrame> r    = {};
    for (; from+1<g->nframes; from++) {
        i32 func = g->frames[from].frame.funcidx;
        if (func>=0 && d->exn->rt[func]!=RT_THROW) {
            break;
        }
    }
    d->vars.work = DW_LOOK;
    for (iz i = from; i<g->nframes && i<from+DBG_FRAMES && d->vars.work>0; i++) {
        iz n = r.len;
        r = dbgframesin(d, &a, r, i, &g->frames[i].frame, 0);
        for (; n < r.len; n++) {
            if (r[n].own && r[n].line) {
                return dbgspot(&r[n]);
            }
        }
    }
    return r.len ? dbgspot(&r[0]) : DbgSpot{0, -1, 0, {}};
}

// Where in a frame of the guest's something is.
static DbgSpot dbgspotin(Dbg *d, Arena a, swashm_Frame f, iz at)
{
    f.offset = at;
    d->vars.work = DW_LOOK;
    Slice<DbgFrame> r = dbgframesin(d, &a, {}, 0, &f, 0);
    return dbgspot(&r[0]);
}

// From where in a function an exception leaves it that must not: clang has one
// place for that in all of the function, with the line of its first call.
static DbgSpot dbgleftby(Dbg *d, Arena a, swashm_Frame f, DbgSpot pad)
{
    d->vars.work = DW_LOOK;
    Slice<DbgFrame> r = dbgframesin(d, &a, {}, 0, &f, 0);
    iz              i = 0;
    for (; i<r.len-1 && r[i].name!=pad.func; i++) {}  // it may be inline, as what it calls
    return dbgspot(&r[i]);
}

// Which of its try's clauses takes it, and where that is. The call that begins
// a clause has the line where the next one ends, as clang makes them from the
// last to the first, and gives that call no line of its own. So this has it be
// where its body begins, if nothing branches before that, else where the pad
// does: at the end of the try's block. From there on the source tells it right,
// which is for the window's thread to read (placecatch). A catch (...) without
// others isn't in any list, as there is nothing to choose.
static void dbgclause(Dbg *d, Arena a, swashm_Frame in, Forecast *f, Thrown *t)
{
    LineInfo *li = &d->src;
    iz        n  = f->list.len;
    iz        at = f->at;
    for (b32 more = n>1; more;) {
        Inst      i = instat(d->exn->ops, d->wasm, at);
        DbgPlace *p = at>f->at ? dbgplaceat(d->places, at) : 0;
        if (p && li->files[p->file].own) {
            break;
        }
        more = i.next && (i.op==WASM_CALL ? at==f->at : i.op>=WASM_DROP || i.op==WASM_BLOCK);
        at   = more ? i.next : f->beg;
    }
    DbgSpot s = dbgspotin(d, a, in, at);
    if (s.line && s.file==t->to.file) {
        t->to.line = s.line;
    }

    b32 alone = !f->taken.selector;
    iz  k     = 0;
    for (; k<n && f->list[k].selector!=f->taken.selector; k++) {}
    iz r = linefirst(li, f->beg);
    for (; r<li->rows.len && !li->rows[r].line && (iz)li->rows[r].at<f->at; r++) {}
    LineRow *row = (k<n || alone) && r<li->rows.len ? &li->rows[r] : 0;
    if (row && (iz)row->at<=f->at && row->line && row->file==t->to.file) {
        t->clause  = (i32)k;
        t->tryline = row->line;
        t->trycol  = (i32)row->col;
    }
}

// The path of a C++ exception's object, for an expression. A namespace without
// a name has none in the debug info, but for one in a template's arguments.
static Str exnpath(Arena *a, Str type, u64 object)
{
    static Str const unnamed = "(anonymous namespace)::";
    Buf b(a, 128);
    print(&b, "*(");
    for (i32 in = 0; type.len;) {
        b32 skip = !in && startswith(type, unnamed);
        in += type[0]=='<' ? 1 : type[0]=='>' ? -1 : 0;
        print(&b, skip ? Str{} : takehead(type, 1));
        type = cuthead(type, skip ? unnamed.len : 1);
    }
    print(&b, " *)0x");
    printhex(&b, object, 8);
    return finish(&b);
}

// What an exception holds that has no what(), as its debug info has it, or
// null.
static Str dbgheld(Dbg *d, Arena *perm, Arena scratch, ExnView *g, Str type, u64 object)
{
    FrameView *f = alloc<FrameView>(&scratch);
    DwView     v = {};
    for (iz i = 0; i<g->nframes && !f->inst; i++) {
        f->inst = g->frames[i].frame.instance;
    }
    f->g     = d;
    v.d      = &d->vars;
    v.rules  = d->rules;
    v.mem    = g->mem;
    v.read   = frameread;
    v.namer  = framepointed;
    v.placer = frameplace;
    v.ctx    = f;
    v.call   = -1;
    dwview(&v, &scratch);
    DwObj o = dwfind(&v, &scratch, exnpath(&scratch, type, object));
    Buf   b(perm, 256);
    if (dwunread(&v, &o).len) {
        b32     to = endswith(type, "*") && !endswith(type, "::*");
        ExnWord p  = to ? exnload(g, object, g->ptr) : ExnWord{};
        if (p.ok) {
            dwhex(&b, p.v);
        }
        return finish(&b);
    }
    dwvalue(&v, scratch, &b, &o);
    Str r = finish(&b);
    return r==dwforeign ? Str{} : r;
}

// A tag's name: what the name section has, else what it's exported or
// imported by, else its number.
static Str dbgtagname(Dbg *d, Arena *a, u32 tag)
{
    i64       work = 1 << 20;
    WasmNames n    = wasmnames(d->wasm, &work);
    DwCur     c    = {n.tags};
    for (u64 left = dwuleb(&c), i = 0; left && !c.bad && work>=0; left--) {
        Str name = wasmnext(&c, &i, &work);
        if (i==tag && name.len) {
            return name;
        }
    }
    Slice<WasmExport> e = wasmexports(d->wasm, a, 4);
    for (iz i = 0; i < e.len; i++) {
        if ((u32)e[i].index == tag) {
            return e[i].name;
        }
    }
    u32 k = 0;
    for (iz i = 0; i < swashm_importcount(d->module); i++) {
        swashm_Port p = swashm_importinfo(d->module, i);
        if (p.type.kind==SWASHM_EXTERN_TAG && k++==tag) {
            return fromswashm(p.name);
        }
    }
    Buf b(a, 32);
    print(&b, "tag ");
    print(&b, (i64)tag);
    return finish(&b);
}

static Str dbgtagvalues(Arena *a, swashm_Val *v, iz n, iz all)
{
    Buf b(a, 128);
    print(&b, "(");
    for (iz i = 0; i < n; i++) {
        print(&b, i ? Str(", ") : Str{});
        print(&b, typenameof(v[i].type));
        print(&b, " ");
        printval(&b, v[i], 0);
    }
    print(&b, n<all ? Str(", ...)") : Str(")"));
    return finish(&b);
}

// Tell what is thrown, from where, and where it goes.
static Thrown dbgtell(Dbg *d, Arena a, ExnView *g, Exn *e, Forecast *f, swashm_Val *vals, iz nvals,
                      iz all)
{
    Thrown r    = {};
    Arena  text = carve(&a, 64<<10);
    r.kind   = e->kind;
    r.will   = f->will;
    r.again  = e->again;
    r.from   = dbgthrownat(d, a, g);
    r.to     = {0, -1, 0, {}};
    r.frame  = f->will==WILL_LEAVE ? -1 : f->frame;
    if (r.frame >= 0) {
        swashm_Frame at  = g->frames[f->frame].frame;
        iz           set = f->label ? exnsetjmp(g, at.funcidx, f->label) : -1;
        r.to = dbgspotin(d, a, at, set<0 ? f->at : set);
        r.to = f->will==WILL_TERMINATE ? dbgleftby(d, a, at, r.to) : r.to;
        if (f->will==WILL_CATCH && e->kind!=EXN_LONGJMP) {
            dbgclause(d, a, at, f, &r);
        }
    }
    if (e->kind == EXN_CPP) {
        Str type = demangled(&a, tiname(g, e->type));
        Str what = exnwhat(g, e, &text, a);
        Buf b(&text, 300);
        if (what.data) {
            dwquote(&b, what, 200, 1);
        }
        briefly(&r.type, type.len ? type : Str("an exception"));
        briefly(&r.what, what.data ? finish(&b) : dbgheld(d, &text, a, g, type, e->obj));
        briefly(&r.taken, f->taken.type ? demangled(&a, tiname(g, f->taken.type)) : Str{});
    } else if (e->kind == EXN_FOREIGN) {
        briefly(&r.type, "an exception of another language");
    } else if (e->kind == EXN_LONGJMP) {
        Buf b(&text, 32);
        print(&b, (i64)e->value);
        briefly(&r.type, "longjmp");
        briefly(&r.what, finish(&b));
    } else {
        briefly(&r.type, dbgtagname(d, &a, e->tag));
        briefly(&r.what, dbgtagvalues(&text, vals, nvals, all));
    }
    return r;
}

// What it is: std::runtime_error "bad", int 7, longjmp 5.
static void printthrown(Buf *b, Thrown *t)
{
    Str what = brieftext(&t->what);
    print(b, brieftext(&t->type));
    print(b, what.len && what[0]!='(' ? Str(" ") : Str{});
    print(b, what);
}

static void printspot(Buf *b, LineInfo *li, DbgSpot *s, i32 file = -1)  // line N if it's in file
{
    if (s->file>=0 && s->file==file) {
        print(b, "line ");
        print(b, s->line);
    } else if (s->file >= 0) {
        print(b, basename(li->files[s->file].path));
        print(b, ":");
        print(b, s->line);
    } else if (s->at) {
        dwhex(b, (u64)s->at);
    }
}

// Who takes it: "main.cpp:12, catch (int)", or in the file that the reader
// knows, "line 12, catch (int)".
static void printtaker(Buf *b, LineInfo *li, Thrown *t, i32 file = -1)
{
    static Str const ends[] = {"", "", "std::terminate, from ", "ends at ", "nothing"};
    Str taken = brieftext(&t->taken);
    b32 lost  = t->will==WILL_UNKNOWN && t->to.file<0 && !t->to.at;
    print(b, lost ? Str("not known") : ends[t->will]);
    printspot(b, li, &t->to, file);
    if (t->will==WILL_UNKNOWN && !lost) {  // it may pass that
        print(b, ", or further out");
    } else if (t->will==WILL_CATCH && t->kind==EXN_LONGJMP) {
        print(b, ", setjmp");
    } else if (t->will==WILL_CATCH && t->kind==EXN_OTHER) {
        print(b, ", catch");
    } else if (t->will == WILL_CATCH) {
        print(b, ", catch (");
        print(b, taken.len ? taken : Str("..."));
        print(b, ")");
    }
}

// What it did, after "It", and what comes of that, or came of it once it's
// over: threw int 7, to be caught at main.cpp:12, catch (int).
static void printthrew(Buf *b, LineInfo *li, Thrown *t, b32 over)
{
    b32 jump = t->kind == EXN_LONGJMP;
    i32 will = over && t->will==WILL_UNKNOWN ? WILL_LEAVE : t->will;  // the run ended by it
    print(b, jump ? Str("called longjmp with ") : t->again ? Str("rethrew ") : Str("threw "));
    if (jump) {
        print(b, brieftext(&t->what));
    } else {
        printthrown(b, t);
    }
    switch (will) {
    case WILL_CATCH:
        print(b, jump ? Str(", back to ") : Str(", to be caught at "));
        printtaker(b, li, t);
        break;
    case WILL_TERMINATE:
        print(b, over ? Str(", which ended in ") : Str(", which will end in "));
        printtaker(b, li, t);
        break;
    case WILL_DIE:
        print(b, ", which gets no further than ");
        printspot(b, li, &t->to);
        break;
    case WILL_LEAVE:
        print(b, jump ? Str(", whose setjmp is gone") :
                 over ? Str(", which nothing caught") : Str(", which nothing will catch"));
        break;
    default:
        print(b, ", and it isn't known what will catch that");
    }
}

// Which exception it is, for as long as it's on its way.
static u64 exnid(u32 tag, swashm_Val *v, iz n)
{
    u64 r = 1 + (u64)tag;
    for (iz i = 0; i < n; i++) {
        r  = (r ^ (u64)v[i].as.i64) * 1111111111111111111u;
        r ^= r >> 32;
    }
    return r ? r : 1;
}

// Whether a place is new among those where something was thrown of which it
// isn't known who catches it. The user is told of each once.
static b32 dbgunsure(Dbg *d, i64 at)
{
    for (i32 i = 0; i<d->nunsure && i<countof(d->unsure); i++) {
        if (d->unsure[i] == at) {
            return 0;
        }
    }
    d->unsure[d->nunsure++ % countof(d->unsure)] = at;
    return 1;
}

// A tag's index in the module, which only a throw instruction has (index), or
// -1. A throw_ref's is one that was thrown before.
static u32 dbgtagof(Dbg *d, swashm_Tag *tag, u32 index)
{
    i32 n = d->ntags<countof(d->tags) ? d->ntags : countof(d->tags);
    for (i32 i = 0; i < n; i++) {
        if (d->tags[i].tag == tag) {
            return d->tags[i].index;
        }
    }
    if (index != (u32)-1) {
        d->tags[d->ntags++ % countof(d->tags)] = {tag, index};
    }
    return index;
}

// It throws, or passes on what was thrown before. Whether it stops: at the
// throw, with nothing unwound yet, if that is of what nothing will catch, or
// as the user wants it (Dbg.throws). What was to be caught and then isn't
// stops it where that shows.
static b32 dbgthrew(Dbg *d, swashm_DebugEvent *e)
{
    Arena      a       = newarena(d->work);
    Arena      perm    = carve(&a, 1<<20);
    swashm_Val vals[8] = {};
    iz         all     = swashm_debugpayload(e->exec, vals, countof(vals));
    iz         nvals   = all<0 ? 0 : all<countof(vals) ? all : countof(vals);
    swashm_DebugFrame in[2] = {};  // the innermost frame, and what called it
    iz         nin     = swashm_debugframes(d->exec, in, countof(in));
    i64        at      = nin ? in[0].frame.offset : -1;
    Inst       i       = at<0 ? Inst{} : instat(d->exn->ops, d->wasm, (iz)at);
    u64        payload = vals[0].type==SWASHM_I32 ? (u32)vals[0].as.i32 : (u64)vals[0].as.i64;
    u32        tag     = dbgtagof(d, e->tag, i.op==WASM_THROW ? (u32)i.a : (u32)-1);
    u64        id      = exnid(0, vals, nvals);
    b32        passed  = i.op == WASM_THROWREF;
    for (i32 k = 0; k<d->way.n && d->way.id==id && nin>1; k++) {
        passed |= in[1].frame.offset == d->way.at[k];
    }
    if (passed && (e->caught || d->told==id)) {
        return 0;  // each frame that has something to destroy does
    }

    ExnView  g = dbgexnview(d, &a, DBG_FRAMES);
    Exn      x = exnread(&g, tag, payload, (i32)nvals);
    Forecast f = {};
    f.will  = WILL_LEAVE;
    f.frame = -1;
    if (e->caught) {
        f = exnforecast(&g, &x, &perm, a);
        if (f.will==WILL_LEAVE && g.nframes<d->depth) {
            g = dbgexnview(d, &a, d->depth);
            f = exnforecast(&g, &x, &perm, a);
        }
    }
    d->way = {};
    for (iz k = 0; k<f.passed.len && k<countof(d->way.at) && x.kind==EXN_LONGJMP; k++) {
        d->way.id           = id;
        d->way.at[d->way.n] = f.passed[k].at;
        d->way.n           += f.passed[k].kind == PASS_SETJMP;
    }
    d->thrown = dbgtell(d, a, &g, &x, &f, vals, nvals, all);
    d->nthrown++;

    b32 stops = d->throws == THROWS_ALL;
    if (d->throws==THROWS_UNCAUGHT && f.will!=WILL_CATCH) {
        stops = f.will!=WILL_UNKNOWN || dbgunsure(d, d->thrown.from.at);
    }
    b32 ends = f.will==WILL_LEAVE || f.will==WILL_TERMINATE || f.will==WILL_DIE;
    d->told = ends || (stops && f.will!=WILL_CATCH) ? id : d->told==id ? 0 : d->told;
    return stops;
}


// Why it trapped

// What a program did that ended it, or is about to, after "It".
static Str faultwords(i32 status, i32 trap, swashm_Str message)
{
    if (status == SWASHM_EXCEPTION) {
        return "threw an exception that nothing catches";
    } else if (status == SWASHM_EXHAUSTED) {
        return "ran out of stack for its calls";
    } else if (status == SWASHM_OOM) {
        return "ran out of memory for the store";
    } else if (status != SWASHM_TRAP) {
        return fromswashm(message.len ? message : swashm_statusname(status));
    }
    switch (trap) {
    case SWASHM_TRAP_UNREACHABLE:   return "trapped: unreachable";
    case SWASHM_TRAP_MEMORY:        return "trapped: memory access out of bounds";
    case SWASHM_TRAP_TABLE:         return "trapped: table access out of bounds";
    case SWASHM_TRAP_UNDEFINED:     return "trapped: call through an invalid function pointer";
    case SWASHM_TRAP_UNINITIALIZED: return "trapped: call through a null function pointer";
    case SWASHM_TRAP_SIGNATURE:     return "trapped: call through a pointer of the wrong type";
    case SWASHM_TRAP_DIVZERO:       return "trapped: integer division by zero";
    case SWASHM_TRAP_OVERFLOW:      return "trapped: integer overflow";
    case SWASHM_TRAP_CONVERSION:    return "trapped: conversion of NaN to an integer";
    case SWASHM_TRAP_NULLFUNC:      return "trapped: call of a null function reference";
    case SWASHM_TRAP_CAST:          return "trapped: failed cast of a reference";
    case SWASHM_TRAP_ARRAY:         return "trapped: array access out of bounds";
    case SWASHM_TRAP_HOST:
    case SWASHM_TRAP_INTERNAL:
        return message.len ? fromswashm(message) : Str("trapped in the host");
    }
    return "trapped: null reference";
}

struct TrapArgs {     // what the instruction was given: its operands
    swashm_Val *v;    // the last of them are its own
    iz          n;    // 0 if they can't be read
};

static u64 trapuint(TrapArgs t, iz i)  // the i'th from the last, as an address
{
    swashm_Val v = i<t.n ? t.v[t.n-1-i] : swashm_Val{};
    return v.type==SWASHM_I32 ? (u32)v.as.i32 : (u64)v.as.i64;
}

static void printbytes(Buf *b, Str does, u64 n, Str prep, u64 at)
{
    print(b, ", ");
    print(b, does);
    print(b, " ");
    print(b, (i64)n);
    print(b, n==1 ? Str(" byte ") : Str(" bytes "));
    print(b, prep);
    print(b, " ");
    dwhex(b, at);
}

// What an access to memory was to do. Its operands and its own offset say
// where.
static void trapaccess(Buf *b, Inst *i, TrapArgs t)
{
    static u8 const loads[]  = {4, 8, 4, 8, 1, 1, 2, 2, 1, 1, 2, 2, 4, 4};
    static u8 const stores[] = {4, 8, 4, 8, 1, 2, 1, 2, 4};
    Str text = i->row ? i->row->text : Str{};
    if (!t.n) {
        return;
    } else if (i->op>=WASM_I32LOAD && i->op<=WASM_I64LOAD32) {
        printbytes(b, "reading", loads[i->op-WASM_I32LOAD], "at", trapuint(t, 0)+i->b);
    } else if (i->op>=WASM_I32STORE && i->op<=WASM_I64STORE32) {
        printbytes(b, "writing", stores[i->op-WASM_I32STORE], "at", trapuint(t, 1)+i->b);
    } else if (text=="memory.copy" && t.n>2) {
        printbytes(b, "copying", trapuint(t, 0), "from", trapuint(t, 1));
        print(b, " to ");
        dwhex(b, trapuint(t, 2));
    } else if (text=="memory.fill" && t.n>2) {
        printbytes(b, "filling", trapuint(t, 0), "at", trapuint(t, 2));
    }
}

// The function that a call through a pointer was to call, or what there is
// in its place. Its name, or null.
static Str trapcallee(Buf *b, swashm_Instance *inst, Inst *i, TrapArgs t)
{
    b32           calls = i->op==WASM_CALLINDIRECT || i->op==WASM_TAILINDIRECT;
    swashm_Table *table = t.n && calls ? swashm_tableof(inst, (i32)i->b) : 0;
    if (!table) {
        return {};
    }
    u64        n = trapuint(t, 0);
    swashm_Val f = n<(u64)swashm_tablesize(table) ? swashm_tableget(table, n) : swashm_Val{};
    if (f.type==SWASHM_FUNCREF && f.as.func) {
        Str name = fromswashm(swashm_funcinfo(f.as.func).name);
        print(b, name.len ? Str(", to ") : Str{});
        print(b, name);
        return name;
    } else if (n) {
        print(b, ", ");
        dwhex(b, n);
    }
    return {};
}

static Str dbgcalled(Dbg *d, iz i)  // the name that the linker has for a frame's function
{
    return i<d->frames.len ? fromswashm(d->frames[i].frame.name) : Str{};
}

// What it is to call a function of the library's that only ends, or null.
static Str dbgending(Str name)
{
    static struct { Str name; Str is; } const names[] = {
        {"std::terminate()",      "called std::terminate"},
        {"_ZSt9terminatev",       "called std::terminate"},
        {"__cxa_pure_virtual",    "called a pure virtual function"},
        {"__cxa_deleted_virtual", "called a deleted virtual function"},
    };
    for (iz i = 0; i < countof(names); i++) {
        if (name == names[i].name) {
            return names[i].is;
        }
    }
    return {};
}

// How it ended itself by a call of the library's, or null.
static Str dbgabort(Dbg *d, Arena *a, ExnView *g)
{
    for (iz i = 0; i < 6; i++) {  // the library's own come before
        Str name = dbgcalled(d, i);
        if (name == "__assert_fail") {
            swashm_Val v[1] = {};
            iz         n    = swashm_debuglocals(d->exec, i, v, countof(v));
            Str        s    = exnstr(g, trapuint({v, n>0}, 0), 200);
            return s.len && dwreads(s) ? concat(a, "failed an assertion: ", s)
                                       : Str("failed an assertion");
        }
        Str is = dbgending(name);
        if (is.len) {
            return is;
        }
    }
    return dbgcalled(d, 0)=="abort" ? Str("called abort") : Str{};
}

// The reason that the debug info has for a trap: clang's, for what a sanitizer
// checks, libc++'s, or the program's own, by __builtin_verbose_trap. Null if
// none.
static Str dbgreason(Dbg *d, Arena *a)
{
    i64 at   = d->frames.len ? d->frames[0].frame.offset : -1;
    i32 call = at<0 ? -1 : dwcallat(&d->vars, (iz)at);
    d->vars.work = DW_LOOK;
    for (; dwinlined(&d->vars, call); call = d->vars.calls[call].up) {
        if (dbgtrapmsg(&d->vars, call)) {
            Str s   = dwname(&d->vars, dwcalldie(&d->vars, call));
            Cut c   = cut(cut(s, '$').tail, '$');
            Str why = trim(c.tail.len ? c.tail : c.head);
            Buf b(a, 256);
            print(&b, "trapped: ");
            for (iz i = 0; i < why.len; i++) {  // all on one line
                putbyte(&b, why[i]<' ' ? ' ' : why[i]);
            }
            if (c.tail.len && c.head.len) {
                print(&b, " (");
                print(&b, c.head);
                print(&b, ")");
            }
            return finish(&b);
        }
    }
    return {};
}

// Whether C's stack in memory ran out: its pointer is below 0. A function that
// calls none uses some of what is below that, and doesn't set it.
static b32 dbgoverflowed(Dbg *d)
{
    enum { RED_ZONE = 128 };
    swashm_Instance *inst = d->frames.len ? d->frames[0].frame.instance : 0;
    swashm_Global   *g    = inst && d->sp>=0 ? swashm_globalof(inst, d->sp) : 0;
    swashm_Val       v    = g ? swashm_globalget(g) : swashm_Val{};
    return v.type==SWASHM_I32 ? v.as.i32<RED_ZONE : v.type==SWASHM_I64 && v.as.i64<RED_ZONE;
}

// What it did, after "It", at a stop at a fault.
static Str dbgwhy(Dbg *d, Arena *a, swashm_DebugEvent *e)
{
    Str     base = faultwords(e->status, e->trap, e->message);
    Arena   t    = newarena(d->work);
    ExnView g    = dbgexnview(d, &t, 1);
    i64     at   = g.nframes ? g.frames[0].frame.offset : -1;
    Buf     b(a, 256);
    print(&b, base);
    if (e->status == SWASHM_EXHAUSTED) {
        print(&b, ", ");
        print(&b, (i64)d->depth);
        print(&b, " deep");
        return finish(&b);
    } else if (e->status!=SWASHM_TRAP || at<0) {
        return base;
    } else if (e->trap == SWASHM_TRAP_UNREACHABLE) {
        Str why = dbgreason(d, a);
        why = why.len ? why : dbgabort(d, a, &g);
        return why.len ? why : base;
    } else if (e->trap==SWASHM_TRAP_MEMORY && dbgoverflowed(d)) {
        return "overflowed its stack";
    }
    Inst        i    = instat(d->exn->ops, d->wasm, (iz)at);
    TrapArgs    args = {alloc<swashm_Val>(&t, DBG_STACK), 0};
    swashm_Arena left = {(char *)t.beg, (char *)t.end};
    swashm_Size  n    = g.frames[0].nlocals<0 ? 0 :
                        swashm_debugstack(d->exec, 0, args.v, DBG_STACK, left);
    args.n = n<0 || n>DBG_STACK ? 0 : n;
    switch (e->trap) {
    case SWASHM_TRAP_MEMORY:
        trapaccess(&b, &i, args);
        break;
    case SWASHM_TRAP_UNDEFINED: case SWASHM_TRAP_SIGNATURE: {
        // One without arguments stands for a virtual function of any type
        Str ending = dbgending(trapcallee(&b, g.frames[0].frame.instance, &i, args));
        if (ending.len) {
            return ending;
        }
        break;
    }
    case SWASHM_TRAP_OVERFLOW:
        if (args.n && instarity(&i).params==1) {  // of a fraction
            b.len = 0;
            print(&b, "trapped: conversion of ");
            printval(&b, args.v[args.n-1], 0);
            print(&b, " to an integer that can't hold it");
        }
        break;
    }
    return finish(&b);
}
