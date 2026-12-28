// exn.cpp: what an exception is and where it will be caught, before it unwinds
//
// As something is thrown nothing has moved yet: the frames, their locals and
// the memory have all that the unwinder's code will look at. So exnforecast
// plays that ahead. For each frame it finds the try_table around where it is,
// and the clause that takes the exception's tag. Then it follows the landing
// pad's instructions, with a small evaluator, to the first that decides:
// __cxa_begin_catch, so it's caught there, std::terminate, or the throw_ref
// that passes it on. A pad with types asks the C++ personality function. That
// isn't run: the function's table and the type_infos, which it goes by, are
// read here by the same rules. Nothing in the guest changes.
//
// It's a forecast. A destructor on the way that throws itself, or doesn't
// return, overtakes it. And it leans on how LLVM writes pads, version 23 and
// 24 as tested. Where something isn't as that has it, the answer is that it
// isn't known, as for memory that the program has overwritten.
//
// Free of os_*, and wary: all of memory may be anything.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    EXN_WORK  = 1 << 20,  // instructions followed, or types read, for a forecast,
    EXN_TYPES = 1 << 14,  // of that for the clauses of one pad,
    EXN_WHAT  = 1 << 16,  // and for what what() would say,
    EXN_WALK  = 16,       // where so many writes looked through count as one
    EXN_PADS  = 256,      // passed on the way that are noted
};

enum : iz {
    EXN_ROOM = 1 << 16,  // scratch without which it's given up
    EXN_TEXT = 256,      // bytes of what what() says
};

enum : u8 {              // functions of the runtime that are known by name
    RT_NONE,
    RT_BEGINCATCH,       // the handler has its exception
    RT_PERSONALITY,      // picks a pad's clause: the selector
    RT_TERMINATE,
    RT_SETJMP,
    RT_THROW,            // what a throw is in the code that has it
};

struct RtName {
    Str name;
    u8  rt;
};

static RtName const rtnames[] = {
    {"__cxa_begin_catch",               RT_BEGINCATCH},
    {"__cxa_get_exception_ptr",         RT_BEGINCATCH},
    {"__gxx_wasm_personality_v0",       RT_PERSONALITY},
    {"_Unwind_CallPersonality",         RT_PERSONALITY},
    {"std::terminate()",                RT_TERMINATE},
    {"_ZSt9terminatev",                 RT_TERMINATE},
    {"__clang_call_terminate",          RT_TERMINATE},
    {"__cxa_call_terminate",            RT_TERMINATE},
    {"abort",                           RT_TERMINATE},
    {"__wasm_setjmp",                   RT_SETJMP},
    {"__wasm_longjmp",                  RT_THROW},
    {"__cxa_throw",                     RT_THROW},
    {"__cxa_rethrow",                   RT_THROW},
    {"__cxa_rethrow_primary_exception", RT_THROW},
    {"_Unwind_RaiseException",          RT_THROW},
};

struct ExnCode {                     // of a module, made once
    swashm_Module    *module;
    Str               wasm;
    OpMap            *ops;
    i32               nfuncs;
    i32               nimports;      // of those, the first
    u8               *rt;            // RT_* by function
    b32               cpp;           //   C++'s personality function is among them
    swashm_Signature *sigs;          //   and what each takes and gives
    Slice<InstBlock> *blocks;        //   and its blocks, once something needs them,
    Arena             perm;          //   made here
    u64               slow[8];       // types whose what() takes too long to follow
    i32               nslow;
};

static ExnCode *exncode(Arena perm, swashm_Module *m)
{
    ExnCode         *c = alloc<ExnCode>(&perm);
    swashm_DebugInfo d = swashm_debuginfo(m);
    c->module   = m;
    c->wasm     = fromswashm(d.bytes);
    c->ops      = opmap(&perm);
    c->nfuncs   = d.nfuncs;
    c->nimports = d.nfuncimports;
    c->rt       = alloc<u8>(&perm, c->nfuncs);
    c->sigs     = alloc<swashm_Signature>(&perm, c->nfuncs);
    c->blocks   = alloc<Slice<InstBlock>>(&perm, c->nfuncs);
    i32 n = 0;
    for (iz i = 0; i < swashm_importcount(m); i++) {
        swashm_Port p = swashm_importinfo(m, i);
        if (p.type.kind == SWASHM_EXTERN_FUNC) {
            c->sigs[n++] = p.type.sig;
        }
    }
    for (; n < c->nfuncs; n++) {
        swashm_DebugFunc f = swashm_debugfunc(m, n);
        Str           name = fromswashm(f.name);
        c->sigs[n] = swashm_modulesig(m, f.typeidx);
        for (iz k = 0; k<countof(rtnames) && !c->rt[n]; k++) {
            c->rt[n] = name==rtnames[k].name ? rtnames[k].rt : (u8)RT_NONE;
        }
        c->cpp |= c->rt[n] == RT_PERSONALITY;
    }
    c->perm = perm;
    return c;
}

static Slice<InstBlock> exnblocks(ExnCode *c, i32 func)
{
    if (!c->blocks[func].len) {
        c->blocks[func] = instblocks(&c->perm, c->ops, c->wasm, c->module,
                                     swashm_debugfunc(c->module, func));
    }
    return c->blocks[func];
}


// The guest, as it throws or is stopped

struct ExnView {
    ExnCode           *code;
    swashm_Exec       *exec;
    swashm_DebugFrame *frames;       // the innermost first
    iz                 nframes;
    Str                mem;
    i32                ptr;          // a pointer's bytes: 4 or 8
    i32                work;         // left of EXN_WORK
    b32                unsure;       // it came to a type_info that is none
};

struct ExnWord {
    u64 v;
    b32 ok;
};

#ifdef EXN_NOTES
static void exnnote(u64 at, i64 size);  // a test's, which wants to know what is read
#else
static void exnnote(u64, i64) {}
#endif

static ExnWord exnload(ExnView *g, u64 at, i32 size)
{
    ExnWord r = {};
    exnnote(at, size);
    if (at<=(u64)g->mem.len && (u64)g->mem.len-at>=(u64)size) {
        for (i32 i = 0; i < size; i++) {
            r.v |= (u64)g->mem[(iz)at+i] << (8*i);
        }
        r.ok = 1;
    }
    return r;
}

static u64 exnptr(ExnView *g, u64 at)
{
    return exnload(g, at, g->ptr).v;
}

static Str exnstr(ExnView *g, u64 at, iz most = 4096)  // up to its NUL, or the first of it
{
    Str s = at && at<(u64)g->mem.len ? cuthead(g->mem, (iz)at) : Str{};
    iz  n = 0;
    for (; n<s.len && n<most && s[n]; n++) {}
    exnnote(at, n+1);
    return takehead(s, n);
}


// C++'s types as the program runs (libc++abi's private_typeinfo.h), where p
// is a pointer's size
//
//   type_info        0 its vtable, p its name
//   __si_class       2p its base's type_info
//   __vmi_class      2p flags, 2p+4 how many bases, both u32, then for each
//                    its type_info, and offset<<8 | public<<1 | virtual
//   __pointer        2p flags u32, 3p the type_info of what it's to
//   __ptr_to_member  4p the class's
//
// Which of these one is, the name of its own type says: the word before the
// one that its vtable pointer is to is that type's type_info.

enum : i32 {
    TI_NONE,
    TI_CLASS,
    TI_SICLASS,
    TI_VMICLASS,
    TI_POINTER,
    TI_MEMBER,
    TI_FUNCTION,
    TI_OTHER,
};

enum : u32 {     // a pointer's flags
    TI_CONST      = 1,
    TI_KEEP       = 1 | 2 | 4,
    TI_INCOMPLETE = 8 | 16,
    TI_NOADD      = 32 | 64,
};

static Str tiname(ExnView *g, u64 type, iz most = 4096)
{
    return exnstr(g, exnptr(g, type+(u64)g->ptr), most);
}

static i32 tikind(ExnView *g, u64 type)
{
    static struct { Str name; i32 kind; } const kinds[] = {
        {"N10__cxxabiv117__class_type_infoE",             TI_CLASS},
        {"N10__cxxabiv120__si_class_type_infoE",          TI_SICLASS},
        {"N10__cxxabiv121__vmi_class_type_infoE",         TI_VMICLASS},
        {"N10__cxxabiv119__pointer_type_infoE",           TI_POINTER},
        {"N10__cxxabiv120__function_type_infoE",          TI_FUNCTION},
        {"N10__cxxabiv129__pointer_to_member_type_infoE", TI_MEMBER},
        {"N10__cxxabiv123__fundamental_type_infoE",       TI_OTHER},
        {"N10__cxxabiv117__array_type_infoE",             TI_OTHER},
        {"N10__cxxabiv116__enum_type_infoE",              TI_OTHER},
    };
    u64 vtable = type ? exnptr(g, type) : 0;
    Str name   = vtable ? tiname(g, exnptr(g, vtable-(u64)g->ptr), 64) : Str{};
    g->work--;
    for (iz i = 0; i < countof(kinds); i++) {
        if (name == kinds[i].name) {
            return kinds[i].kind;
        }
    }
    g->unsure = 1;
    return TI_NONE;
}

static b32 tiisclass(i32 kind)
{
    return kind>=TI_CLASS && kind<=TI_VMICLASS;
}

// Whether two are of one type: their names have the same address, as
// type_info's operator== has it on Wasm, or with text say the same.
static b32 tisame(ExnView *g, u64 a, u64 b, b32 text = 0)
{
    u64 x = exnptr(g, a+(u64)g->ptr);
    u64 y = exnptr(g, b+(u64)g->ptr);
    return a==b || (x && x==y) || (text && exnstr(g, x)==exnstr(g, y));
}

struct TiBase {      // a class's base that is looked for (__dynamic_cast_info)
    u64 want;        // its type_info
    b32 object;      // there is an object, whose address is known
    b32 found;       // there is such a base:
    b32 open;        //   only public ones lead to it,
    u64 at;          //   where it is,
    u64 by;          //   or without an object, by which virtual base
    b32 more;        // and there is another
    u64 virt;        // the last virtual base that it came to, if there's no object
};

static u64 tishort(ExnView *g, u64 v)  // an address
{
    return g->ptr==4 ? (u32)v : v;
}

static i64 tioffset(ExnView *g, u64 v)
{
    return g->ptr==4 ? (i64)(i32)v : (i64)v;
}

// Where a base is in an object, by what its class has of it.
static u64 tibaseat(ExnView *g, u64 bits, u64 obj)
{
    i64 off = tioffset(g, bits) >> 8;
    if (bits & 1) {  // a virtual one: the vtable has it
        off = tioffset(g, exnptr(g, tishort(g, exnptr(g, obj)+(u64)off)));
    }
    return tishort(g, obj+(u64)off);
}

// Step by step as the runtime does it (has_unambiguous_public_base), whose
// order shows: it goes on for a while after it found a second one, and may
// come to the first again, which then counts. And a virtual base that it was
// in stays in what it says of the ones that come later.
static void tibase(ExnView *g, TiBase *r, u64 type, u64 obj, b32 open, i32 depth)
{
    g->work--;  // whatever comes of it, as there may be any number of bases
    if (depth>64 || g->work<0) {
        return;
    } else if (tisame(g, type, r->want)) {
        if (!r->found) {
            r->found = 1;
            r->open  = open;
            r->at    = obj;
            r->by    = r->virt;
        } else if (r->at==obj && r->by==r->virt) {
            r->open |= open;
        } else {
            r->open = 0;
            r->more = 1;
        }
        return;
    }
    u64 p    = (u64)g->ptr;
    i32 kind = tikind(g, type);
    if (kind == TI_SICLASS) {
        tibase(g, r, exnptr(g, type+2*p), obj, open, depth+1);
    }
    u64 n = kind==TI_VMICLASS ? exnload(g, type+2*p+4, 4).v : 0;
    for (u64 i = 0; i<n && g->work>=0; i++) {
        u64 base = exnptr(g, type+2*p+8 + 2*p*i);
        u64 bits = exnptr(g, type+3*p+8 + 2*p*i);
        b32 lost = !r->object && bits&1;  // where it is, only a vtable has
        u64 at   = lost ? 0 : tibaseat(g, bits, obj);
        r->virt  = lost ? exnptr(g, base+p) : r->virt;
        tibase(g, r, base, at, open && bits&2, depth+1);
        if (i && r->more) {
            break;
        }
    }
}

static b32 tihasbase(ExnView *g, u64 type, u64 want, u64 obj)  // one, that is public
{
    TiBase r = {};
    r.want   = want;
    r.object = obj != 0;
    tibase(g, &r, type, obj, 1, 0);
    return r.open;
}

static u32 tiflags(ExnView *g, u64 type)
{
    return (u32)exnload(g, type+2*(u64)g->ptr, 4).v;
}

static u64 tito(ExnView *g, u64 type)  // what a pointer is to
{
    return exnptr(g, type+3*(u64)g->ptr);
}

static b32 tisameclass(ExnView *g, u64 a, u64 b)  // of pointers to members
{
    u64 off = 4*(u64)g->ptr;
    return tisame(g, exnptr(g, a+off), exnptr(g, b+off));
}

// Of what pointers are to, further in (can_catch_nested).
static b32 tinested(ExnView *g, u64 want, u64 thrown)
{
    for (i32 depth = 0; depth < 64; depth++) {
        i32 kind = tikind(g, want);
        if (kind != tikind(g, thrown)) {
            return 0;
        } else if (kind == TI_MEMBER) {
            return !(~tiflags(g, want) & tiflags(g, thrown)) &&
                   tisame(g, tito(g, want), tito(g, thrown)) && tisameclass(g, want, thrown);
        } else if (kind!=TI_POINTER || tiflags(g, thrown)&~tiflags(g, want)) {
            return 0;
        }
        u64 w = tito(g, want);
        u64 t = tito(g, thrown);
        if (tisame(g, w, t)) {
            return 1;
        } else if (~tiflags(g, want) & TI_CONST) {
            return 0;
        }
        want   = w;
        thrown = t;
    }
    return 0;
}

// Whether a catch clause of one type takes an exception of another, the
// object at obj, as type_info's can_catch has it.
static b32 ticatches(ExnView *g, u64 want, u64 thrown, u64 obj)
{
    i32 kind = tikind(g, want);
    i32 from = tikind(g, thrown);
    if (tiisclass(kind)) {
        return tisame(g, want, thrown) || (tiisclass(from) && tihasbase(g, thrown, want, obj));
    } else if (kind!=TI_POINTER && kind!=TI_MEMBER) {
        return kind!=TI_FUNCTION && tisame(g, want, thrown);
    } else if (tiname(g, thrown) == "Dn") {
        return 1;  // nullptr
    }
    b32 pointer = from==TI_POINTER || from==TI_MEMBER;
    u32 has     = tiflags(g, want);
    u32 is      = pointer ? tiflags(g, thrown) : 0;
    if (tisame(g, want, thrown, (has|is) & TI_INCOMPLETE)) {
        return 1;
    } else if (kind!=from || is&~has&TI_KEEP || has&~is&TI_NOADD) {
        return 0;
    }
    u64 w = tito(g, want);
    u64 t = tito(g, thrown);
    if (kind == TI_MEMBER) {
        return tisame(g, w, t) && tisameclass(g, want, thrown);
    } else if (tisame(g, w, t)) {
        return 1;
    } else if (tiname(g, w) == "v") {
        return tikind(g, t) != TI_FUNCTION;
    }
    i32 to = tikind(g, w);
    if (to==TI_POINTER || to==TI_MEMBER) {
        return has&TI_CONST && tinested(g, w, t);
    }
    return tiisclass(to) && tiisclass(tikind(g, t)) && tihasbase(g, t, w, exnptr(g, obj));
}

// Where in an object its std::exception is, 0 if it has none.
static u64 tiexception(ExnView *g, u64 type, u64 obj, i32 depth = 0)
{
    u64 p = (u64)g->ptr;
    g->work--;
    if (depth>64 || g->work<0) {
        return 0;
    } else if (tiname(g, type, 64) == "St9exception") {
        return obj;
    }
    i32 kind = tikind(g, type);
    if (kind == TI_SICLASS) {
        return tiexception(g, exnptr(g, type+2*p), obj, depth+1);
    }
    u64 n = kind==TI_VMICLASS ? exnload(g, type+2*p+4, 4).v : 0;
    u64 r = 0;
    for (u64 i = 0; i<n && !r && g->work>=0; i++) {
        u64 base = exnptr(g, type+2*p+8 + 2*p*i);
        u64 bits = exnptr(g, type+3*p+8 + 2*p*i);
        r = tiexception(g, base, tibaseat(g, bits, obj), depth+1);
    }
    return r;
}


// Exceptions
//
// What C++'s tag has is the address of an _Unwind_Exception, here ue. Before
// it is the rest of a __cxa_exception, and after it the object:
//
//                          wasm32   wasm64
//   exceptionType          ue-48    ue-80
//   handlerCount           ue-28    ue-40    below 0 once it's thrown again
//   referenceCount         ue-4     ue-88    or of one that depends on another,
//                                              from an exception_ptr, that one
//   exception_class u64    ue       ue       "CLNGC++\0", or "...\1" for those
//   the object             ue+32    ue+32

enum : i32 {
    EXN_OTHER,       // of a tag that nothing is known of
    EXN_CPP,
    EXN_FOREIGN,     // it unwinds as C++'s, but is of another language
    EXN_LONGJMP,
};

struct Exn {
    i32 kind;
    u32 tag;         // its index in the module
    i32 nvalues;     // that it has,
    u64 payload;     //   the first: ue, or where longjmp has its two words
    u64 type;        // of C++'s, its type_info
    u64 obj;         //   and the object
    b32 again;       //   which is thrown again, by "throw;" or rethrow_exception
    u64 env;         // of a longjmp, the jmp_buf
    i32 value;       //   and what setjmp is to return
};

static u64 exnhandlers(ExnView *g, Exn *e)  // handlerCount, which __cxa_begin_catch writes first
{
    return e->payload - (g->ptr==4 ? 28 : 40);
}

static Exn exnread(ExnView *g, u32 tag, u64 payload, i32 nvalues)
{
    static u64 const CLANG = 0x434c4e47432b2b;  // "CLNGC++"
    Exn     e   = {};
    u64     p   = (u64)g->ptr;
    b32     is4 = p == 4;
    ExnWord env = nvalues==1 ? exnload(g, payload, g->ptr) : ExnWord{};
    ExnWord cls = nvalues==1 ? exnload(g, payload, 8)      : ExnWord{};
    e.tag     = tag;
    e.payload = payload;
    e.nvalues = nvalues;
    if (env.ok && env.v && env.v==payload-2*p) {  // the words are in the jmp_buf itself
        e.kind  = EXN_LONGJMP;
        e.env   = env.v;
        e.value = (i32)exnload(g, payload+p, 4).v;
    } else if (!cls.ok || payload<128 || payload&7) {
        e.kind = EXN_OTHER;
    } else if (cls.v>>8 == CLANG) {
        b32 depends = cls.v & 0xff;
        e.kind  = EXN_CPP;
        e.type  = exnptr(g, payload - (is4 ? 48 : 80));
        e.obj   = depends ? exnptr(g, payload - (is4 ? 4 : 88)) : payload+32;
        e.again = depends || (i32)exnload(g, exnhandlers(g, &e), 4).v<0;
    } else if (g->code->cpp && cls.v>>32 && (u32)cls.v) {
        e.kind = EXN_FOREIGN;
    }
    return e;
}


// Which clause of a pad takes it, by the C++ personality function's rules
// (scan_eh_tab in cxa_personality.cpp). A function's table of exceptions has
// a list of types for each of its pads that has any:
//
//   u8   how the pads' base is coded: 0xff, there is none
//   u8   how types are, and unless that is 0xff a uleb: from its end to that
//          of the types, which are numbered from 1, back from there
//   u8   how the calls are, which nothing uses
//   uleb bytes of the calls, then for each pad, in order,
//     uleb its index, uleb 1 + the offset of its first action, or 0 for none
//   the actions: sleb a type's number, 0 for a cleanup, and
//     sleb from here to the next, 0 if it's the last

struct ExnCatch {
    i32 selector;               // the type's number, 0 for none
    u64 type;                   // its type_info, 0 for catch (...)
};

struct ExnCatches {             // a pad's clauses, in the source's order
    b32             ok;         // the table made sense
    Slice<ExnCatch> list;
};

static ExnWord exntype(ExnView *g, u64 types, u8 coded, i64 number)
{
    i32 size = 0;
    switch (coded & 15) {
    case 0x0:           size = g->ptr; break;
    case 0x2: case 0xa: size = 2;      break;
    case 0x3: case 0xb: size = 4;      break;
    case 0x4: case 0xc: size = 8;      break;
    }
    u64     at = types - (u64)number*(u64)size;
    ExnWord r  = size && !(coded & 0x60) ? exnload(g, at, size) : ExnWord{};
    if (coded&8 && size==4) {
        r.v = (u64)(i64)(i32)r.v;
    }
    r.v += r.v && coded&0x10 ? at : 0;
    r.v  = tishort(g, r.v);
    return r.v && coded&0x80 ? exnload(g, r.v, g->ptr) : r;
}

static ExnCatches exncatches(ExnView *g, Arena *a, u64 table, u64 pad)
{
    ExnCatches r = {};
    DwCur      c = {g->mem, (iz)table, !table || table>=(u64)g->mem.len};
    if (dwint(&c, 1) != 0xff) {
        return r;
    }
    u8  coded = (u8)dwint(&c, 1);
    u64 types = coded==0xff ? 0 : dwuleb(&c);
    types += (u64)c.at;
    dwint(&c, 1);
    u64 len    = dwuleb(&c);
    iz  calls  = c.at;
    u64 action = 0;
    for (u64 i = 0; i<=pad && !c.bad; i++) {
        if ((u64)(c.at-calls)>=len || g->work--<0) {
            return r;  // it has no such pad
        }
        dwuleb(&c);
        action = dwuleb(&c);
    }
    exnnote(table, c.at-(iz)table);
    if (c.bad || !action || len>=(u64)g->mem.len || action>=(u64)g->mem.len) {
        r.ok = !c.bad && !action;
        return r;
    }
    c.at = calls + (iz)len + (iz)action - 1;
    for (i32 n = 0; n < 1000; n++) {
        i64 number = dwsleb(&c);
        iz  at     = c.at;
        i64 next   = dwsleb(&c);
        exnnote((u64)at-1, c.at-at+1);
        if (c.bad || number<0 || next<-g->mem.len || next>g->mem.len) {
            return r;  // below 0 is an exception specification, which Wasm has none of
        }
        if (number) {
            ExnWord t = exntype(g, types, coded, number);
            if (!t.ok) {
                return r;
            }
            r.list = push(a, r.list, {(i32)number, t.v});
        }
        if (!next) {
            r.ok = 1;
            return r;
        }
        c.at = at + (iz)next;
    }
    return r;
}

// The first that takes it. Not ok if that can't be said, as when memory was
// overwritten.
struct ExnPick {
    b32      ok;
    ExnCatch taken;
};

static ExnPick exnpick(ExnView *g, Exn *e, ExnCatches c)
{
    ExnPick r    = {};
    i32     rest = g->work>EXN_TYPES ? g->work-EXN_TYPES : 0;
    g->work -= rest;
    r.ok = c.ok;
    for (iz i = 0; i<c.list.len && r.ok && !r.taken.selector; i++) {
        ExnCatch t = c.list[i];
        g->unsure  = 0;
        b32 takes  = !t.type || (e->kind==EXN_CPP && ticatches(g, t.type, e->type, e->obj));
        r.ok    = !g->unsure && g->work>=0;
        r.taken = takes ? t : r.taken;
    }
    g->work += rest;
    return r;
}


// The evaluator: as much of Wasm as it takes to follow a landing pad
//
// A value is a number, what a call gave, the exception's own reference, or
// unknown. Calls aren't followed, and what one may have changed is unknown
// after it. An unknown condition goes both ways, and no instruction is
// followed twice, so a walk ends. State is in lists that only grow at their
// front, so that a way that forks copies their heads.
//
// The C++ runtime's functions are known by what the pad passes to them, not
// by name: a module may have none, and link-time optimization may have put
// them inline.

enum : u8 {
    EV_UNKNOWN,
    EV_NUM,
    EV_CALL,                     // what a call gave, plus an offset
    EV_EXN,                      // the exnref that it landed with
};

struct EvVal {
    u64 v;
    u8  k;                       // EV_*
};

struct EvNode {                  // of the operand stack
    EvVal   v;
    EvNode *next;
};

enum : u8 {
    EVAT_LOCAL,
    EVAT_GLOBAL,
    EVAT_MEMORY,
    EVAT_CALL,                   // memory at an EV_CALL
    EVAT_ANY,                    // a call: whatever is older may have changed
};

struct EvWrite {                 // the newest first
    u8       at;                 // EVAT_*
    i32      size;               // bytes, of memory
    u64      addr;               //   where, or an index
    EvVal    v;
    EvWrite *next;
};

struct EvEntry {                 // the stack below a block that it's in
    i32      block;
    EvNode  *stack;
    EvEntry *next;
};

struct EvPath {
    b32      told;               // it has read what the personality function says
    iz       pc;
    i32      block;              // the innermost around it
    EvNode  *stack;
    EvWrite *writes;
    EvEntry *entries;
    iz       call;               // where the last one was
    EvPath  *next;               // of those yet to be followed
};

enum : i32 {                     // where a pad can lead
    PAD_CATCHES,                 // __cxa_begin_catch, or that inline
    PAD_PASSES,                  // throw_ref, or the call of longjmp
    PAD_RETURNS,                 // out of the function
    PAD_DIES,                    // after a call that doesn't return
    PAD_UNKNOWN,                 // to an instruction that can't be followed
    PAD_COUNT,
};

struct EvEnd {
    b32      ok;
    iz       at;
    EvWrite *writes;             // the frame's state there
};

struct Eval {
    ExnView          *g;
    Exn              *e;
    Slice<InstBlock>  blocks;
    swashm_Instance  *inst;
    swashm_Val       *locals;    // the frame's own
    iz                nlocals;
    b32               all;       // on a pad that is for any tag
    b32               edges;     // a call may throw, to a handler in the pad
    ExnPick           pick;      // what the personality function would say,
    b32               asked;     //   if the pad asks it,
    u64               says;      //   where it puts that, 0 if not known,
    b32               within;    //   whether it is inline in the pad,
    ExnCatches        catches;   //   and what it chooses from
    i32               label;     // the setjmp that a longjmp returns to
    EvEnd             ends[PAD_COUNT];
    u64               ncalls;
    i32               frame;     // a number for its locals
    i32               depth;     // evcall: how many calls deep, from 1
    EvVal             result;
    u8               *seen;      // by offset from the first instruction
    EvPath           *todo;
    Arena            *a;
};

static b32 evspent(Eval *ev)
{
    return ev->g->work<0 || !fits(ev->a, EXN_ROOM);
}

static void evpush(Eval *ev, EvPath *p, EvVal v)
{
    EvNode *n = alloc<EvNode>(ev->a);
    n->v     = v;
    n->next  = p->stack;
    p->stack = n;
}

static EvVal evpop(EvPath *p)
{
    EvNode *n = p->stack;        // null is below what the pad has: unknown
    p->stack = n ? n->next : 0;
    return n ? n->v : EvVal{};
}

static EvVal evpeek(EvPath *p, i32 i)  // the i'th from the top
{
    EvNode *n = p->stack;
    for (; n && i; i--) {
        n = n->next;
    }
    return n ? n->v : EvVal{};
}

static void evset(Eval *ev, EvPath *p, u8 at, u64 addr, i32 size, EvVal v)
{
    EvWrite *w = alloc<EvWrite>(ev->a);
    w->at     = at;
    w->size   = size;
    w->addr   = addr;
    w->v      = v;
    w->next   = p->writes;
    p->writes = w;
}

static void evforget(Eval *ev, EvPath *p)  // what a call may have changed
{
    evset(ev, p, EVAT_ANY, 0, 0, {});
}

static EvVal evof(swashm_Val v)
{
    switch (v.type) {
    case SWASHM_I32: return {(u32)v.as.i32, EV_NUM};
    case SWASHM_I64: return {(u64)v.as.i64, EV_NUM};
    }
    return {};
}

static u64 evlocalat(Eval *ev, u64 i)
{
    return (u64)ev->frame<<32 | i;
}

// The last write to a local or a global, or null.
static EvWrite *evlast(Eval *ev, EvPath *p, u8 at, u64 addr)
{
    EvWrite *w = p->writes;
    i32      n = 0;
    for (; w && !(w->at==at && w->addr==addr) && !(w->at==EVAT_ANY && at==EVAT_GLOBAL); n++) {
        w = w->next;
    }
    ev->g->work -= n / EXN_WALK;
    return w;
}

static EvVal evlocal(Eval *ev, EvPath *p, u64 i)
{
    EvWrite *w = evlast(ev, p, EVAT_LOCAL, evlocalat(ev, i));
    return w ? w->v : i<(u64)ev->nlocals ? evof(ev->locals[i]) : EvVal{};
}

static EvVal evglobal(Eval *ev, EvPath *p, u64 i)
{
    EvWrite *w = evlast(ev, p, EVAT_GLOBAL, i);
    if (w) {
        return w->v;
    }
    swashm_Global *g = swashm_globalof(ev->inst, (i32)i);
    return g ? evof(swashm_globalget(g)) : EvVal{};
}

static EvVal evmem(Eval *ev, EvPath *p, u8 at, u64 addr, i32 size)
{
    Exn *e    = ev->e;           // longjmp's own words stay as they are
    b32  keep = e->kind==EXN_LONGJMP && addr-e->payload<2*(u64)ev->g->ptr;
    i32  n    = 0;
    EvWrite *w = p->writes;
    for (; w && (w->at==EVAT_ANY ? keep : w->at!=at || (w->addr-addr>=(u64)size &&
                                                        addr-w->addr>=(u64)w->size)); n++) {
        w = w->next;
    }
    ev->g->work -= n / EXN_WALK;
    if (w) {  // the last that is to any of it, which has to be to all of it
        return w->at==at && w->addr==addr && w->size==size ? w->v : EvVal{};
    }
    ExnWord r = at==EVAT_MEMORY ? exnload(ev->g, addr, size) : ExnWord{};
    return {r.v, r.ok ? (u8)EV_NUM : (u8)EV_UNKNOWN};
}

static void evlater(Eval *ev, EvPath p)
{
    if (!evspent(ev)) {
        EvPath *t = alloc<EvPath>(ev->a);
        *t       = p;
        t->next  = ev->todo;
        ev->todo = t;
    }
}

// Whether a path is in the personality function's code. wasm-opt has that
// inline where a program has no other try. What it says is known, so it isn't
// followed for that, and what it does itself is no end of the pad's. All that
// it reads counts as unknown, for every way through it to be tried: with a
// loop gone round only once, what is known could lead the wrong way.
static b32 evwithin(Eval *ev, EvPath *p)
{
    return ev->within && !p->told;
}

static void evend(Eval *ev, EvPath *p, i32 how)
{
    if (!ev->ends[how].ok && !evwithin(ev, p)) {
        ev->result = p->stack ? p->stack->v : EvVal{};
        iz at = how==PAD_DIES && p->call ? p->call : p->pc;
        ev->ends[how] = {1, at, p->writes};
    }
}

static i32 evlabel(Slice<InstBlock> b, i32 block, u64 label)
{
    for (; label && block>0; label--) {
        block = b[block].up;
    }
    return block;                // 0 is the function's own: a return
}

// Take a label's values past its block's end, or to its loop's start. 0 if
// that is out of the function.
static b32 evbranch(Eval *ev, EvPath *p, i32 to)
{
    if (!to) {
        return 0;
    }
    InstBlock b    = ev->blocks[to];
    b32       loop = b.op == WASM_LOOP;
    i32       n    = loop ? b.nparams : b.nresults;
    if (n>1000 || !fits(ev->a, 2*EXN_ROOM)) {
        ev->g->work = -1;
        return 1;
    }
    EvVal *v = alloc<EvVal>(ev->a, n);
    for (i32 i = n; i--;) {
        v[i] = evpop(p);
    }
    EvEntry *e = p->entries;
    for (; e && e->block!=to; e = e->next) {}
    p->stack = e ? e->stack : 0;
    for (i32 i = 0; i < n; i++) {
        evpush(ev, p, v[i]);
    }
    p->block = loop ? to : b.up;
    p->pc    = loop ? b.body : b.end+1;
    return 1;
}

static b32 evseen(Eval *ev, iz pc)
{
    return ev->seen && ev->seen[pc-ev->blocks[0].body];
}

// The pad left its index and its function's table where the personality
// function looks for them, in two words, one after the other, among those
// written last. What it says goes in the third. Gives where they are, of
// EVAT_*, or 0 if there is nothing like that.
static u8 evfinds(Eval *ev, EvPath *p)
{
    u64      ptr  = (u64)ev->g->ptr;
    EvWrite *w[4] = {};
    i32      n    = 0;
    for (EvWrite *k = p->writes; k && k->at!=EVAT_ANY && n<countof(w); k = k->next) {
        if (k->at==EVAT_MEMORY || k->at==EVAT_CALL) {
            w[n++] = k;
        }
    }
    for (i32 i = 0; i < n*n; i++) {
        EvWrite *index = w[i/n];
        EvWrite *table = w[i%n];
        if (index->at==table->at && index->addr+ptr==table->addr && index->v.k==EV_NUM &&
                table->v.k==EV_NUM && exnload(ev->g, table->v.v, 1).v==0xff) {
            ev->catches = exncatches(ev->g, ev->a, table->v.v, index->v.v);
            ev->pick    = exnpick(ev->g, ev->e, ev->catches);
            ev->says    = index->addr + 2*ptr;
            return index->at;
        }
    }
    return 0;
}

static EvVal evselector(Eval *ev)
{
    return {(u64)ev->pick.taken.selector, ev->pick.ok ? (u8)EV_NUM : (u8)EV_UNKNOWN};
}

static b32 evask(Eval *ev, EvPath *p)  // by a call of the function
{
    u8 at = evfinds(ev, p);
    if (at) {
        ev->asked = 1;
        evset(ev, p, at, ev->says, 4, evselector(ev));
    }
    return at != 0;
}

static u64 evcut(u64 v, i32 bits)
{
    return bits<64 ? v & (((u64)1<<bits) - 1) : v;
}

static i64 evextend(u64 v, i32 bits)
{
    return (i64)(v << (64-bits)) >> (64-bits);
}

// An integer operation on two operands: i32's codes, or i64's, moved to those.
static EvVal evarith(u32 op, EvVal x, EvVal y)
{
    i32 bits = 32;
    if (x.k==EV_CALL && y.k==EV_NUM && (op==0x6a || op==0x7c)) {
        return {x.v+y.v, EV_CALL};
    } else if (x.k!=EV_NUM || y.k!=EV_NUM) {
        return {};
    }
    if ((op>=0x51 && op<=0x5a) || (op>=0x7c && op<=0x8a)) {
        bits = 64;
        op  -= op<=0x5a ? 0x51-0x46 : 0x7c-0x6a;
    }
    u64 a     = evcut(x.v, bits);
    u64 b     = evcut(y.v, bits);
    i64 s     = evextend(a, bits);
    i64 t     = evextend(b, bits);
    i32 n     = (i32)(b & (u64)(bits-1));
    b32 traps = !b || (t==-1 && s==evextend((u64)1<<(bits-1), bits));
    switch (op) {
    case 0x46: return {a==b,                                         EV_NUM};
    case 0x47: return {a!=b,                                         EV_NUM};
    case 0x48: return {s<t,                                          EV_NUM};
    case 0x49: return {a<b,                                          EV_NUM};
    case 0x4a: return {s>t,                                          EV_NUM};
    case 0x4b: return {a>b,                                          EV_NUM};
    case 0x4c: return {s<=t,                                         EV_NUM};
    case 0x4d: return {a<=b,                                         EV_NUM};
    case 0x4e: return {s>=t,                                         EV_NUM};
    case 0x4f: return {a>=b,                                         EV_NUM};
    case 0x6a: return {evcut(a+b, bits),                             EV_NUM};
    case 0x6b: return {evcut(a-b, bits),                             EV_NUM};
    case 0x6c: return {evcut(a*b, bits),                             EV_NUM};
    case 0x6d: return traps ? EvVal{} : EvVal{evcut((u64)(s/t), bits), EV_NUM};
    case 0x6e: return !b    ? EvVal{} : EvVal{a/b,                     EV_NUM};
    case 0x6f: return traps ? EvVal{} : EvVal{evcut((u64)(s%t), bits), EV_NUM};
    case 0x70: return !b    ? EvVal{} : EvVal{a%b,                     EV_NUM};
    case 0x71: return {a & b,                                        EV_NUM};
    case 0x72: return {a | b,                                        EV_NUM};
    case 0x73: return {a ^ b,                                        EV_NUM};
    case 0x74: return {evcut(a<<n, bits),                            EV_NUM};
    case 0x75: return {evcut((u64)(s>>n), bits),                     EV_NUM};
    case 0x76: return {a >> n,                                       EV_NUM};
    case 0x77: case 0x78:        // rotl, rotr
        n = op==0x77 ? n : (bits-n)&(bits-1);
        return {evcut(n ? a<<n | a>>(bits-n) : a, bits),             EV_NUM};
    }
    return {};
}

struct EvAccess {
    i32 size;                    // 0 for one whose value isn't followed
    b32 sign;
    b32 wide;                    // to an i64, or from one
};

static EvAccess evaccess(u32 op)
{
    switch (op) {
    case 0x28: case 0x36: return {4, 0, 0};
    case 0x29: case 0x37: return {8, 0, 1};
    case 0x2c:            return {1, 1, 0};
    case 0x2d: case 0x3a: return {1, 0, 0};
    case 0x2e:            return {2, 1, 0};
    case 0x2f: case 0x3b: return {2, 0, 0};
    case 0x30:            return {1, 1, 1};
    case 0x31: case 0x3c: return {1, 0, 1};
    case 0x32:            return {2, 1, 1};
    case 0x33: case 0x3d: return {2, 0, 1};
    case 0x34:            return {4, 1, 1};
    case 0x35: case 0x3e: return {4, 0, 1};
    case 0x38:            return {4, 0, 0};  // a float's store, only to know what it's over
    case 0x39:            return {8, 0, 0};
    }
    return {};
}

// To the handlers of the try_tables that the pad itself is in by now, with an
// exception of its own.
static void evthrows(Eval *ev, EvPath *p)
{
    Slice<InstBlock> b = ev->blocks;
    for (i32 k = p->block; k > 0; k = b[k].up) {
        EvEntry *e = p->entries;
        for (; e && e->block!=k; e = e->next) {}
        DwCur c = {ev->g->code->wasm, b[k].vec};
        u64   n = e && b[k].op==WASM_TRYTABLE ? dwuleb(&c) : 0;
        for (; n && !evspent(ev); n--, ev->g->work--) {
            InstCatch t = instcatch(&c);
            EvPath    q = *p;
            q.stack = 0;
            evforget(ev, &q);
            if (evbranch(ev, &q, evlabel(b, b[k].up, t.label))) {
                evlater(ev, q);
            }
        }
    }
}

static void evpass(Eval *ev, EvPath *p, swashm_Signature sig)  // a call, unfollowed
{
    if (ev->edges) {
        evthrows(ev, p);
    }
    for (i32 i = 0; i<sig.nparams && p->stack; i++) {
        evpop(p);
    }
    for (i32 i = 0; i<sig.nresults && !evspent(ev); i++) {
        evpush(ev, p, {++ev->ncalls<<40, EV_CALL});
    }
    evforget(ev, p);
}

// A pad's call of a function: 0 if the path ends there, as one of ev->ends.
static b32 evcalls(Eval *ev, EvPath *p, i32 func)
{
    ExnView         *g    = ev->g;
    Exn             *e    = ev->e;
    swashm_Signature sig  = g->code->sigs[func];
    EvVal            last = evpeek(p, 0);
    EvVal            prev = evpeek(p, 1);
    b32              cpp  = e->kind==EXN_CPP || e->kind==EXN_FOREIGN;
    if (ev->all || evwithin(ev, p)) {
        // of a cleanup: a destructor
    } else if (cpp && sig.nparams==1 && last.k==EV_NUM && last.v==e->payload) {
        // The personality function, if the pad has a question for it, else
        // __cxa_begin_catch or __cxa_get_exception_ptr. After that function
        // inline there is no question, though what it wrote last, an action
        // and a table in the exception's header, looks like one.
        if (ev->asked || ev->within || !evask(ev, p)) {
            if (ev->asked || g->code->rt[func]!=RT_PERSONALITY) {
                evend(ev, p, PAD_CATCHES);
                return 0;
            }
            ev->asked = 1;       // it is by name, but its table makes no sense
        }
        evpop(p);
        for (i32 i = 0; i<sig.nresults && !evspent(ev); i++) {
            evpush(ev, p, {});
        }
        return 1;
    } else if (e->kind==EXN_LONGJMP && sig.nparams==2 && prev.k==EV_NUM && prev.v==e->env) {
        if (!sig.nresults) {     // __wasm_longjmp again: it isn't for this call
            evend(ev, p, PAD_PASSES);
            return 0;
        }                        // __wasm_setjmp_test(env, what this call goes by)
        ExnWord owner = exnload(g, prev.v, g->ptr);
        ExnWord label = exnload(g, prev.v+(u64)g->ptr, 4);
        b32     known = last.k==EV_NUM && owner.ok && label.ok;
        if (known && owner.v==last.v && label.v) {
            ev->label = (i32)label.v;
            evend(ev, p, PAD_CATCHES);
            return 0;
        }
        evpop(p);
        evpop(p);
        evpush(ev, p, {0, known ? (u8)EV_NUM : (u8)EV_UNKNOWN});
        return 1;
    }
    p->call = p->pc;
    evpass(ev, p, sig);
    return 1;
}

static b32 evcall(Eval *ev, EvPath *p, i32 func);

static b32 evstop(Eval *ev, EvPath *p, i32 how)
{
    evend(ev, p, how);
    return 0;
}

// The index of the function that a table has there, or -1. It may be one of
// something else.
static i32 exntabled(swashm_Table *t, u64 at)
{
    swashm_Val f = at<(u64)swashm_tablesize(t) ? swashm_tableget(t, at) : swashm_Val{};
    return f.type==SWASHM_FUNCREF && f.as.func ? swashm_funcinfo(f.as.func).funcidx : -1;
}

static b32 evindirect(Eval *ev, EvPath *p, Inst *i)
{
    EvVal n = evpop(p);
    if (!ev->depth) {
        p->call = p->pc;
        evpass(ev, p, swashm_modulesig(ev->g->code->module, (swashm_Size)i->a));
        return 1;
    }
    b32           table = (i->op==WASM_CALLINDIRECT || i->op==WASM_TAILINDIRECT) && n.k==EV_NUM;
    swashm_Table *t     = table ? swashm_tableof(ev->inst, (i32)i->b) : 0;
    i32           func  = t ? exntabled(t, n.v) : -1;
    return func<0 ? evstop(ev, p, PAD_UNKNOWN) : evcall(ev, p, func);
}

static void eventer(Eval *ev, EvPath *p, i32 block)
{
    EvEntry *e = alloc<EvEntry>(ev->a);
    e->block = block;
    e->stack = p->stack;
    for (i32 n = ev->blocks[block].nparams; n-- && e->stack;) {
        e->stack = e->stack->next;
    }
    e->next    = p->entries;
    p->entries = e;
    p->block   = block;
}

// The rest, each by its types alone.
static b32 evother(Eval *ev, EvPath *p, Inst *i)
{
    InstArity n = instarity(i);
    if (ev->depth || !i->row->sig.len) {
        return evstop(ev, p, PAD_UNKNOWN);  // a throw of the pad's own, or GC's
    } else if (i->op > 0xff) {
        evforget(ev, p);         // bulk, SIMD: it may write to memory
    }
    for (; n.params; n.params--) {
        evpop(p);
    }
    for (; n.results; n.results--) {
        evpush(ev, p, {});
    }
    return 1;
}

static b32 evstore(Eval *ev, EvPath *p, Inst *i)
{
    EvAccess s  = evaccess(i->op);
    EvVal    v  = evpop(p);
    EvVal    to = evpop(p);
    u64      at = to.v + i->b;
    if (i->a || (to.k!=EV_NUM && to.k!=EV_CALL)) {  // it may be anywhere
        if (ev->depth) {
            return evstop(ev, p, PAD_UNKNOWN);
        }
        evforget(ev, p);
        return 1;
    } else if (!ev->all && !evwithin(ev, p) && ev->e->kind==EXN_CPP && to.k==EV_NUM &&
               at==exnhandlers(ev->g, ev->e)) {
        return evstop(ev, p, PAD_CATCHES);          // __cxa_begin_catch, inline
    }
    if (v.k != EV_CALL) {
        v.v = evcut(v.v, 8*s.size);
    } else if (s.size != ev->g->ptr) {
        v = {};
    }
    evset(ev, p, to.k==EV_NUM ? (u8)EVAT_MEMORY : (u8)EVAT_CALL, at, s.size, v);
    if (!ev->all && !ev->depth && !ev->asked && ev->e->kind!=EXN_LONGJMP && to.k==EV_NUM) {
        ev->within |= ev->says && at==ev->says;  // it begins by a 0 there
        if (!ev->within) {
            evfinds(ev, p);
        }
    }
    return 1;
}

static void evload(Eval *ev, EvPath *p, Inst *i)
{
    EvAccess s  = evaccess(i->op);
    EvVal    of = evpop(p);
    EvVal    v  = {};
    if (s.size && !i->a && (of.k==EV_NUM || of.k==EV_CALL)) {
        v = evmem(ev, p, of.k==EV_NUM ? (u8)EVAT_MEMORY : (u8)EVAT_CALL, of.v+i->b, s.size);
        if (v.k != EV_CALL) {
            v.v = s.sign ? (u64)evextend(v.v, 8*s.size) : v.v;
            v.v = s.wide ? v.v : (u32)v.v;
        }
        if (evwithin(ev, p)) {
            p->told = of.k==EV_NUM && of.v+i->b==ev->says;
            v       = p->told ? evselector(ev) : EvVal{};
        }
    }
    evpush(ev, p, v);
}

// Follow one instruction: 0 if the path ends, else p is at the next.
static b32 evstep(Eval *ev, EvPath *p, Inst i)
{
    Slice<InstBlock> b    = ev->blocks;
    iz               next = i.next;
    if (!next) {
        return evstop(ev, p, PAD_UNKNOWN);
    }
    switch (i.op) {
    case WASM_NOP: case WASM_NONNULL:
        break;
    case WASM_UNREACHABLE:
        return evstop(ev, p, PAD_DIES);
    case WASM_BLOCK: case WASM_LOOP: case WASM_TRYTABLE: case WASM_IF: {
        EvVal c = i.op==WASM_IF ? evpop(p) : EvVal{};
        i32   k = p->block + 1;
        for (; b[k].begin != p->pc; k++) {}
        eventer(ev, p, k);
        if (i.op != WASM_IF) {
            break;
        }
        b32 known = c.k == EV_NUM;
        iz  other = b[k].other ? b[k].other+1 : b[k].end;
        if (known && !c.v) {
            iz t  = next;
            next  = other;
            other = t;
        } else if (!known && ev->depth) {
            return evstop(ev, p, PAD_UNKNOWN);
        }
        if (!known || evseen(ev, next)) {
            EvPath q = *p;
            q.pc = other;
            evlater(ev, q);
        }
    } break;
    case WASM_ELSE:              // the end of the first arm
        next = b[p->block].end;
        break;
    case WASM_END:
        if (!p->block) {
            return evstop(ev, p, PAD_RETURNS);
        }
        p->block = b[p->block].up;
        break;
    case WASM_BR:
        return evbranch(ev, p, evlabel(b, p->block, i.a)) || evstop(ev, p, PAD_RETURNS);
    case WASM_BRIF: case WASM_BRNULL: case WASM_BRNONNULL: {
        EvVal ref = evpop(p);
        EvVal c   = ref;
        if (i.op != WASM_BRIF) {
            c = c.k==EV_EXN ? EvVal{i.op==WASM_BRNONNULL, EV_NUM} : EvVal{};
        }
        b32 known = c.k == EV_NUM;
        if (!known && ev->depth) {
            return evstop(ev, p, PAD_UNKNOWN);
        }
        EvPath q = *p;
        if (i.op != WASM_BRIF) {  // one of the ways has it
            evpush(ev, i.op==WASM_BRNONNULL ? &q : p, ref);
        }
        b32    stays = evbranch(ev, &q, evlabel(b, p->block, i.a));
        b32    taken = known && c.v;
        if (known && !evseen(ev, taken && stays ? q.pc : next)) {
            if (taken && !stays) {
                return evstop(ev, p, PAD_RETURNS);
            } else if (taken) {
                *p = q;
                return 1;
            }
        } else if (stays) {
            evlater(ev, q);
        } else {
            evend(ev, p, PAD_RETURNS);
        }
    } break;
    case WASM_BRTABLE: {
        EvVal c     = evpop(p);
        b32   known = c.k == EV_NUM;
        DwCur k     = {ev->g->code->wasm, i.vec};
        u64   n     = dwuleb(&k);
        if (!known && ev->depth) {
            return evstop(ev, p, PAD_UNKNOWN);
        }
        for (u64 t = 0; t<=n && !k.bad && !evspent(ev); t++, ev->g->work--) {
            i32    to = evlabel(b, p->block, dwuleb(&k));
            EvPath q  = *p;
            if (known && t==(c.v<n ? c.v : n)) {
                return evbranch(ev, p, to) || evstop(ev, p, PAD_RETURNS);
            } else if (!known && !evbranch(ev, &q, to)) {
                evend(ev, p, PAD_RETURNS);
            } else if (!known && !evseen(ev, q.pc)) {
                evlater(ev, q);
            }
        }
    } return 0;
    case WASM_TAILCALL: case WASM_TAILINDIRECT: case WASM_TAILREF:
        if (ev->depth && !(i.op==WASM_TAILCALL ? evcall(ev, p, (i32)i.a) : evindirect(ev, p, &i))) {
            return 0;
        }
        return evstop(ev, p, PAD_RETURNS);
    case WASM_RETURN:
        return evstop(ev, p, PAD_RETURNS);
    case WASM_THROWREF:
        return evstop(ev, p, evpop(p).k==EV_EXN ? PAD_PASSES : PAD_UNKNOWN);
    case WASM_CALL:
        if (!(ev->depth ? evcall(ev, p, (i32)i.a) : evcalls(ev, p, (i32)i.a))) {
            return 0;
        }
        break;
    case WASM_CALLINDIRECT: case WASM_CALLREF:
        if (!evindirect(ev, p, &i)) {
            return 0;
        }
        break;
    case WASM_DROP:
        evpop(p);
        break;
    case WASM_SELECT: case WASM_SELECTT: {
        EvVal c = evpop(p);
        EvVal y = evpop(p);
        EvVal x = evpop(p);
        evpush(ev, p, c.k!=EV_NUM ? EvVal{} : c.v ? x : y);
    } break;
    case WASM_LOCALGET:
        evpush(ev, p, evlocal(ev, p, i.a));
        break;
    case WASM_LOCALTEE:
        evset(ev, p, EVAT_LOCAL, evlocalat(ev, i.a), 0, evpeek(p, 0));
        break;
    case WASM_LOCALSET:
        evset(ev, p, EVAT_LOCAL, evlocalat(ev, i.a), 0, evpop(p));
        break;
    case WASM_GLOBALGET:
        evpush(ev, p, evglobal(ev, p, i.a));
        break;
    case WASM_GLOBALSET:
        evset(ev, p, EVAT_GLOBAL, i.a, 0, evpop(p));
        break;
    case WASM_I32CONST:
        evpush(ev, p, {(u32)i.a, EV_NUM});
        break;
    case WASM_I64CONST:
        evpush(ev, p, {i.a, EV_NUM});
        break;
    case WASM_REFNULL: case WASM_REFFUNC:
        evpush(ev, p, {});
        break;
    case WASM_REFISNULL:
        evpush(ev, p, {0, evpop(p).k==EV_EXN ? (u8)EV_NUM : (u8)EV_UNKNOWN});
        break;
    case WASM_I32EQZ: case WASM_I64EQZ: {
        EvVal v = evpop(p);
        evpush(ev, p, v.k==EV_NUM ? EvVal{!v.v, EV_NUM} : EvVal{});
    } break;
    case WASM_WRAP: case WASM_EXTEND: case WASM_EXTENDU: {
        EvVal v = evpop(p);
        v.v = i.op==WASM_EXTEND ? (u64)(i64)(i32)v.v : (u32)v.v;
        evpush(ev, p, v.k==EV_NUM ? v : EvVal{});
    } break;
    default:
        if ((i.op>=0x46 && i.op<=0x4f) || (i.op>=0x51 && i.op<=0x5a) ||
                (i.op>=0x6a && i.op<=0x78) || (i.op>=0x7c && i.op<=0x8a)) {
            EvVal y = evpop(p);
            EvVal x = evpop(p);
            evpush(ev, p, evarith(i.op, x, y));
        } else if (i.op>=WASM_I32LOAD && i.op<=WASM_I64LOAD32) {
            evload(ev, p, &i);
        } else if (i.op>=WASM_I32STORE && i.op<=WASM_I64STORE32) {
            if (!evstore(ev, p, &i)) {
                return 0;
            }
        } else if (!evother(ev, p, &i)) {
            return 0;
        }
    }
    p->pc = next;
    return 1;
}

static Inst evinst(Eval *ev, iz pc)
{
    ev->g->work--;
    return instat(ev->g->code->ops, ev->g->code->wasm, pc);
}

static void evwalk(Eval *ev, EvPath from)
{
    iz body = ev->blocks[0].body;
    evlater(ev, from);
    while (ev->todo && !evspent(ev)) {
        EvPath p = *ev->todo;
        ev->todo = ev->todo->next;
        while (!evseen(ev, p.pc) && !evspent(ev)) {
            ev->seen[p.pc-body] = 1;
            if (!evstep(ev, &p, evinst(ev, p.pc))) {
                break;
            }
        }
    }
    if (evspent(ev)) {
        evend(ev, &from, PAD_UNKNOWN);
    }
    ev->todo = 0;
}

// Follow a call through to its end in place of making it, its arguments on
// the stack: what it writes is the path's alone, so the guest doesn't change.
// 0 if that can't be, as it calls the host, throws, or takes too long.
static b32 evcall(Eval *ev, EvPath *p, i32 func)
{
    ExnCode         *c   = ev->g->code;
    swashm_Signature sig = c->sigs[func];
    Eval             in  = {};
    in.g      = ev->g;
    in.e      = ev->e;
    in.inst   = ev->inst;
    in.a      = ev->a;
    in.all    = 1;               // no call in it is a pad's
    in.ncalls = ev->ncalls + 1;
    in.frame  = (i32)in.ncalls;
    in.depth  = ev->depth + 1;
    if (func>=c->nimports && in.depth<=32 && sig.nresults<=1) {
        in.blocks = exnblocks(c, func);
    }
    swashm_DebugFunc f = swashm_debugfunc(c->module, func);
    if (!in.blocks.len || !fits(ev->a, 2*EXN_ROOM + f.nlocals*(iz)sizeof(EvWrite))) {
        return evstop(ev, p, PAD_UNKNOWN);
    }
    EvPath q = {};
    q.pc     = in.blocks[0].body;
    q.writes = p->writes;
    for (i32 i = f.nlocals; i--;) {
        evset(&in, &q, EVAT_LOCAL, evlocalat(&in, (u64)i), 0,
              i<f.nparams ? evpop(p) : EvVal{0, EV_NUM});
    }
    while (!evspent(&in) && evstep(&in, &q, evinst(&in, q.pc))) {}
    ev->ncalls = in.ncalls;
    if (!in.ends[PAD_RETURNS].ok) {
        return evstop(ev, p, PAD_UNKNOWN);
    }
    p->writes = in.ends[PAD_RETURNS].writes;
    if (sig.nresults) {
        evpush(ev, p, in.result);
    }
    return 1;
}

// What the exception's what() would say, for any class that has one, even of
// text that it makes from what it has. Null data if it can't be told. In the
// vtable it comes after two destructors. A type's that takes too long isn't
// tried again, as a program may throw many.
static Str exnwhat(ExnView *g, Exn *e, Arena *perm, Arena scratch)
{
    ExnCode *c = g->code;
    for (i32 i = 0; i<c->nslow && i<countof(c->slow); i++) {
        if (c->slow[i] == e->type) {
            return {};
        }
    }
    g->work = EXN_WHAT;
    u64              obj  = e->kind==EXN_CPP ? tiexception(g, e->type, e->obj) : 0;
    swashm_Instance *inst = 0;
    for (iz i = 0; i<g->nframes && !inst; i++) {
        inst = g->frames[i].frame.instance;
    }
    swashm_Table *t    = obj && inst ? swashm_tableof(inst, 0) : 0;
    i32           func = t ? exntabled(t, exnptr(g, exnptr(g, obj)+2*(u64)g->ptr)) : -1;
    if (func<0 || c->sigs[func].nparams!=1 || c->sigs[func].nresults!=1) {
        return {};
    }
    Eval ev = {};
    ev.g    = g;
    ev.e    = e;
    ev.a    = &scratch;
    ev.inst = inst;
    EvPath p = {};
    evpush(&ev, &p, {obj, EV_NUM});
    if (!evcall(&ev, &p, func)) {
        if (g->work < 0) {
            c->slow[c->nslow++ % countof(c->slow)] = e->type;
        }
        return {};
    }
    EvVal s = evpop(&p);
    Str   r = {alloc<u8>(perm, EXN_TEXT), 0};
    for (; r.len<EXN_TEXT && s.k==EV_NUM && s.v; r.len++) {
        EvVal c = evmem(&ev, &p, EVAT_MEMORY, s.v+(u64)r.len, 1);
        if (c.k != EV_NUM) {
            return {};
        } else if (!c.v) {
            return r;
        }
        r.data[r.len] = (u8)c.v;
    }
    return r.len ? r : Str{};
}


// The forecast

enum : i32 {
    PASS_CLEANUP,                // destructors, and then on
    PASS_TYPES,                  // clauses of other types
    PASS_SETJMP,                 // a longjmp, by a call with a setjmp of its own
};

struct ExnPass {                 // a pad that it lands on along the way
    i32             kind;
    i32             frame;
    iz              beg;         // where that begins,
    iz              at;          //   and where it passes the exception on
    Slice<ExnCatch> list;        // its clauses, none for catch (...)
};

enum : i32 {
    WILL_UNKNOWN,
    WILL_CATCH,
    WILL_TERMINATE,              // by noexcept, or as it leaves a destructor
    WILL_DIE,                    // in a cleanup that doesn't return, or like the
                                 //   one before, but it isn't known as that
    WILL_LEAVE,                  // nothing catches it: it ends the program
};

struct Forecast {
    i32             will;
    i32             frame;       // of ExnView's, or -1 for WILL_LEAVE
    iz              beg;         // where in it: the pad begins,
    iz              at;          //   and the handler,
    ExnCatch        taken;       //   by this clause
    Slice<ExnCatch> list;        //   of these
    i32             label;       // of a longjmp: which setjmp of the frame's
    Slice<ExnPass>  passed;      // the first EXN_PADS
};

struct ExnHandler {
    b32 ok;
    b32 ref;                     // it gets the exnref, to pass on
    b32 all;                     // it's for any tag
    i32 to;                      // the block that its label names
};

// The clause of a try_table that takes a tag, if any. Its label counts from
// outside of the try_table.
static ExnHandler exnhandler(ExnView *g, Slice<InstBlock> b, i32 block, u32 tag)
{
    ExnHandler r = {};
    DwCur      c = {g->code->wasm, b[block].vec};
    u64        n = b[block].op==WASM_TRYTABLE ? dwuleb(&c) : 0;
    for (; n && !r.ok && !c.bad; n--) {
        InstCatch t = instcatch(&c);
        r.ok  = t.kind>=2 || t.tag==tag;
        r.ref = t.kind & 1;
        r.all = t.kind >= 2;
        r.to  = evlabel(b, b[block].up, t.label);
        g->work--;
    }
    return r;
}

// What a pad does with it (PAD_*). By how LLVM makes them: a try's clauses
// share one for C++'s tag, with an exnref only if it may pass the exception
// on. A cleanup is for any tag, with one, and what must terminate without.
static i32 exnverdict(Eval *ev, ExnHandler h)
{
    EvEnd *e     = ev->ends;
    b32    pass  = e[PAD_PASSES].ok;
    b32    stays = e[PAD_CATCHES].ok || e[PAD_RETURNS].ok || e[PAD_DIES].ok;
    b32    taken = ev->pick.ok && ev->pick.taken.selector;
    if (evspent(ev)) {
        return PAD_UNKNOWN;
    } else if (h.all && ev->e->kind!=EXN_OTHER) {
        return pass              ? PAD_PASSES :
               e[PAD_DIES].ok    ? PAD_DIES :
               e[PAD_RETURNS].ok ? PAD_CATCHES : PAD_UNKNOWN;
    } else if (taken) {
        return stays ? PAD_CATCHES : PAD_UNKNOWN;  // the table and the code are to agree
    } else if (e[PAD_UNKNOWN].ok || pass==stays || ((ev->asked || ev->within) && !ev->pick.ok)) {
        return PAD_UNKNOWN;
    }
    return pass ? PAD_PASSES : PAD_CATCHES;
}

static Forecast exnforecast(ExnView *g, Exn *e, Arena *perm, Arena scratch)
{
    Forecast r = {};
    g->work = EXN_WORK;
    for (i32 i = 0; i < g->nframes; i++) {
        swashm_DebugFrame *f = &g->frames[i];
        if (!f->debug || f->nlocals<0) {
            continue;            // a host function, or one not yet entered
        }
        r.frame = i;
        r.at    = (iz)f->frame.offset;
        Slice<InstBlock> b = exnblocks(g->code, f->frame.funcidx);
        if (!b.len) {
            return r;
        }
        Arena       t      = scratch;
        iz          bytes  = b[0].end - b[0].body + 1;
        u8         *seen   = 0;  // all of these once a pad needs them
        swashm_Val *locals = 0;
        EvWrite    *writes = 0;
        for (i32 k = instblockat(b, r.at); k > 0;) {
            ExnHandler h = exnhandler(g, b, k, e->tag);
            if (!h.ok) {
                k = b[k].up;
                continue;
            } else if (!fits(&t, 2*EXN_ROOM + bytes + f->nlocals*(iz)sizeof(swashm_Val)) ||
                       g->work<0) {
                return r;
            }
            seen = seen ? seen : alloc<u8>(&t, bytes);
            if (!locals) {
                locals = alloc<swashm_Val>(&t, f->nlocals);
                swashm_debuglocals(g->exec, i, locals, f->nlocals);
            }
            Eval ev = {};
            ev.g       = g;
            ev.e       = e;
            ev.blocks  = b;
            ev.inst    = f->frame.instance;
            ev.locals  = locals;
            ev.nlocals = f->nlocals;
            ev.all     = h.all;
            ev.seen    = seen;
            ev.a       = &t;
            EvPath p = {};
            p.pc     = b[k].begin;
            p.writes = writes;
            for (i32 n = 0; n<e->nvalues && !h.all; n++) {
                evpush(&ev, &p, n ? EvVal{} : EvVal{e->payload, EV_NUM});
            }
            if (h.ref) {
                evpush(&ev, &p, {0, EV_EXN});
            }
            i32 how = PAD_CATCHES;  // a label of the function's own: a return
            iz  beg = b[k].begin;
            if (evbranch(&ev, &p, h.to)) {
                beg = p.pc;
                for (b32 more = 1; more;) {
                    __builtin_memset(seen, 0, (uz)bytes);
                    g->work -= (i32)(bytes/64);
                    evwalk(&ev, p);
                    how      = exnverdict(&ev, h);
                    more     = how==PAD_DIES && h.ref && !ev.edges;
                    ev.edges = more;  // it may go on yet, but only by a throw
                }
            }
            Slice<ExnCatch> list = {};
            b32             room = r.passed.len<EXN_PADS && fits(perm, EXN_ROOM);
            for (iz c = 0; c<ev.catches.list.len && room; c++) {
                list = push(perm, list, ev.catches.list[c]);
            }
            EvEnd end = ev.ends[how];
            r.beg = beg;
            r.at  = end.ok ? end.at : beg;
            if (how != PAD_PASSES) {
                Inst last = instat(g->code->ops, g->code->wasm, r.at);
                b32  ends = last.op==WASM_CALL && g->code->rt[last.a]==RT_TERMINATE;
                r.taken = ev.pick.taken;
                r.list  = list;
                r.label = ev.label;
                r.will  = how==PAD_UNKNOWN ? WILL_UNKNOWN :
                          how!=PAD_DIES    ? WILL_CATCH :
                          ends             ? WILL_TERMINATE : WILL_DIE;
                return r;
            }
            if (room) {
                i32 kind = h.all ? PASS_CLEANUP : e->kind==EXN_LONGJMP ? PASS_SETJMP : PASS_TYPES;
                r.passed = push(perm, r.passed, ExnPass{kind, i, beg, end.at, list});
            }
            p.writes = end.writes;
            evforget(&ev, &p);
            writes = p.writes;
            k      = instblockat(b, end.at);
        }
    }
    r.will  = WILL_LEAVE;
    r.frame = -1;
    r.beg   = 0;
    r.at    = 0;
    return r;
}

// Where in a function its setjmp with this label is called, or -1. clang has
// __wasm_setjmp(env, label, what this call goes by), the label a constant, or
// a local that was set to one just before.
static iz exnsetjmp(ExnView *g, i32 func, i32 label)
{
    ExnCode         *c     = g->code;
    swashm_DebugFunc f     = swashm_debugfunc(c->module, func);
    EvVal            s[64] = {};  // the operands pushed last
    u32              n     = 0;
    EvWrite          l[64] = {};  // and the locals set last
    u32              m     = 0;
    for (iz at = (iz)f.start; at < (iz)(f.body+f.size);) {
        Inst i = instat(c->ops, c->wasm, at);
        if (!i.next) {
            return -1;
        }
        InstArity k = instarity(&i);
        switch (i.op) {
        case WASM_CALL:
            k = {c->sigs[i.a].nparams, c->sigs[i.a].nresults};
            if (c->rt[i.a]==RT_SETJMP && s[(n-2)%countof(s)].k==EV_NUM &&
                    s[(n-2)%countof(s)].v==(u64)label) {
                return at;
            }
            break;
        case WASM_LOCALSET: case WASM_LOCALTEE:
            l[m%countof(l)].addr = i.a;
            l[m%countof(l)].v    = s[(n-1)%countof(s)];
            m++;
            k = {i.op==WASM_LOCALSET, 0};
            break;
        case WASM_LOCALGET: {
            u32 j = m;
            for (; j && m-j<countof(l) && l[(j-1)%countof(l)].addr!=i.a; j--) {}
            s[n++%countof(s)] = j && m-j<countof(l) ? l[(j-1)%countof(l)].v : EvVal{};
            k = {};
        } break;
        case WASM_GLOBALGET:
            k = {0, 1};
            break;
        case WASM_GLOBALSET: case WASM_DROP:
            k = {1, 0};
            break;
        case WASM_SELECT: case WASM_SELECTT:
            k = {3, 1};
            break;
        }
        n -= (u32)k.params;
        for (; k.results>0; k.results--) {
            s[n++%countof(s)] = i.op==WASM_I32CONST ? EvVal{(u32)i.a, EV_NUM} : EvVal{};
        }
        at = i.next;
    }
    return -1;
}
