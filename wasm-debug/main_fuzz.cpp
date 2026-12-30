// main_fuzz.cpp: modules whose debug info is damaged, by a fuzzer
//
//   $ F="-std=c++20 -O2 -Ideps/swashm"
//   $ clang++ $F -fno-math-errno -c -o swashm.o deps/swashm/src/swashm.cpp
//   $ clang++ $F -DWASM_DEBUG_GUEST -c -o guest.o guest.cpp
//   $ F="$F -g -fno-exceptions -fno-rtti -fsanitize=fuzzer,address,undefined"
//   $ F="$F -fsanitize-trap=undefined -DWASM_DEBUG_FUZZ -DPROSPERO_ARENACHECK"
//   $ clang++ $F -o fuzz main_fuzz.cpp threads_linux.cpp guest.o swashm.o
//   $ ./fuzz -dict=tests/fuzz.dict -max_len=65536 corpus tests/fuzz
//
// Without WASM_DEBUG_FUZZ it's a test instead, of the files that it's given:
// tests/fuzz/, where what a fuzzer finds should go, and the guests.
//
// An input is a module, or parts of one (fuzzinput). A module may have two
// custom sections for this: "rules", for how values show, which are otherwise
// example.views and libc++'s, and "watch", with an expression on each line.
//
// Most of it is Prospero's. This is free and unencumbered software released
// into the public domain.
#include "engine.cpp"
#include "tests/testos.cpp"
#include <stdlib.h>

static Str const libcxx =
#include "libcxx.views"
;

#undef  assert
#define assert(c) while (!(c)) __builtin_trap()  // whatever the build

static Str usual;  // example.views

struct FuzzExtra {
    Str rules;     // null for the usual ones
    Str watch;
};

// Where things go, one in each at a time: carving these anew for each input
// would have the arena checker go through all of it again.
enum : i32 {
    ROOM_ALL, ROOM_WORK, ROOM_TIGHT, ROOM_INFO, ROOM_ROWS, ROOM_MORE,
    ROOM_LINES, ROOM_MODULE = ROOM_LINES+3, ROOM_LOAD, ROOM_STORE,  // from here on Swashm's
    ROOM_COUNT,
};
enum : iz { ROOM_SIZE = (iz)1<<27 };
static Arena rooms[ROOM_COUNT];

static Arena room(i32 which, iz cap = ROOM_SIZE)
{
    Arena r = rooms[which];
    assert(cap <= ROOM_SIZE);
    r.end = r.beg + cap;
    return r;
}

// What the lookups say of an offset, against a search of every function
// and row.
static void fuzzlineat(LineInfo *li, iz off)
{
    iz f = -1;
    for (iz i = 0; i < li->funcs.len; i++) {
        f = li->funcs[i].beg<=off && off<li->funcs[i].end ? i : f;
    }
    LineRow *want = 0;
    for (iz i = 0; f>=0 && i<li->rows.len && li->rows[i].at<=off; i++) {
        LineRow *r = &li->rows[i];
        want = r->at>=li->funcs[f].beg && !(r->flags & LINE_END) ? r : 0;
    }
    assert(linefunc(li, off) == f);
    assert(linerowat(li, off) == want);
}

static void fuzzlinecheck(LineInfo *li, LineInput *in)
{
    assert(!li->err.len == !!li->rows.len);
    assert(!li->err.len || !li->files.len);
    for (iz i = 0; i < li->files.len; i++) {
        Str path = li->files[i].path;
        assert(path.len>0 && path.len<=LINE_PATHMAX+8);
        assert(!li->files[i].own || lineown(path));
        assert(i>=1000 || linesource(li, path)==i);
    }
    for (iz i = 0; i < li->rows.len; i++) {
        LineRow *r = &li->rows[i];
        assert(r->at>=in->code && r->at<=in->code+in->codelen);
        assert(!i || r[-1].at<=r->at);
        assert(r->line>=0 && r->file>=-1 && r->file<li->files.len);
        assert(!(r->flags & LINE_END) || r->flags==LINE_END);
    }
    if (li->rows.len && !li->map) {
        assert(li->rows[li->rows.len-1].flags == LINE_END);
    }
    for (i32 i = 0; i < 16; i++) {
        fuzzlineat(li, in->code + in->codelen*i/15);
        if (li->rows.len) {
            fuzzlineat(li, li->rows[(li->rows.len-1)*i/15].at);
        }
        if (li->funcs.len) {
            iz  f  = (li->funcs.len-1)*i/15;
            iz  at = lineprologue(li, f);
            b32 is = at == -1;
            for (iz k = is ? 0 : linefirst(li, at);
                    !is && k<li->rows.len && li->rows[k].at==at; k++) {
                is = !(li->rows[k].flags & LINE_END);
            }
            assert(is && (at==-1 || (at>=li->funcs[f].beg && at<li->funcs[f].end)));
        }
    }
}

// Read twice, the same each time, then in memory too small or not.
static void fuzzlines(LineInput *in, u64 seed)
{
    LineSize need  = linesize(in->line.len, in->map.len);
    Arena    roomy = room(ROOM_WORK, need.scratch);
    Arena    tight = room(ROOM_TIGHT, (iz)(seed % (1<<18)));
    Arena    p[3]  = {};
    LineInfo r[3]  = {};
    for (i32 i = 0; i < countof(r); i++) {
        p[i] = room(ROOM_LINES+i, i<2 ? need.perm : (iz)(seed>>32 & 0xffff));
        byte *was = p[i].beg;
        r[i] = lineinfo(&p[i], i<2 ? roomy : tight, in);
        assert(!r[i].err.len || p[i].beg==was);
        fuzzlinecheck(&r[i], in);
        if (i==2 && endswith(r[i].err, " is too large")) {
            break;
        }
        assert(r[i].err==r[0].err && r[i].rows.len==r[0].rows.len);
        assert(r[i].files.len==r[0].files.len && r[i].map==r[0].map);
        iz size = r[0].rows.len*(iz)sizeof(LineRow);
        assert(!size || !memcmp(r[i].rows.data, r[0].rows.data, (uz)size));
        for (iz k = 0; k < r[0].files.len; k++) {
            assert(r[i].files[k].path == r[0].files[k].path);
        }
    }
}

// A frame made up: any word, most of them small enough for addresses.
struct FuzzFrame {
    u64 seed;
    iz  mem;
};

static DwWord fuzzword(void *ctx, i32 kind, u64 i)
{
    FuzzFrame *f = (FuzzFrame *)ctx;
    u64        h = (f->seed ^ (i*4 + (u64)kind)) * 0x9e3779b97f4a7c15;
    DwWord     r = {};
    r.ok   = (h>>60) != 0;
    r.size = h>>59&1 ? 8 : 4;
    r.u    = h>>56&7 ? (h>>16) % (u64)(f->mem+1) : h;
    r.u    = r.size==4 ? (u32)r.u : r.u;
    return r;
}

static Str fuzznamed(void *, u64 i)
{
    return i&1 ? Str("f") : Str{};
}

static void fuzzrows(Slice<DwRow> rows)
{
    for (iz i = 0; i < rows.len; i++) {
        DwRow *r = &rows[i];
        assert(r->depth>=0 && r->depth<=DW_DEEP && (!i || r->depth<=r[-1].depth+1));
        assert(!i || r->depth<=r[-1].depth || r[-1].open);
        assert(!r->value.len || !r->why.len);
        assert(!r->open || r->kids);
        assert(r->name.len<=DW_VALUE && r->value.len<=4*DW_VALUE);
    }
    assert(rows.len <= DW_ROWS+DW_DEEP);
}

static iz fuzzplaced(void *ctx, u64 i)
{
    return i&1 ? (iz)(i%(u64)(((FuzzFrame *)ctx)->mem+1)) : -1;
}

// Whether a row is to be the same by its path: not one that there was no
// work left for, nor a variable without a type, which only damaged info has,
// and after which a constant of its name is found.
static b32 fuzzsure(DwView *v, DwRow *r)
{
    return v->d->work>0 && r->why!=dwspent && (r->type.len || !r->why.len);
}

// The unit's globals: a path, where one has it, is to it.
static void fuzzglobals(DwView *v, Arena perm, Arena scratch, Slice<DwOpen> open)
{
    v->d->work = DW_LOOK/8;
    Slice<DwRow> all = dwlistglobals(v, &perm, scratch, open);
    fuzzrows(all);
    for (iz k = 0; k<all.len && k<16; k++) {
        if (!all[k].depth && all[k].path.len && v->d->work>0) {
            Slice<DwRow> is = dwlistpath(v, &perm, scratch, all[k].path, {});
            fuzzrows(is);
            assert(!is.len || is[0].more || !fuzzsure(v, &is[0]) || !fuzzsure(v, &all[k]) ||
                   is[0].value==all[k].value);
        }
    }
}

// Whether a row's path is to what the row shows. The text is made apart from
// the scratch, which dwvalue has a copy of.
static b32 fuzzsame(DwView *v, Arena perm, Arena scratch, DwRow *r)
{
    DwObj o   = dwfind(v, &scratch, r->path);
    Str   why = dwunread(v, &o);
    Buf   b(&perm, 256);
    if (!why.len) {
        dwvalue(v, scratch, &b, &o);
    }
    return why==dwspent || !fuzzsure(v, r) || (why==r->why && finish(&b)==r->value);
}

// The variables of a call at some places, opened two levels deep. Each
// value is the same by its path, as long as there is work left for it,
// but for members', two of which may have one name here.
static void fuzzvars(Arena a, DwInfo *d, LineInfo *li, LineInput *in, Str mem, u64 seed,
                     FuzzExtra *extra)
{
    FuzzFrame f    = {seed, mem.len};
    Arena     rows = room(ROOM_ROWS, 1<<20);
    Arena     tmp  = room(ROOM_MORE, 2<<20);
    ViewErr   none = {};
    ViewErr   err  = {};
    ViewRules *rules = viewparse(&a, 0, extra->rules.data ? extra->rules : usual, &err, 1);
    assert(!err.why.len == !err.line && (!err.why.len || !rules));
    rules = viewparse(&a, rules, libcxx, &none, 0);
    assert(rules && !none.why.len);
    for (i32 i = 0; i < 4; i++) {
        iz     n   = (iz)(seed>>(8*i) & 0xffff);
        DwSpan *s  = d->spans.len ? &d->spans[n % d->spans.len] : 0;
        iz     at  = s && i%2 ? s->at : li->rows[n % li->rows.len].at;
        Arena  perm = rows;
        Arena  x    = tmp;
        DwView v    = {};
        v.d     = d;
        v.mem   = mem;
        v.read  = fuzzword;
        v.namer = fuzznamed;
        v.placer = fuzzplaced;
        v.ctx   = &f;
        v.pc    = (u64)(at - in->code);
        v.call  = dwcallat(d, at);
        v.rules = i<3 ? rules : 0;
        v.hex   = seed>>(44+i) & 1;
        v.early = seed>>(40+i) & 1;
        dwview(&v, &x);
        d->work = DW_LOOK/8;
        Slice<DwRow>  all  = dwlistvars(&v, &perm, x, {});
        Slice<DwOpen> open = {};
        fuzzrows(all);
        b32 spent = 0;  // the rows' own work, so that some may not tell
        for (i32 level = 0; level < 2; level++) {
            for (iz k = 0; k<all.len && open.len<8; k++) {
                if (all[k].kids && !all[k].open) {
                    DwOpen o = {};
                    o.path = all[k].path;
                    o.most = (i32)(seed>>(k%60) & 7);
                    open = push(&perm, open, o);
                }
            }
            d->work = DW_LOOK/8;
            all = dwlistvars(&v, &perm, x, open);
            spent = d->work <= 0;
            fuzzrows(all);
        }
        fuzzglobals(&v, perm, x, open);
        d->work = DW_LOOK/8;
        for (iz k = 0; k<all.len && k<24; k++) {
            if (all[k].more || !all[k].path.len || all[k].path.len>1000 || d->work<=0) {
                continue;
            }
            Arena t    = x;
            b32   same = fuzzsame(&v, perm, x, &all[k]);
            assert(same || spent || find(all[k].path, ".")>=0 || find(all[k].path, "->")>=0);
            static Str tails[] = {"->x", "[3]", ".a.b", "[-1]", "[99999999999999999999]", "#2"};
            Str path = concat(&t, all[k].path, tails[(seed+(u64)k) % countof(tails)]);
            fuzzrows(dwlistpath(&v, &perm, t, path, open));
            assert(!v.deep);
        }
        for (Str rest = extra->watch; rest.len;) {
            Cut   c   = cut(rest, '\n');
            Arena out = perm;
            rest = c.tail;
            d->work = DW_LOOK/8;
            Slice<DwOpen> more = push(&out, Slice<DwOpen>{}, DwOpen{c.head, 5});
            fuzzrows(dwlistpath(&v, &out, x, c.head, more));
            assert(!v.deep);
        }
    }
}

// The locals of some functions of a module that Swashm takes, by its
// name section, and names as MoonBit makes them.
static void fuzzlocals(Arena a, swashm_Module *m, Str wasm, u64 seed)
{
    for (Str rest = wasm; rest.len;) {  // names wherever they are
        iz  at = find(rest, "_M0");
        Str s  = at<0 ? Str{} : cuthead(rest, at);
        rest = cuthead(s, s.len<3 ? s.len : 3);
        Arena t  = a;
        Str   is = mbtname(&t, takehead(s, s.len<300 ? s.len : 300));
        assert(!s.len || is.len);
        assert(is.len <= 4*300+64);
    }
    Arena          mem   = room(ROOM_STORE, 1<<20);
    swashm_Arena   sa    = {(char *)mem.beg, (char *)mem.end};
    swashm_Config  sc    = {};
    swashm_Store  *store = swashm_newstore(&sa, &sc);
    LineCode       code  = linewalk(wasm);
    for (i32 i = 0; i<3 && store && code.count; i++) {
        Arena            t = a;
        iz               n = (iz)(seed>>(16*i) & 0xffff) % (code.count+8);
        swashm_DebugFunc f = swashm_debugfunc(m, (i32)n);
        if (f.funcidx<0 || f.nlocals>5000) {
            continue;
        }
        Arena    rows = room(ROOM_ROWS, 1<<20);
        WasmView v    = {};
        v.store  = store;
        v.module = m;
        v.wasm   = wasm;
        v.func   = f.funcidx;
        v.pc     = (i64)f.body + (i64)(seed>>20 & 63);
        v.nvals  = (iz)f.nlocals;
        v.vals   = alloc<swashm_Val>(&t, v.nvals);
        for (iz k = 0; k < v.nvals; k++) {
            static swashm_Type types[] = {SWASHM_I32, SWASHM_I64, SWASHM_F32, SWASHM_F64};
            i32 which = (i32)(seed>>(k%60) & 7);
            v.vals[k].type = which<4 ? types[which] : (swashm_Type)SWASHM_ANYREF;
            v.vals[k].as.i64 = which<4 ? (i64)seed : 0;
        }
        wasmview(&v, &t, room(ROOM_WORK, 16<<20));
        Slice<DwRow> all = wasmlistvars(&v, &rows, t, {});
        fuzzrows(all);
        fuzzrows(wasmlistglobals(&v, &rows, t, {}));
        for (iz k = 0; k<all.len && k<16; k++) {
            if (all[k].path.len) {
                fuzzrows(wasmlistpath(&v, &rows, t, all[k].path, {}));
            }
        }
    }
}

// Names of types, of what the input has last, by its zeros.
static void fuzznames(Arena a, Str in)
{
    Str rest = cuthead(in, in.len<2000 ? 0 : in.len-2000);
    for (i32 n = 0; n<20 && rest.len; n++) {
        Arena t = a;
        Cut   c = cut(rest, 0);
        Str   r = demangled(&t, c.head);
        assert(r.len <= (c.head.len<DM_ROOM ? DM_ROOM : c.head.len));
        rest = c.tail;
    }
}

// The code of a module that Swashm takes: what Swashm has a site for, all but
// dead code, is an instruction, each function ends where it should, and its
// blocks are in others.
static void fuzzcode(Arena a, swashm_Module *m, Str wasm, u64 seed)
{
    ExnCode *c = exncode(carve(&a, 32<<20), m);
    ExnView  g = {};
    g.code = c;
    for (i32 k = 0; k<64 && c->nfuncs>c->nimports; k++) {
        i32              n = c->nfuncs - c->nimports;
        i32              f = c->nimports + (n<=64 ? k%n : (i32)((seed>>k)%(u64)n));
        swashm_DebugFunc d = swashm_debugfunc(m, f);
        Slice<InstBlock> b = exnblocks(c, f);
        iz             end = (iz)(d.body + d.size);
        if (!fits(&c->perm, 1<<20)) {
            break;
        }
        assert(b.len && b[0].body==(iz)d.start && b[0].end==end-1);
        for (iz i = 1; i < b.len; i++) {
            InstBlock up = b[b[i].up];
            assert(b[i].up<i && b[i].begin>b[i-1].begin && b[i].body>b[i].begin);
            assert(b[i].end>=b[i].body && b[i].begin>=up.body && b[i].end<up.end);
            assert(!b[i].other || (b[i].other>=b[i].body && b[i].other<b[i].end));
        }
        iz site = (iz)swashm_debugsite(m, b[0].body);
        for (iz at = b[0].body; at < end;) {
            Inst i  = instat(c->ops, wasm, at);
            i32  in = instblockat(b, at);
            assert(i.next>at && i.next<=end && (site<0 || site>=at));
            assert(b[in].end>=at && (!in || b[in].begin<at));
            site = site==at ? (iz)swashm_debugsite(m, at+1) : site;
            at   = i.next;
        }
        exnsetjmp(&g, f, (i32)(seed & 3));
    }
    i32 sp = globalnamed(m, "__stack_pointer");
    assert(sp >= -1);
    Slice<WasmExport> e = wasmexports(wasm, &a, seed%5);
    assert(e.len <= swashm_exportcount(m));
}

static int fuzztraps(swashm_Call *c)  // what an import does
{
    return swashm_trap(c, {});
}

static int fuzzstops(void *, swashm_DebugEvent *)
{
    return SWASHM_DEBUG_SUSPEND;
}

struct FuzzGuest {
    swashm_Exec     *exec;
    swashm_Instance *inst;  // or null
};

// An instance of a module that Swashm takes, if it imports only functions
// and tags.
static FuzzGuest fuzzguest(Arena a, swashm_Module *m)
{
    FuzzGuest      r       = {};
    Arena          mem     = room(ROOM_STORE);
    swashm_Arena   sa      = {(char *)mem.beg, (char *)mem.end};
    swashm_Config  sc      = {};
    swashm_Store  *store   = swashm_newstore(&sa, &sc);
    iz             n       = (iz)swashm_importcount(m);
    swashm_Extern *imports = alloc<swashm_Extern>(&a, n);
    for (iz i = 0; i < n; i++) {
        swashm_FuncType *t = store ? swashm_importtype(store, m, i) : 0;
        imports[i].kind = swashm_importinfo(m, i).type.kind;
        if (t && imports[i].kind==SWASHM_EXTERN_FUNC) {
            imports[i].as.func = swashm_newfunc(store, t, fuzztraps, 0);
        } else if (t && imports[i].kind==SWASHM_EXTERN_TAG) {
            imports[i].as.tag = swashm_newtag(store, t);
        } else {
            return r;
        }
    }
    r.exec = store ? swashm_newexec(store, 0) : 0;
    if (r.exec) {
        swashm_setfuel(r.exec, 1<<16);
        swashm_Result is = swashm_instantiate(r.exec, m, imports, n);
        if (is.resumable) {
            swashm_abandon(r.exec);
        }
        swashm_debughook(r.exec, fuzzstops, 0);
        r.inst = is.instance;
    }
    return r;
}

static void fuzzpoke(ExnView *g, u64 at, u64 v, i32 size)
{
    for (i32 i = 0; i < size; i++) {
        g->mem[(iz)at+i] = (u8)(v >> (8*i));
    }
}

struct FuzzTypes {      // what the memory has of C++'s types
    i32 len;
    u64 types[64];      // type_infos,
    u64 vtables[64];    //   and where an object of each has its first word to, or 0
};

static void fuzztypes(ExnView *g, FuzzTypes *r)
{
    u64 p   = (u64)g->ptr;
    u64 end = (u64)g->mem.len<(1<<18) ? (u64)g->mem.len : 1<<18;
    for (u64 at = p; at<end && r->len<countof(r->types); at += p) {
        if (tikind(g, at) != TI_NONE) {
            r->types[r->len++] = at;
        }
    }
    for (u64 at = 2*p; at < end; at += p) {
        u64 v = exnptr(g, at);
        for (i32 i = 0; i<r->len && v; i++) {
            if (r->types[i]==v && !exnptr(g, at-p)) {
                r->vtables[i] = at + p;
            }
        }
    }
    for (i32 i = 0; i < 8*r->len; i++) {  // whether one catches another
        u64 want   = r->types[i/8];
        u64 thrown = r->types[(i%8 ? i*i : i/8) % r->len];
        g->work = EXN_TYPES;
        b32 is = ticatches(g, want, thrown, end/2);
        assert(is || want!=thrown || tikind(g, want)==TI_FUNCTION);
        tiexception(g, thrown, end/2);
        assert(g->work > -1000);
    }
}

// Something to throw: C++'s, of a type that there is or of none, a longjmp's,
// or whatever is there.
static Exn fuzzexn(ExnView *g, FuzzTypes *t, u32 tag, u64 *rng)
{
    u64 p   = (u64)g->ptr;
    u64 r   = *rng = *rng*1111111111111111111u + 1;
    u64 ue  = (u64)g->mem.len/2 & ~(u64)7;
    i32 how = (i32)(r>>60);
    if (how<2 || ue<256) {
        Exn e = {EXN_FOREIGN, tag, 1, r>>40, 0, 0, 0, 0, 0};
        return how&1 ? e : exnread(g, tag, r>>40, (i32)(r>>32 & 3));
    } else if (how < 5) {
        fuzzpoke(g, ue-2*p, r>>20 & 0xff, (i32)p);  // whose setjmp it is,
        fuzzpoke(g, ue-p,   r>>28 & 3,    4);       //   and which of its
        fuzzpoke(g, ue,     ue-2*p,       (i32)p);
        fuzzpoke(g, ue+p,   r>>8  & 0xff, 4);
        return exnread(g, tag, ue, 1);
    }
    i32 k = t->len ? (i32)((r>>32) % (u64)t->len) : 0;
    fuzzpoke(g, ue-(p==4 ? 48 : 80), t->len ? t->types[k] : r>>44, (i32)p);
    fuzzpoke(g, ue-(p==4 ? 28 : 40), r>>30 & 3, 4);
    fuzzpoke(g, ue-(p==4 ? 4  : 88), how>12 ? ue+32 : 1, (i32)p);
    fuzzpoke(g, ue, (u64)0x434c4e47432b2b00 | (how>12), 8);
    fuzzpoke(g, ue+32, t->len ? t->vtables[k] : r>>45, (i32)p);
    for (i32 i = 1; i < 8; i++) {                   // the rest is addresses, too
        fuzzpoke(g, ue+32+p*(u64)i, r>>(5*i) & 0x3ffff, (i32)p);
    }
    return exnread(g, tag, ue, 1);
}

struct FuzzTry {
    i32 func;
    i32 block;
    u32 tag;    // of its first clause
};

// The try_tables of a module: those whose first clause is for a tag, and those
// that are for any, which are mostly cleanups.
static Slice<FuzzTry> fuzztries(Arena *a, ExnCode *c, b32 any)
{
    Slice<FuzzTry> r = {};
    for (i32 f = c->nimports; f<c->nfuncs && fits(&c->perm, 1<<20) && r.len<10000; f++) {
        Slice<InstBlock> b = exnblocks(c, f);
        for (i32 i = 1; i < b.len; i++) {
            DwCur     v = {c->wasm, b[i].vec};
            u64       n = b[i].op==WASM_TRYTABLE ? dwuleb(&v) : 0;
            InstCatch h = n ? instcatch(&v) : InstCatch{};
            if (n && any==(h.kind>1)) {
                r = push(a, r, FuzzTry{f, i, any ? 0 : (u32)h.tag});
            }
        }
    }
    return r;
}

// Call a function, and have it stop at an instruction, or if it doesn't come
// to that, at its first.
static swashm_Result fuzzstop(Arena a, FuzzGuest g, i32 func, swashm_Signature sig, iz at)
{
    swashm_Result r       = {};
    swashm_Val   *args    = alloc<swashm_Val>(&a, sig.nparams);
    swashm_Val   *results = alloc<swashm_Val>(&a, sig.nresults);
    for (i32 i = 0; i < sig.nparams; i++) {
        args[i].type = sig.params[i];
    }
    for (i32 i = 0; i<2 && r.status!=SWASHM_DEBUGSTOP; i++) {
        if (r.resumable) {
            swashm_abandon(g.exec);
        }
        swashm_setfuel(g.exec, 1<<16);
        swashm_debugmark(g.inst, at, i ? 0 : SWASHM_MARK_BREAK);
        swashm_debugstep(g.exec, i ? SWASHM_STEP_INTO : SWASHM_STEP_NONE, 0);
        r = swashm_call(g.exec, swashm_funcof(g.inst, func), args, sig.nparams, results, sig.nresults);
    }
    swashm_debugmark(g.inst, at, 0);
    return r;
}

// Something thrown in try_tables. What is told of it has to end, and to be in
// the function.
static void fuzzthrows(Arena a, swashm_Module *m, Str wasm, u64 seed)
{
    ExnCode       *c      = exncode(carve(&a, 32<<20), m);
    FuzzGuest      g      = fuzzguest(a, m);
    FuzzTypes     *have   = alloc<FuzzTypes>(&a);
    Slice<FuzzTry> all[2] = {};
    ExnView        v      = {};
    swashm_Extern  mem    = {};
    i32            work   = EXN_WORK;
    v.code = c;
    v.exec = g.exec;
    v.ptr  = 4;
    mem.kind      = SWASHM_EXTERN_MEMORY;
    mem.as.memory = g.inst ? swashm_memoryof(g.inst, 0) : 0;
    if (mem.as.memory) {
        v.mem = fromswashm(swashm_membytes(mem.as.memory));
        v.ptr = swashm_externtype(mem).flags&SWASHM_ADDR64 ? 8 : 4;
        fuzztypes(&v, have);
    }
    if (g.inst) {
        all[0] = fuzztries(&a, c, 0);
        all[1] = fuzztries(&a, c, 1);
    }
    for (i32 i = 0; i<8 && all[0].len+all[1].len && work>0; i++) {
        Slice<FuzzTry> from = all[all[0].len ? all[1].len && i%4==3 : 1];
        Arena          t    = a;
        FuzzTry        in   = from[(iz)((seed>>7) % (u64)from.len)];
        InstBlock      b    = exnblocks(c, in.func)[in.block];
        iz             last = exnblocks(c, in.func)[0].end;
        iz             body = exnblocks(c, in.func)[0].body;
        Slice<iz>      at   = {};
        for (iz pc = b.body; pc <= b.end;) {
            at = push(&t, at, pc);
            pc = instat(c->ops, wasm, pc).next;
        }
        iz                place = at[(iz)((seed>>33) % (u64)at.len)];
        swashm_Result     r     = fuzzstop(t, g, in.func, c->sigs[in.func], place);
        swashm_DebugFrame f     = {};
        b32 stopped = r.status==SWASHM_DEBUGSTOP && swashm_debugframes(g.exec, &f, 1)==1;
        for (i32 k = 0; k<6 && stopped && work>0; k++) {
            Arena s    = t;
            Arena perm = carve(&s, 1<<20);
            Exn   e    = fuzzexn(&v, have, in.tag, &seed);
            v.frames   = &f;
            v.nframes  = 1;
            f.frame.offset = k ? at[(iz)((seed>>33) % (u64)at.len)] : place;
            Forecast w = exnforecast(&v, &e, &perm, s);
            work -= EXN_WORK - v.work;
            assert(w.will>=WILL_UNKNOWN && w.will<=WILL_LEAVE);
            assert(w.will==WILL_LEAVE ? w.frame==-1 && !w.at : !w.frame);
            assert(w.will==WILL_LEAVE || (w.at>=body && w.at<=last));
            assert(w.passed.len<=EXN_PADS && w.label>=0);
            for (iz p = 0; p < w.passed.len; p++) {
                assert(w.passed[p].at>=body  && w.passed[p].at<=last);
                assert(w.passed[p].beg>=body && w.passed[p].beg<=last);
            }
            Str what = exnwhat(&v, &e, &perm, s);
            assert(what.len <= EXN_TEXT);
            exnsetjmp(&v, in.func, w.label);
        }
        if (r.resumable) {
            swashm_abandon(g.exec);
        }
        seed = seed*1111111111111111111u + 1;
    }
}

// The debugger's places in a module that Swashm takes: sites of its
// functions, in order, on lines of its own files, as are those that
// breakpoints go to.
static void fuzzplaces(Arena a, Str wasm, LineInput *in, u64 seed, FuzzExtra *extra)
{
    Arena perm = room(ROOM_MODULE, wasm.len*SWASHM_LOAD_PERM_PER_BYTE_DEBUG +
                                   SWASHM_LOAD_PERM_FIXED);
    Arena work = room(ROOM_LOAD, wasm.len*SWASHM_LOAD_SCRATCH_PER_BYTE_DEBUG +
                                 SWASHM_LOAD_SCRATCH_FIXED + (1<<18));
    swashm_Arena      pa = {(char *)perm.beg, (char *)perm.end};
    swashm_Arena      wa = {(char *)work.beg, (char *)work.end};
    swashm_LoadConfig lc = {0, SWASHM_LOAD_DEBUG};
    swashm_Module    *m  = swashm_load(&pa, wa, {wasm.data, wasm.len}, &lc).module;
    LineInfo          li = {};
    if (m) {
        Arena t = room(ROOM_WORK, linesize(in->line.len, in->map.len).scratch);
        li = lineinfo(&a, t, in);
    }
    DwInfo d    = {};
    DwSize need = dwsize(in);
    Arena  info = room(ROOM_INFO, need.perm);
    if (li.rows.len) {
        d = dwindex(&info, room(ROOM_WORK, need.scratch), in, &li);
    }
    if (m) {
        assert(dbgbytes(m) == wasm);
        fuzzlocals(a, m, wasm, seed);
        fuzzcode(a, m, wasm, seed);
        fuzzthrows(a, m, wasm, seed);
    }
    if (!li.rows.len) {
        return;
    }
    fuzzvars(a, &d, &li, in, wasm, seed, extra);

    iz      most = dbgmost(&li, &d, wasm);
    DbgSize size = dbgsize(most, &li, &d);
    Arena   p    = room(ROOM_ROWS, size.perm);
    Arena   s    = room(ROOM_WORK, size.scratch);
    Slice<DbgPlace> all    = dbgplaces(&p, s, &li, &d, m, most);
    Slice<DbgScope> scopes = dbgscopes(&p, s, &li, &d, all);
    for (iz i = 0; i < all.len; i++) {
        DbgPlace *e    = &all[i];
        b32       same = i && e[-1].at==e->at;
        assert(!i || same || e[-1].at<e->at);
        assert(!same || (dwinlined(&d, e->call) && e[-1].call!=e->call &&
                         dwwithin(&d, e->call, e[-1].call)));
        assert(e->call>=-1 && e->call<d.calls.len && e->scope>=0 && e->scope<scopes.len);
        assert((iz)swashm_debugsite(m, e->at)==e->at && linefunc(&li, e->at)>=0);
        assert(e->line>0 && e->file>=0 && li.files[e->file].own);
        assert((same || dbgplaceat(all, e->at)==e) && dbgmine(&li, &d, all, e->at));
    }
    static Str texts[] = {"", "} else {", "for (;;) {", "int f(void)", "x = y;"};
    for (i32 i = 0; i < 16; i++) {
        LineRow *r  = &li.rows[(li.rows.len-1)*i/15];
        i32      at = r->line + (i32)(seed>>(2*i) & 3) - 1;
        i32      to = dbgsettle(scopes, all, r->file, at, texts[i % countof(texts)]);
        b32      is = !to;
        for (iz k = 0; k<all.len && !is; k++) {
            is = all[k].file==r->file && all[k].line==to && all[k].flags&PLACE_BREAK;
        }
        assert(is && (!to || to>=at));
        LineRow *w = dbgwhere(&li, r->at);
        assert(!w || (w->line && w->at<=r->at));
    }
}

// A module; or a source map, which begins with a '{'; or else a module's
// sections apart, after seven lengths of two bytes each: of its code,
// which is only made up, then .debug_line, _info, _abbrev, _line_str,
// _str and _str_offsets.
static void fuzzinput(Arena a, Str in)
{
    FuzzExtra extra = {};
    LineInput li   = {};
    u64       seed = hash(in);
    li.mapdir = seed&1 ? Str("/maps") : Str("maps");
    fuzznames(a, in);
    if (startswith(in, Str{(u8 *)"\0asm", 4})) {
        LineCode code = linewalk(in);
        assert(code.off>=0 && code.len>=0 && code.off+code.len<=in.len);
        assert(code.count>=0 && code.count<=code.len && code.largest<=code.len);
        li.code    = code.off;
        li.codelen = code.len;
        li.funcs   = linefuncs(&a, in, code);
        for (DwCur c = {in, 8}; !c.bad && c.at<in.len;) {
            u64 id   = dwint(&c, 1);
            Str body = dwbytes(&c, dwuleb(&c));
            if (!id) {
                DwCur s    = {body};
                Str   name = dwbytes(&s, dwuleb(&s));
                Str   data = cuthead(body, s.at);
                linesection(&li, name, data);
                extra.rules = name=="rules" ? data : extra.rules;
                extra.watch = name=="watch" ? data : extra.watch;
            }
        }
        Arena t = a;
        fuzzlines(&li, seed);
        fuzzplaces(t, in, &li, seed, &extra);
        return;
    }

    li.code    = 1000;
    li.codelen = 4000;
    if (startswith(in, "{")) {
        li.map = in;
    } else if (in.len >= 14) {
        Str *to[] = {&li.line, &li.info, &li.abbrev, &li.linestr, &li.str, &li.stroff};
        li.codelen = in[0] | in[1]<<8;
        Str rest   = cuthead(in, 14);
        for (iz i = 0; i < countof(to); i++) {
            iz n = in[2*i+2] | in[2*i+3]<<8;
            n = n<rest.len ? n : rest.len;
            *to[i] = takehead(rest, n);
            rest   = cuthead(rest, n);
        }
    }
    li.funcs.cap  = li.codelen/16;
    li.funcs.data = alloc<LineFunc>(&a, li.funcs.cap);
    for (iz at = 1; li.funcs.len<li.funcs.cap && at+3<=li.codelen;) {
        iz       len = 3 + (iz)(seed>>(li.funcs.len%50) & 255);
        LineFunc f   = {};
        f.beg = (u32)(li.code + at);
        f.end = (u32)(li.code + (at+len<li.codelen ? at+len : li.codelen));
        li.funcs.data[li.funcs.len++] = f;
        at += len;
    }
    fuzzlines(&li, seed);
}


// Running it

static void fuzzone(Str in)
{
    if (!usual.data) {
        usual = testfile(TESTS, "../example.views");
        for (i32 i = 0; i < ROOM_COUNT; i++) {
            byte *mem = (byte *)malloc((uz)ROOM_SIZE);
            #if PROSPERO_ARENACHECK
            if (i < ROOM_MODULE) {
                arenablank(mem, mem+ROOM_SIZE);  // poisoned until allocated, and checked
            }
            #endif
            rooms[i].beg = mem;
            rooms[i].end = mem + ROOM_SIZE;
        }
    }
    u8 *exact = (u8 *)malloc((uz)in.len + !in.len);  // so that overreads show
    if (in.len) {
        memcpy(exact, in.data, (uz)in.len);
    }
    fuzzinput(room(ROOM_ALL), {exact, in.len});
    free(exact);
}

#if WASM_DEBUG_FUZZ
extern "C" int LLVMFuzzerTestOneInput(u8 const *data, uz len)
{
    fuzzone({(u8 *)data, (iz)len});
    return 0;
}
#else
int main(int argc, char **argv)
{
    for (i32 i = 1; i < argc; i++) {
        Arena a  = newarena(os_reserve((iz)1<<30));
        Str   in = readfile(&a, argv[i]);
        printf("%s\n", argv[i]);
        fflush(stdout);
        if (!in.data) {
            printf("cannot read it\n");
            return 1;
        }
        fuzzone(in);
        os_release(a.region);
    }
    printf("%d inputs\n", argc-1);
    return argc < 2;
}
#endif
