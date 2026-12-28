// functions.cpp: a module's functions by name, and where their calls begin
//
// For breakpoints on functions. A name is as the source has it, with the
// scopes that it is in, and all that have it count: overloads, a static one
// in each of several sources, and each copy that was put inline. Of those
// without debug info it's the linker's, as for libc's.
//
// The names take the reader of the debug info, which the guest may be at too
// (Dbg), so they are found as the module is loaded. Where a call begins
// (fnpoints) takes only what doesn't change, so it can be asked at any time.
//
// This is free and unencumbered software released into the public domain.

struct FnCode {  // one of a function's: its own, or where it's inline
    i32 next;    // the next of the same name in FnTable.codes, or -1
    i32 call;    // in DwInfo.calls, or -1 for one without debug info
    u32 at;      // its first byte in the module's file
};

struct FnName {
    Str name;
    i32 file;    // where it's defined: in LineInfo.files, or -1,
    i32 line;    //   and 0
    b32 own;     // in the user's own code
    i32 first;   // in FnTable.codes,
    i32 last;    //   up to this
};

struct FnTable {
    Slice<FnName> names;  // sorted
    Slice<FnCode> codes;
};

static b32 fnless(FnName *a, FnName *b)
{
    iz n = a->name.len<b->name.len ? a->name.len : b->name.len;
    for (iz i = 0; i < n; i++) {
        u8 x = lowercase(a->name[i]);
        u8 y = lowercase(b->name[i]);
        if (x != y) {
            return x < y;
        }
    }
    return a->name.len < b->name.len;
}

static void fnadd(FnTable *t, Arena *perm, i32 i, FnCode c)  // to the name at i
{
    i32 k = (i32)t->codes.len;
    c.next   = -1;
    t->codes = push(perm, t->codes, c);
    if (t->names[i].last >= 0) {
        t->codes[t->names[i].last].next = k;
    } else {
        t->names[i].first = k;
    }
    t->names[i].last = k;
}

// The place of a name in the table, where it is from now on.
static i32 fnnamed(FnTable *t, Map<i32> **map, Arena *perm, Arena *a, Str name)
{
    i32 *i = upsert(map, name, a);  // from 1
    if (!*i) {
        t->names = push(perm, t->names, FnName{name, -1, 0, 0, -1, -1});
        *i = (i32)t->names.len;
    }
    return *i - 1;
}

struct FnKnown {  // a function's entry in the debug info, whose name was read
    i32 off;
    i32 name;     // in FnTable.names, or -1 for none
};

static FnTable fntable(Dbg *g, Arena *perm, Arena scratch)
{
    DwInfo   *d   = &g->vars;
    FnTable   r   = {};
    Map<i32> *map = 0;
    iz        n   = d->calls.len;
    u32      *at  = alloc<u32>(&scratch, n);  // where each one's code begins, or 0
    for (iz i = 0; i < d->spans.len; i++) {
        i32 k = d->spans[i].call;
        for (; k>=0 && !at[k]; k = d->calls[k].up) {
            at[k] = d->spans[i].at;
        }
    }

    // One that is inline in many places has its name read once
    i32 exp = 4;
    for (; (iz)1<<exp < 2*n; exp++) {}
    FnKnown *known = alloc<FnKnown>(&scratch, (iz)1<<exp);
    for (iz i = 0; i < n; i++) {
        DwCall *c = &d->calls[i];
        if (!at[i] || (c->up>=0 && !c->origin)) {
            continue;
        }
        i32 off = c->up<0 ? c->off : c->origin;
        u32 h   = (u32)off*0x9e3779b1 >> (32-exp);
        for (; known[h].off && known[h].off!=off; h = (h+1) & ((1u<<exp)-1)) {}
        if (!known[h].off) {
            d->work = DW_LOOK;
            DwDie e    = dwentry(d, off);
            Str   name = dwname(d, e).len ? dwwhole(d, perm, e) : Str{};
            known[h] = {off, -1};
            if (name.len && !startswith(name, "__clang_trap_msg$")) {
                i32     k = fnnamed(&r, &map, perm, &scratch, name);
                FnName *f = &r.names[k];
                DwDecl  l = f->line ? DwDecl{-1, 0} : dwdecl(d, &g->src, off);
                if (l.file >= 0) {
                    f->file = l.file;
                    f->line = l.line;
                    f->own  = g->src.files[l.file].own;
                }
                known[h].name = k;
            }
        }
        if (known[h].name >= 0) {
            fnadd(&r, perm, known[h].name, {-1, (i32)i, at[i]});
        }
    }

    swashm_Module *m = g->module;
    for (i32 i = swashm_debuginfo(m).nfuncimports;; i++) {
        swashm_DebugFunc f = swashm_debugfunc(m, i);
        if (f.funcidx < 0) {
            break;
        } else if (f.name.len && dwcallat(d, f.start)<0) {
            i32 k = fnnamed(&r, &map, perm, &scratch, fromswashm(f.name));
            fnadd(&r, perm, k, {-1, -1, (u32)f.start});
        }
    }
    sort(r.names.data, r.names.len, fnless, scratch);
    return r;
}

static FnName *fnfind(FnTable *t, Str name)  // or null
{
    for (iz i = 0; i < t->names.len; i++) {
        if (t->names[i].name == name) {
            return &t->names[i];
        }
    }
    return 0;
}

// The name itself, without the scopes before it, or what it takes, which the
// linker has too.
static Str fnbase(Str name)
{
    iz par = find(name, "(");
    par = par>0 && !endswith(takehead(name, par), "operator") ? par : name.len;
    Str r = takehead(name, par);
    return cuthead(r, dwscopelen(r));
}

enum : i32 { FN_RANKS = 6 };

// How well a function's name fits what the user typed, from 0, or -1 if that
// isn't in it: first those that it's the name of, then the user's own.
static i32 fnrank(FnName *f, Str want)
{
    if (findfold(f->name, want) < 0) {
        return -1;
    }
    Str base = fnbase(f->name);
    if (want.len && (equalfold(f->name, want) || equalfold(base, want))) {
        return !f->own;
    }
    b32 head = base.len>=want.len && equalfold(takehead(base, want.len), want);
    return 2 + 2*!f->own + !head;
}

// Have c be of one of the functions of the module.
static void fnenter(DbgCode *c, Dbg *g, iz func, Arena *a)
{
    *c = {};
    c->li   = &g->src;
    c->d    = &g->vars;
    c->m    = g->module;
    c->wasm = g->wasm;
    c->f    = g->src.funcs[func];
    c->pe   = lineprologue(c->li, func);
    c->lo   = linefirst(c->li, c->f.beg);
    c->hi   = linefirst(c->li, c->f.end);
    c->work = (i64)1 << 24;
    c->lost = 1;
    c->rows = alloc<DbgRow>(a, c->hi - c->lo);
    for (iz i = c->lo; i < c->hi; i++) {  // for dbgloopof
        c->rows[i-c->lo].call = dwcallat(c->d, (iz)c->li->rows[i].at);
    }
    if (dbgloops(c)) {
        dbgnests(c, a);
    }
}

// Where a function begins to do something, which each call comes to once:
// past its prologue, for its parameters to show, but ahead of a loop that it
// begins with.
static iz fnstart(DbgCode *c, FnCode *f)
{
    b32 in   = dwinlined(c->d, f->call);
    iz  from = (iz)f->at<c->pe ? c->pe : (iz)f->at;
    iz  r    = 0;
    for (iz n = dbgloopat(c, from); n >= 0; n = dbgloopup(c, c->nests[n].up)) {
        b32 its = !in || (c->nests[n].at>=f->at && dbgloopof(c, n, f->call));
        r = its ? (iz)c->nests[n].at : r;
    }
    return r ? r : in ? dbgbegins(c, from, f->call) : dbgsite(c, from, 1);
}

struct FnSite {  // of an inlined call's
    u32 at;      // where the part of the call's code that it's in begins
    i32 row;     // whose line it has, in LineInfo.rows
    u32 kind;    // by its statement, and what its instruction is
    b32 begins;  // it may begin a copy: it's at the call's first statement, and
};               //   the caller's code came since the call was at another line

static u32 fnkind(u64 *kinds, i32 exp, u64 h)  // by a hash of what it is
{
    h |= !h;
    u32 i = (u32)(h >> (64-exp));
    for (; kinds[i] && kinds[i]!=h; i = (i+1) & ((1u<<exp)-1)) {}
    kinds[i] = h;
    return i;
}

// Whether most of a call's sites from one to another come again after that, by
// their kinds.
static b32 fnalike(Slice<FnSite> r, iz lo, iz mid, i32 exp, Arena scratch)
{
    u8 *had = alloc<u8>(&scratch, (iz)1<<exp);
    iz  all   = 0;
    iz  again = 0;
    for (iz i = lo; i < mid; i++) {
        all += !had[r[i].kind];
        had[r[i].kind] = 1;
    }
    for (iz i = mid; i < r.len; i++) {
        again += had[r[i].kind];
        had[r[i].kind] = 0;
    }
    return 2*again > all;
}

// The code of a call that is inline, once for each copy of it. If that is in
// a loop which the compiler unrolled, or whose first turn it put before the
// loop, all are one call to the debug info. Each begins at the statement that
// the call began with, after the caller's code, and most of it is the same
// again: the compiler also moves a call's code in between the caller's.
static Slice<FnCode> fncopies(DbgCode *c, FnCode *f, Arena *a, Arena scratch)
{
    enum : iz { MOST = 1<<12, TRIES = 256 };  // sites, and those that may begin one
    LineRow       *rows  = c->li->rows.data;
    i32            first = dbgfirst(c, (iz)f->at, f->call);
    i32            exp   = 13;
    u64           *kinds = alloc<u64>(&scratch, (iz)1<<exp);
    Slice<FnSite>  r     = {};
    Slice<FnCode>  out   = push(a, Slice<FnCode>{}, *f);
    b32            past  = 0;
    b32            left  = 0;
    u32            at    = 0;
    iz             i     = first;
    for (iz k = i<0 ? -1 : dbgnext(c, rows[i].at); k>=0 && r.len<MOST; k = dbgnext(c, k+1)) {
        for (; i+1<c->hi && (iz)rows[i+1].at<=k; i++) {}
        LineRow *l  = &rows[i];
        i32      in = c->rows[i-c->lo].call;
        if (!dwwithin(c->d, in, f->call)) {
            left |= past && l->line;
            at    = 0;
            continue;
        }
        at = at ? at : (u32)k;
        if (!l->line || c->wasm[k]==WASM_END) {
            continue;
        }
        b32 is   = dbgsame(l, rows+first) && l->col==rows[first].col &&
                   in==c->rows[first-c->lo].call;
        u32 of[] = {(u32)l->file, (u32)l->line, l->col, (u32)in, c->wasm[k]};
        u32 kind = fnkind(kinds, exp, hash(Str{(u8 *)of, sizeof(of)}));
        r     = push(&scratch, r, FnSite{at, (i32)i, kind, is && left});
        past  = l->line!=rows[first].line || (past && !(is && left));
        left &= !is;
    }

    iz tries = 0;
    for (iz k = 1, was = 0; k<r.len && tries<TRIES; k++) {
        if (!r[k].begins) {
            continue;
        }
        tries++;
        b32 is = fnalike(r, was, k, exp, scratch);
        for (iz n = dbgloopat(c, rows[r[k].row].at); n>=0 && is; n = dbgloopup(c, c->nests[n].up)) {
            is = c->nests[n].at>rows[r[was].row].at || !dbgloopof(c, n, f->call);  // else its turn
        }
        if (is) {
            out = push(a, out, FnCode{-1, f->call, r[k].at});
            was = k;
        }
    }
    return out;
}

// The points where a function's calls begin: one more than the guest can
// have, at most.
static Slice<DbgPoint> fnpoints(Dbg *g, FnTable *t, FnName *f, Arena *a, Arena scratch)
{
    Slice<DbgPoint> r    = {};
    DbgCode         c    = {};
    iz              func = -1;
    Arena           tmp  = scratch;
    for (i32 k = f->first; k>=0 && r.len<=RUN_POINTS; k = t->codes[k].next) {
        FnCode *e   = &t->codes[k];
        iz      n   = linefunc(&g->src, (iz)e->at);
        if (n < 0) {
            continue;
        } else if (n != func) {  // those in one function follow each other
            func = n;
            tmp  = scratch;
            fnenter(&c, g, n, &tmp);
        }
        Arena         own = tmp;
        Slice<FnCode> all = {e, 1, 1};
        if (dwinlined(c.d, e->call)) {
            Arena t2 = carve(&own, 1<<20);
            all = fncopies(&c, e, &t2, own);
        }
        for (iz i = 0; i<all.len && r.len<=RUN_POINTS; i++) {
            DbgPoint p = {};
            p.file = -1;
            p.at   = fnstart(&c, &all[i]);
            b32 is = e->call>=0 && dwwithin(c.d, dwcallat(c.d, (iz)p.at), e->call);
            p.call = is ? e->call+1 : 0;
            r = push(a, r, p);
        }
    }
    return r;
}
