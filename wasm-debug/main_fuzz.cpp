// main_fuzz.cpp: modules whose debug info is damaged, by a fuzzer
//
//   $ F="-std=c++20 -O2 -Ideps/swashm"
//   $ clang++ $F -fno-math-errno -c -o swashm.o deps/swashm/src/swashm.cpp
//   $ clang++ $F -DWASM_DEBUG_GUEST -c -o guest.o guest.cpp
//   $ F="$F -g -fno-exceptions -fno-rtti -fsanitize=fuzzer,address,undefined"
//   $ F="$F -fsanitize-trap=undefined -DWASM_DEBUG_FUZZ -DPROSPERO_ARENACHECK"
//   $ clang++ $F -o fuzz main_fuzz.cpp guest.o swashm.o -lpthread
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
static void fuzzlines(Arena a, LineInput *in, u64 seed)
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
        fuzzlines(t, &li, seed);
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
    fuzzlines(a, &li, seed);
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
