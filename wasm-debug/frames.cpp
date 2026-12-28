// frames.cpp: the frames of a stop, and what their variables hold
//
// From Prospero's plugin.cpp (plugframes to plugwasm), for whichever thread
// has the Dbg: the window's at a stop. As a breakpoint is asked whether it
// stops the guest (DbgWhen), that's the guest's.
//
// This is free and unencumbered software released into the public domain.

// A frame of a stop's as its source has it: a call of Wasm's, or one that
// the compiler put inline there, in the frame after it.
struct DbgFrame {
    iz  frame;  // in Dbg.frames
    i64 at;     // the offset where it is, or not above 0 for a host function
    i32 call;   // in DwInfo.calls, -1 if it isn't known
    Str name;
    i32 file;   // where it is, in LineInfo.files, or -1,
    i32 line;   // and 0
    b32 own;    // in the user's own code
};

// Whether a trap has no line, as clang merged it with others of its function.
// Then the line before is of any code, not of what failed.
static b32 dbgmerged(Dbg *g)
{
    i64 at = g->frames.len ? g->frames[0].frame.offset : -1;
    if (g->halt!=HALT_TRAP || at<0 || g->wasm[(iz)at]!=WASM_UNREACHABLE) {
        return 0;
    }
    LineRow *r = linerowat(&g->src, (iz)at);
    return r && !r->line && !dbgtrapmsg(&g->vars, dwcallat(&g->vars, (iz)at));
}

// Add the frames that one of Wasm's is for the source: of the calls inlined
// where it is, the innermost first, then its own. With stop it's the innermost
// at a stop.
static Slice<DbgFrame> dbgframesin(Dbg *g, Arena *a, Slice<DbgFrame> r, iz i, swashm_Frame *f,
                                   b32 stop)
{
    DwInfo *d  = &g->vars;
    DbgLine at = {};
    if (f->offset >= 0) {
        at = dbgline(&g->src, d, g->places, f->offset);
    }
    if (stop && dbgmerged(g)) {
        at.file = -1;
        at.line = 0;
    }
    i32      call = f->offset<0 ? -1 : at.call;
    DbgFrame t    = {};
    t.frame = i;
    t.at    = f->offset;
    t.file  = f->offset<0 ? -1 : at.file;
    t.line  = at.line;
    t.own   = f->offset>=0 && dbgmine(&g->src, d, g->places, f->offset);
    for (; stop && call!=g->haltcall && dwinlined(d, call); call = d->calls[call].up) {
        t.file = d->calls[call].file;  // not yet begun, for the user
        t.line = d->calls[call].line;
    }
    for (; dwinlined(d, call) && r.len<DBG_FRAMES-1;) {
        DwCall *c = &d->calls[call];
        t.call = call;
        t.name = dwname(d, dwcalldie(d, call));
        t.own  = t.file>=0 && g->src.files[t.file].own;
        r = dbgtrapmsg(d, call) ? r : push(a, r, t);
        t.file = c->file;
        t.line = c->line;
        t.own  = t.file>=0 && g->src.files[t.file].own;
        call   = c->up;
    }
    t.call = call;
    t.name = call<0 ? Str{} : dwname(d, dwcalldie(d, call));
    t.name = t.name.len ? t.name : fromswashm(f->name);  // the linker's
    return push(a, r, t);
}

// The frames of the stop, the innermost first.
static Slice<DbgFrame> dbgframes(Dbg *g, Arena *a)
{
    Slice<DbgFrame> r = {};
    g->vars.work = DW_LOOK;
    for (iz i = 0; i<g->frames.len && r.len<DBG_FRAMES; i++) {
        r = dbgframesin(g, a, r, i, &g->frames[i].frame, !i);
    }
    return r;
}

// What a frame's variables are read from (DwView): all but its operands
// at once, which are only read as one is asked for.
struct FrameView {
    Dbg             *g;
    iz               frame;   // in Dbg.frames
    swashm_Instance *inst;
    swashm_Val      *vals;    // its locals
    iz               nvals;
    b32             *set;     // those that hold something yet
    swashm_Val      *stack;   // DBG_STACK
    iz               nstack;  // -1 until then
    Arena            scratch; // for them
};

static DwWord framevalue(swashm_Val v)
{
    DwWord r = {};
    switch (v.type) {
    case SWASHM_I32:  r.size =  4; r.u = (u32)v.as.i32; break;
    case SWASHM_F32:  r.size =  4; r.u = v.as.f32;      break;
    case SWASHM_I64:  r.size =  8; r.u = (u64)v.as.i64; break;
    case SWASHM_F64:  r.size =  8; r.u = v.as.f64;      break;
    case SWASHM_V128: r.size = 16;
        copybytes(&r.u,  v.as.v128.bytes,   8);
        copybytes(&r.hi, v.as.v128.bytes+8, 8);
    }
    r.ok = r.size != 0;
    return r;
}

static DwWord frameread(void *ctx, i32 kind, u64 i)
{
    FrameView *v = (FrameView *)ctx;
    if (i > 0x7fffffff) {
        return {};
    } else if (kind == DW_GLOBAL) {
        swashm_Global *g = swashm_globalof(v->inst, (i32)i);
        return g ? framevalue(swashm_globalget(g)) : DwWord{};
    } else if (kind == DW_LOCAL) {
        DwWord r = (iz)i<v->nvals ? framevalue(v->vals[i]) : DwWord{};
        r.ok = r.ok && v->set[i];
        return r;
    }
    if (v->nstack < 0) {
        iz n = swashm_debugstack(v->g->exec, v->frame, v->stack, DBG_STACK,
                                 {(char *)v->scratch.beg, (char *)v->scratch.end});
        v->nstack = n<0 ? 0 : n<DBG_STACK ? n : (iz)DBG_STACK;
    }
    return (iz)i<v->nstack ? framevalue(v->stack[i]) : DwWord{};
}

// The function that a C function pointer is to: a place in the instance's
// first table, as that is now.
static Str framepointed(void *ctx, u64 i)
{
    FrameView    *v  = (FrameView *)ctx;
    swashm_Table *t  = swashm_tableof(v->inst, 0);
    swashm_Val    at = t ? swashm_tableget(t, i) : swashm_Val{};
    return at.type==SWASHM_FUNCREF && at.as.func ? fromswashm(swashm_funcinfo(at.as.func).name) :
                                                   Str{};
}

// Where in the file the code of that function is, or -1.
static iz frameplace(void *ctx, u64 i)
{
    FrameView    *v  = (FrameView *)ctx;
    swashm_Table *t  = swashm_tableof(v->inst, 0);
    swashm_Val    at = t ? swashm_tableget(t, i) : swashm_Val{};
    if (at.type!=SWASHM_FUNCREF || !at.as.func) {
        return -1;
    }
    swashm_Frame f = swashm_funcinfo(at.as.func);
    return f.instance==v->inst ? (iz)swashm_debugfunc(v->g->module, f.funcidx).start : -1;
}

// Which of the locals of a frame hold something: its parameters, and what
// the code before its place sets. No compiler has a variable in another,
// but wasm-opt may move what sets one to past where the debug info has it.
static b32 *frameset(Dbg *g, Arena *a, swashm_Frame *at, iz n)
{
    b32             *r    = alloc<b32>(a, n);
    swashm_DebugFunc f    = swashm_debugfuncat(g->module, at->offset);
    i32              work = 1 << 20;
    for (iz i = 0; i<n && i<f.nparams; i++) {
        r[i] = 1;
    }
    iz k = f.funcidx<0 ? -1 : (iz)swashm_debugsite(g->module, f.start);
    for (; k>=0 && k<(iz)at->offset && work; work--) {
        DwCur c  = {g->wasm, k};
        u64   op = dwint(&c, 1);
        u64   i  = op==WASM_LOCALSET || op==WASM_LOCALTEE ? dwuleb(&c) : (u64)n;
        if (i < (u64)n) {
            r[i] = 1;
        }
        k = (iz)swashm_debugsite(g->module, k+1);
    }
    for (iz i = 0; i<n && (k<0 || !work); i++) {
        r[i] = 1;  // it can't be told
    }
    return r;
}

// Look at a frame's variables, whose function has debug info (call). The
// arena is to have 2 MiB, and scratch enough for swashm_debugstack.
static DwView frameview(Dbg *g, Arena *a, Arena scratch, DbgFrame *f)
{
    swashm_DebugFrame *at = &g->frames[f->frame];
    FrameView         *v  = alloc<FrameView>(a);
    iz                 n  = at->nlocals>0 ? at->nlocals : 0;
    v->g       = g;
    v->frame   = f->frame;
    v->inst    = at->frame.instance;
    v->vals    = alloc<swashm_Val>(a, n);
    n          = swashm_debuglocals(g->exec, f->frame, v->vals, n);
    v->nvals   = n<0 ? 0 : n;
    v->set     = frameset(g, a, &at->frame, v->nvals);
    v->nstack  = -1;
    v->stack   = alloc<swashm_Val>(a, DBG_STACK);
    v->scratch = scratch;

    DwView         r = {};
    iz             k = linefunc(&g->src, at->frame.offset);
    swashm_Memory *m = swashm_memoryof(v->inst, 0);
    r.d      = &g->vars;
    r.rules  = g->rules;
    r.mem    = m ? fromswashm(swashm_membytes(m)) : Str{};
    r.read   = frameread;
    r.namer  = framepointed;
    r.placer = frameplace;
    r.ctx    = v;
    r.pc     = (u64)(at->frame.offset - g->code.off);
    r.call   = f->call;
    r.line   = f->line;
    r.early  = !f->frame && k>=0 && at->frame.offset<lineprologue(&g->src, k);
    dwview(&r, a);
    return r;
}

// The same of a function without debug info, by Wasm's own names. Each
// arena is to have 2 MiB.
static WasmView framewasm(Dbg *g, swashm_Store *store, Arena *a, Arena scratch, DbgFrame *f)
{
    swashm_DebugFrame *at = &g->frames[f->frame];
    WasmView           r  = {};
    iz                 n  = at->nlocals>0 ? at->nlocals : 0;
    r.store  = store;
    r.inst   = at->frame.instance;
    r.module = g->module;
    r.wasm   = g->wasm;
    r.func   = at->frame.funcidx;
    r.pc     = at->frame.offset;
    r.vals   = alloc<swashm_Val>(a, n);
    n        = swashm_debuglocals(g->exec, f->frame, r.vals, n);
    r.nvals  = n<0 ? 0 : n;
    wasmview(&r, a, scratch);
    return r;
}

// Give what a path is to, an integer or a pointer, another value: why that
// can't be, or null. Only what is in memory can have one, as Swashm has no
// way to set a local or an operand. The guest is to be at a stop that lets
// its store be written to (GuestStatus.writable).
static Str framestore(DwView *v, Arena scratch, Str path, u64 value)
{
    DwObj o   = dwreferred(v, dwfind(v, &scratch, path));
    DwDie t   = dwbare(v->d, o.type);
    i64   n   = dwbytesof(v, o.type, o.dim);
    i64   as  = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    b32   is  = t.tag==DW_TAG_enum || dwispointer(t.tag) ||
                (t.tag==DW_TAG_base && as!=DW_ATE_float);
    Str   why = o.why;
    if (why.len) {
        return why;
    } else if (!is || o.bits || n<1 || n>8) {
        return "it isn't an integer";
    } else if (!o.mem) {
        return "it isn't in memory";
    }
    Str to = dwload(v, &o, n, &why);
    for (iz i = 0; i < to.len; i++) {
        to[i] = (u8)(value >> 8*i);
    }
    return why;
}


// Values of Wasm's own, for the user to read

static Str typenameof(swashm_Type t)
{
    switch (t) {
    case SWASHM_I32:       return "i32";
    case SWASHM_I64:       return "i64";
    case SWASHM_F32:       return "f32";
    case SWASHM_F64:       return "f64";
    case SWASHM_V128:      return "v128";
    case SWASHM_FUNCREF:   return "funcref";
    case SWASHM_EXTERNREF: return "externref";
    }
    return "reference";
}

// A value for the user to read, with hex an integer in that too, if it's not
// a small one.
static void printval(Buf *b, swashm_Val v, b32 hex)
{
    f32 real  = 0;
    f64 wide  = 0;
    i64 whole = v.type==SWASHM_I32 ? v.as.i32 : v.as.i64;
    switch (v.type) {
    case SWASHM_I32:
    case SWASHM_I64:
        print(b, whole);
        if (hex && (whole<-99 || whole>99)) {
            u64 bits = v.type==SWASHM_I32 ? (u32)v.as.i32 : (u64)whole;
            print(b, " (");
            dwhex(b, bits);
            print(b, ")");
        }
        break;
    case SWASHM_F32:
        __builtin_memcpy(&real, &v.as.f32, 4);
        dwfloat(b, real, 4);
        break;
    case SWASHM_F64:
        __builtin_memcpy(&wide, &v.as.f64, 8);
        dwfloat(b, wide, 8);
        break;
    case SWASHM_V128:
        print(b, "0x");
        for (i32 i = 15; i >= 0; i--) {
            printhex(b, v.as.v128.bytes[i], 2);
        }
        break;
    default:
        print(b, v.as.ref ? Str("a ") : Str("null"));
        print(b, v.as.ref ? typenameof(v.type) : Str{});
    }
}

static void printvals(Buf *b, swashm_Val *v, iz n, b32 hex)
{
    for (iz i = 0; i < n; i++) {
        print(b, i ? Str(", ") : Str{});
        printval(b, v[i], hex);
    }
}
