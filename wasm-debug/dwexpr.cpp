// Expressions: what a watch, a condition, or a view's rule comes to
//
// C's and C++'s, of what a stopped call holds: members, elements, casts,
// comparisons, arithmetic with the widths and signs that the program's has.
// Nothing is called and nothing is changed. Text compares by its bytes
// (name == "main"). What has a view tells its size(), empty(), front(),
// back(), data(), get() and value().
//
//     expr = expr OP expr | expr ? expr : expr | (* & - + ! ~) expr
//          | (type) expr | type(expr) | static_cast<type>(expr) | sizeof(type)
//          | sizeof expr | (expr) | (expr,format) | expr.name | expr->name
//          | expr[expr] | expr[#n] | name | name#n | a::b<c>::d
//          | 12 | 0x1f | 017 | 1.5f | 0x1p-3 | 'c' | "text"
//          | true | false | nullptr
//     type = (name | typeof(expr) | funcof(expr) | classof(expr)) {<n>}
//            {* | const} [& | [n] | (*)[n]]
//
// A name is what it would be in the function, from its innermost scope out:
// of the variables, a lambda's captures, a class and its bases, a template's
// arguments, a namespace. If that has none, it may be the only one of its
// name elsewhere. Numbers go by the types of the program's language, which
// for an enumerator and a comparison differ between C and C++.
//
// Where C leaves open what comes of it, as for a shift by too much, there
// is no value but the reason why. In a rule (dwviews.cpp) names are members
// of the value it is for, and $0, $1 and so on are its type's template
// arguments, $# how many there are, and $i the place of an item. T<n> is a
// template's argument n, and is(type, name) tells whether a type's name is
// so, * for any part of it.
//
// This is free and unencumbered software released into the public domain.

static DwObj dwexpr(DwView *v, Arena *a, DwPath *p, i32 level = 0);
static DwObj viewexpr(DwView *v, Arena *a, DwPath p, Str s);
static b32   viewthrough(DwView *v, Arena *a, DwObj *o);
static Str   viewgone(DwView *v, Arena *a, DwObj *o);
static DwObj viewplain(DwView *v, Arena *a, DwObj o);
static i32   viewbool(DwView *v, Arena *a, DwObj *o, Str *why);
static i32   viewmay(DwView *v, Arena *a, DwObj *o);
static ViewClause *viewlet(DwView *v, ViewRule *r, Str name);
static Str   viewlets(ViewClause *c);  // to what
static DwObj viewitem(DwView *v, Arena *a, DwObj *o, i64 i, DwObj *key, b32 *is);
static DwObj viewcall(DwView *v, Arena *a, DwObj o, Str name, b32 arrow);
static void  viewformat(DwView *v, Arena *a, DwPath *p, DwObj *o);
static b32   viewmatch(DwInfo *d, Str p, Str s);
static Str   viewcut(Str *s, Str sep);
static ViewRule *viewbefore(DwView *v, Arena *a, ViewRule *r, ViewClause *c);

static Str   dwfar        = "there are more items than it looks through";
static Str   dwtoodeep    = "it is nested too deep";
static Str   dwuncalled   = "nothing is called here";
static Str   dwunchanged  = "nothing is changed here";
static Str   dwbroad      = "it is too wide to compute with";
static Str   dwbyzero     = "it divides by zero";
static Str   dwunpointed  = "it is a function that no pointer is to";
static Str   dwuncast     = "it can't be cast to that";
static Str   dwempty      = "it is empty";
static Str   dwobjectless = "it is a member, and there is no object here";
static Str   dwseveral    = "there are several of that name: say which, as in a::name";
static Str   dwunsaid     = "only the template's name has its value";

// What an expression has where a type may be.
struct DwType {
    b32   ok;     // it is a type
    b32   plain;  // it is no more than a name, which may be a variable's
    b32   value;  // it is a template's argument that is a value
    b32   ref;    // it is a reference to that
    DwDie type;   // none for void
    DwObj is;
    Str   why;
};

typedef __float128        f128;  // as Wasm's long double is

enum : i32 { NUM_INT = 1, NUM_UINT, NUM_FLOAT, NUM_POINTER };

struct DwNum {
    i32   kind = {};  // 0 for none
    i32   size = {};  // in bytes, as C computes with it: 4, 8 or 16
    i32   rank = {};  // 0 for an int, 1 for a long, 2 for a long long, 3 for an __int128
    i32   bits = {};  // of a _BitInt, which C computes with as it is, 0 for others
    u128  u    = {};  // extended to all of them, by its sign
    f128  f    = {};
    DwDie to   = {};  // what a pointer is to, or a _BitInt's type
};

static DwNum  dwoperand(DwView *v, Arena *a, DwObj *o, Str *why);
static DwType dwtyped(DwView *v, Arena *a, DwPath *p);

// A value of a type, of its lowest bytes.
static DwObj dwmade(Arena *a, DwDie type, u128 u)
{
    DwObj r = {type};
    r.bytes = {alloc<u8>(a, 16), 16};
    for (i32 i = 0; i < 16; i++) {
        r.bytes[i] = (u8)(u >> 8*i);
    }
    return r;
}

// A type's alignment, 0 if it isn't known: that of any part of it.
static i64 dwalignof(DwView *v, DwDie type, i32 deep = 0)
{
    DwDie t = dwbare(v->d, type);
    i64   r = dwnum(dwattr(v->d, &t, DW_AT_alignment), 0);
    if (r>0 || deep>16) {
        return r;
    } else if (t.tag == DW_TAG_array) {
        return dwalignof(v, dwfollow(v->d, &t, DW_AT_type), deep+1);
    } else if (!dwisstruct(t.tag)) {
        return dwbytesof(v, t);
    }
    r = 1;
    Slice<DwField> f = dwfields(v->d, t);
    for (iz i = 0; i<f.len && v->d->work>0; i++) {
        DwDie e = dwdie(v->d, t.u, f[i].off);
        i64   n = dwalignof(v, dwfollow(v->d, &e, DW_AT_type), deep+1);
        r = n>r ? n : r;
        v->d->work--;
    }
    return r;
}

static DwObj dwnumber(DwView *v, Arena *a, i32 own, u128 u)
{
    return dwmade(a, dwentry(v->d, v->d->own[own]), u);
}

static DwObj dwtruth(DwView *v, Arena *a, b32 is)  // which is an int in C
{
    return dwnumber(v, a, v->c ? OWN_TRUTH : OWN_BOOL, is!=0);
}

// A template's argument that is a value, by its entry: a number, or where
// something is. Of an object there is no more than what the name has, and of
// a function where its code is, which is no pointer to it.
static DwObj dwargvalue(DwView *v, Arena *a, DwDie e)
{
    DwInfo *d    = v->d;
    DwDie   type = dwfollow(d, &e, DW_AT_type);
    DwDie   t    = dwbare(d, type);
    b32     func = dwbare(d, dwfollow(d, &t, DW_AT_type)).tag == DW_TAG_functype;
    b32     is   = dwattr(d, &e, DW_AT_value).form || (!func && dwattr(d, &e, DW_AT_location).form);
    return is ? dwvariable(v, a, e) : dwnone(type, dwunsaid);
}

// A type's template argument, those of a pack one by one: a type, or if it
// is a value, that. Those of a function are had by its declaration.
struct DwArg {
    b32   ok;
    b32   dflt;   // it is what it would be anyway
    DwDie type;   // or none,
    DwObj value;  // and a value
};

static i32 dwargs(DwView *v, Arena *a, DwDie t, i32 n, DwArg *r)  // how many there are
{
    i32    count = 0;
    DwKids k     = dwkids(v->d, &t);
    for (DwDie e; (e = dwkid(v->d, &k)).tag;) {
        if (e.tag == DW_TAG_argpack) {
            count += dwargs(v, a, e, n-count, r);
        } else if (e.tag==DW_TAG_typearg || e.tag==DW_TAG_valuearg) {
            if (count++ == n) {
                r->ok   = 1;
                r->dflt = dwattr(v->d, &e, DW_AT_dflt).form != 0;
                if (e.tag == DW_TAG_valuearg) {
                    r->value = dwargvalue(v, a, e);
                } else {
                    r->type = dwfollow(v->d, &e, DW_AT_type);
                }
            }
        } else if (count) {
            break;  // Clang has them first, before much else
        }
    }
    return count;
}


// Names of types and of values

static iz dwnamesof(DwInfo *d, u32 name)  // the first of DwInfo.names with a name, or past it
{
    iz lo = 0;
    for (iz hi = d->names.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if (d->names[mid].name < name) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static b32 dwsameclass(DwInfo *d, DwDie x, DwDie y)  // each unit has its own of one
{
    u64 full[2] = {1, 2};
    for (i32 i = 0; i < 2; i++) {
        i32 k = dwnestat(d, i ? y.off : x.off);
        full[i] = k>=0 && d->nests[k].name ? d->nests[k].full : full[i];
    }
    return x.off==y.off || full[0]==full[1];
}

// Whether two types are the same but for other names that they may go by.
static b32 dwsametype(DwView *v, DwDie x, DwDie y, i32 deep = 0)
{
    DwInfo *d     = v->d;
    DwDie   t[2]  = {x, y};
    i32     is[2] = {};  // const, volatile
    for (i32 i = 0; i < 2; i++) {
        for (i32 k = 0; k<DW_DEEP && dwnamesonly(t[i].tag); k++) {
            is[i] |= t[i].tag==DW_TAG_const ? 1 : t[i].tag==DW_TAG_volatile ? 2 : 0;
            t[i] = dwfollow(d, &t[i], DW_AT_type);
        }
        t[i] = dwbare(d, t[i]);
    }
    u32 tag = t[0].tag;
    if (is[0]!=is[1] || deep>8 || (tag!=t[1].tag && !(dwisstruct(tag) && dwisstruct(t[1].tag)))) {
        return 0;
    } else if (t[0].off == t[1].off) {
        return 1;
    } else if (dwisstruct(tag) || tag==DW_TAG_enum) {
        return dwsameclass(d, t[0], t[1]);
    } else if (tag == DW_TAG_base) {
        return dwname(d, t[0])==dwname(d, t[1]) && dwbytesof(v, t[0])==dwbytesof(v, t[1]);
    } else if (!dwispointer(tag) && tag!=DW_TAG_array) {
        return 0;
    }
    b32 same = tag!=DW_TAG_array || dwbytesof(v, t[0])==dwbytesof(v, t[1]);
    return same && dwsametype(v, dwfollow(d, &t[0], DW_AT_type), dwfollow(d, &t[1], DW_AT_type), deep+1);
}

// What a reference's type is one to, or a type itself.
static DwDie dwreferent(DwInfo *d, DwDie type)
{
    DwDie t = dwbare(d, type);
    return t.tag==DW_TAG_reference || t.tag==DW_TAG_rvalue ? dwfollow(d, &t, DW_AT_type) : type;
}

// Whether a template's class is that of these arguments, as the user writes
// them: those that it has by itself may be left out. In a rule a * is for any,
// and as the last for all others.
static b32 dwsameargs(DwView *v, Arena *a, DwDie t, Str args, b32 rule = 0)
{
    i32   n   = 0;
    DwArg has = {};
    for (iz end = 0; args.len; args = cuthead(args, end<args.len ? end+1 : end), n++) {
        for (end = 0; end<args.len && args[end]!=',';) {
            iz past = cpin("<([", args[end]) ? dwpastargs(args, end) : end;
            end = past>end ? past : end+1;
        }
        DwPath p = {};
        p.s = trim(takehead(args, end));
        has = {};
        dwargs(v, a, t, n, &has);
        if (rule && p.s=="*" && (has.ok || end==args.len)) {
            if (end == args.len) {
                return 1;
            }
            continue;
        } else if (!has.ok) {
            return 0;
        } else if (has.value.type.tag) {
            Str   why[2] = {};
            DwObj x = dwexpr(v, a, &p);
            DwNum k = dwoperand(v, a, &x, &why[0]);
            DwNum m = dwoperand(v, a, &has.value, &why[1]);
            if (why[0].len || why[1].len || dwpeek(&p) || k.u!=m.u || k.f!=m.f) {
                return 0;
            }
            continue;
        }
        DwType is  = dwtyped(v, a, &p);
        DwDie  of  = dwreferent(v->d, has.type);
        b32    ref = of.off != has.type.off;
        if (!is.ok || is.value || is.ref!=ref || dwpeek(&p) || !dwsametype(v, of, is.type)) {
            return 0;
        }
    }
    has = {};
    return dwargs(v, a, t, n, &has)==n || has.dflt;
}

// A name with each template's arguments in it as the debug info has them, if
// it has one of these: Box<unsigned int> for Box<unsigned>.
static Str dwspelled(DwView *v, Arena *a, Str whole)
{
    DwInfo *d   = v->d;
    iz      beg = 0;  // of the name at hand
    v->deep++;
    for (iz i = 0; i<whole.len && v->deep<DW_DEEP; i++) {
        iz end = whole[i]=='<' ? dwpastargs(whole, i) : i;
        beg = whole[i]==':' ? i+1 : beg;
        if (end == i) {
            continue;
        }
        Str one  = takehead(cuthead(whole, beg), end-beg);
        Str args = takehead(cuthead(whole, i+1), end-i-2);
        u32 name = dwhash(one);
        u32 base = dwbasehash(one);
        iz  k    = dwnamesof(d, name);
        b32 is   = k<d->names.len && d->names[k].name==name;
        k = dwnamesof(d, base);
        for (; !is && k<d->names.len && d->names[k].name==base && d->work-->0; k++) {
            DwDie   t = dwentry(d, d->names[k].off);
            DwScope s = dwinner(d, d->names[k].func, dwnestof(d, (i32)t.off));
            is = dwisin(d, &s, takehead(whole, beg)) && dwsameargs(v, a, t, args);
            if (is) {
                Str rest = cuthead(whole, end);
                Str by   = dwname(d, t);
                whole = concat(a, concat(a, takehead(whole, beg), by), rest);
                end   = beg + by.len;
            }
        }
        i = end - 1;
    }
    v->deep--;
    return whole;
}

// The type or the enumerator of a name that the innermost variable has which
// is of one: what that name means where it is declared.
static DwDie dwusedas(DwView *v, u32 name, b32 item)
{
    DwInfo *d = v->d;
    for (iz i = v->vars.len-1; i>=0 && d->work>0; i--) {
        DwDie e = dworigin(d, v->vars[i].e);
        DwDie t = dwfollow(d, &e, DW_AT_type);
        for (i32 n = 0; n<8 && t.tag; n++) {
            DwKids k = item && t.tag==DW_TAG_enum ? dwkids(d, &t) : DwKids{0, 0, 0, 1};
            for (DwDie x; (x = dwkid(d, &k)).tag;) {
                if (dwhash(dwname(d, x)) == name) {
                    return x;
                }
            }
            if (!item && dwhash(dwname(d, t))==name) {
                return t;
            }
            t = dwfollow(d, &t, DW_AT_type);
        }
    }
    return {};
}

// A template's argument by the name that its parameter has, of a function's
// or a class's.
static DwFound dwargnamed(DwInfo *d, DwDie t, u32 name, b32 item)
{
    DwFound r = {};
    DwKids  k = dwkids(d, &t);
    for (DwDie e; !r.ok && (e = dwkid(d, &k)).tag;) {
        if (e.tag==(item ? DW_TAG_valuearg : DW_TAG_typearg) && dwhash(dwname(d, e))==name) {
            r.ok  = 1;
            r.e   = item ? e : dwfollow(d, &e, DW_AT_type);
            r.arg = item;
        }
    }
    return r;
}

// What a name can be asked for as. In C the tags of structs, unions and enums
// are apart from the other types' names.
enum : i32 {
    NAMED_TYPE,
    NAMED_TAG,    // as after struct in C
    NAMED_VALUE,  // an enumerator, or a template's argument that is a number
};

// A type so, or a value that no variable has, as the function would have it.
// Each unit has its own of those that they share.
static DwFound dwtypenamed(DwView *v, Arena *a, Str whole, i32 kind)
{
    DwInfo *d    = v->d;
    whole = find(whole, "<")<0 ? whole : dwspelled(v, a, whole);
    iz      cut    = dwscopelen(whole);
    Str     in     = takehead(whole, cut);
    u32     name   = dwhash(cuthead(whole, cut));
    b32     item   = kind == NAMED_VALUE;
    i32     body   = v->scopes.len ? v->scopes[0].func : 0;
    DwDie   of     = {};  // the class that a::b:: is, when that was looked for
    b32     looked = in.len<3;
    DwFound r      = {};
    i32     most   = -1;
    i32     has    = -1; // the class that that is a base's of, or a scope's,
    i32     level  = 0;  // and which
    i64     line   = 0;  // where that is declared, if it's the function's own
    u64     was    = 0;
    b32     others = 0;  // some that are seen from it are something else
    for (iz i = dwnamesof(d, name); i<d->names.len && d->names[i].name==name && d->work>0; i++) {
        DwDie   e    = dwentry(d, d->names[i].off);
        i32     nest = dwnestof(d, (i32)e.off);
        b32     tag  = dwisstruct(e.tag) || e.tag==DW_TAG_enum;
        DwScope at   = dwinner(d, d->names[i].func, nest);
        DwScope s    = at;
        d->work--;
        if (!name || (e.tag==DW_TAG_enumerator)!=item || (kind==NAMED_TAG && !tag)) {
            continue;
        }
        b32 is = dwisin(d, &s, in);
        if (!is && !looked) {
            DwFound f = dwtypenamed(v, a, cuttail(in, 2), NAMED_TYPE);
            of     = f.ok && !f.many ? dwbare(d, f.e) : of;
            looked = 1;
        }
        b32 it = !is && of.tag && at.nest>=0 && d->nests[at.nest].off==of.off;
        i32 up = !is && !it && of.tag && at.nest>=0 ? dwinherits(d, of, d->nests[at.nest].full) : 0;
        if (!is && !it && !up) {
            continue;  // nor is it of a base's
        }
        b32   own  = is && s.func && s.func==body;
        DwDie said = item && nest>=0 ? dwscopedie(d, {0, nest}) : e;
        i64   here = own ? dwnum(dwattr(d, &said, DW_AT_declline), 0) : 0;
        if (own && v->line && here>v->line) {
            continue;  // it's yet to come
        }
        i32 seen = is ? dwseen(v, s) : 0;
        i32 rank = 2*(is ? DW_NEAR+seen : DW_NEAR-1-up) + (e.u==v->unit) +
                   (v->c && kind==NAMED_TYPE && !tag ? 1<<20 : 0);
        u64 one  = item ? dwattr(d, &e, DW_AT_value).u  // what tells it from another
                        : dwfullname(d->nests, nest, name)*31 + (u64)dwbytesof(v, e);
        one    ^= s.func ? (u64)e.off<<32 : 0;
        others |= seen && r.seen && one!=was;

        // Of a class and its bases, what one has hides what its own bases
        // have, however near these are by another way
        i32 mine = seen>1 || !is ? at.nest : -1;
        i32 by   = is ? (seen + DW_NEAR-2)/DW_NEAR : -1;
        b32 two  = mine>=0 && has>=0 && by==level && mine!=has;
        if (two && dwinherits(d, dwscopedie(d, {0, has}), d->nests[mine].full)) {
            continue;
        }
        b32 over = two && dwinherits(d, dwscopedie(d, {0, mine}), d->nests[has].full);
        if (over || rank>most || (rank==most && own && here>=line)) {
            r.ok   = 1;
            r.many = 0;
            r.seen = seen;
            r.e    = e;
            was    = one;
            most   = rank;
            line   = here;
            has    = mine;
            level  = by;
        } else {
            r.many |= rank==most && !own && one!=was;
        }
    }
    if (others && line) {
        // Clang doesn't say which of a function's blocks has a type: it may
        // be one that is over
        DwDie used = dwusedas(v, name, item);
        r.e    = used.tag ? used : r.e;
        r.many = !used.tag && v->apart;
    }
    for (iz i = 0; i<v->scopes.len && name && !in.len && kind!=NAMED_TAG && r.seen<dwnear(v, i); i++) {
        DwDie   t = dwscopedie(d, v->scopes[i]);
        b32     f = v->scopes[i].func != 0;
        DwDie   o = f ? dworigin(d, t) : DwDie{};
        DwFound x = {};
        if (!f && !dwisstruct(t.tag)) {
            break;  // the namespaces around them
        } else if (i || !f || v->args) {
            x = dwargnamed(d, t, name, item);
            x = x.ok || !f || o.off==t.off ? x : dwargnamed(d, o, name, item);
        }
        if (!x.ok && !item && !f && dwbasehash(dwname(d, t))==~name) {
            x.ok = 1;  // the class's own, as it has it in itself
            x.e  = t;
        }
        if (x.ok) {
            x.seen = dwnear(v, i);
            return x;
        }
    }
    return r;
}

// An enumerator: a number of its enum's type, or an int, as C has those of an
// enum whose values all fit one.
static DwObj dwenumerator(DwView *v, Arena *a, DwDie e)
{
    DwInfo *d    = v->d;
    i32     nest = dwnestof(d, (i32)e.off);
    DwDie   t    = dwscopedie(d, {0, nest});
    u64     u    = dwattr(d, &e, DW_AT_value).u;
    if (nest>=0 && !d->nests[nest].wide && dwisc(d, e.u) && dwbytesof(v, t)==4) {
        return dwnumber(v, a, OWN_INT, u);
    }
    DwObj r = dwmade(a, t, u);
    r.radix = v->hex ? 16 : 10;  // not its name again
    return r;
}

static DwObj dwvalued(DwView *v, Arena *a, DwFound *f)  // of a NAMED_VALUE
{
    return f->many ? dwnone({}, dwseveral) :
           f->arg  ? dwargvalue(v, a, f->e) : dwenumerator(v, a, f->e);
}

// The declaration of the function that a pointer is to: its entry, or if so
// asked, that of its class.
static DwDie dwfuncof(DwView *v, DwObj *o, b32 cls, Str *why)
{
    DwInfo *d   = v->d;
    u64     i   = dwbits(v, o, why);
    iz      at  = why->len || !v->placer ? -1 : v->placer(v->ctx, i);
    i32     k   = at<0 ? -1 : dwcallat(d, at);
    for (; k>=0 && d->calls[k].up>=0; k = d->calls[k].up) {}
    if (k < 0) {
        return {};
    } else if (!cls) {
        return dwcalldie(d, k);
    }
    i32 nest = dwnestof(d, (i32)dworigin(d, dwcalldie(d, k)).off);
    return nest<0 ? DwDie{} : dwentry(d, d->nests[nest].off);
}

// An object of a class with virtual functions as what it really is, by what
// precedes their table: how far on it begins, and its type's name, as
// 6Circle or N3app6CircleE. As it was if that can't be told, or is the same.
static DwObj dwdynamic(DwView *v, DwObj o)
{
    DwInfo *d   = v->d;
    DwDie   t   = dwbare(d, o.type);
    b32     has = 0;
    for (i32 i = 0; i<8 && !has && dwisstruct(t.tag) && o.mem && !o.why.len && !o.raw; i++) {
        Slice<DwField> f    = dwfields(d, t);
        DwDie          base = {};
        for (iz k = 0; k<f.len && !has && !base.tag; k++) {
            DwDie e = dwdie(d, t.u, f[k].off);
            if (dwnum(dwattr(d, &e, DW_AT_member), 0)) {
                continue;
            }
            has  = e.tag==DW_TAG_member && startswith(dwname(d, e), "_vptr");
            base = e.tag==DW_TAG_inherit ? e : base;
        }
        t = has ? t : dwbare(d, dwfollow(d, &base, DW_AT_type));
    }
    i32 w = dwasz(d);
    if (!has) {
        return o;
    }
    DwCur vptr = {dwmem(v, o.at, w)};
    u64   at   = dwint(&vptr, w);
    DwCur head = {at<(u64)(2*w) ? Str{} : dwmem(v, at-(u64)(2*w), 2*w)};
    i64   back = dwsigned(dwint(&head, w), w);
    u64   info = dwint(&head, w);
    DwCur type = {head.bad || !info ? Str{} : dwmem(v, info+(u64)w, w)};
    u64   text = dwint(&type, w);
    Str   s    = type.bad || text>=(u64)v->mem.len ? Str{} : cuthead(v->mem, (iz)text);
    s = takehead(s, s.len<200 ? s.len : 200);
    if (!fits(&v->tmp, 40<<10)) {
        return o;
    }
    Arena was = v->tmp;
    Arena a   = carve(&v->tmp, 28<<10);
    Buf   b(&a, 256);
    b32   in  = s.len && s[0]=='N';
    for (s = cuthead(s, in); s.len && digit(s[0]);) {
        iz n = 0;
        for (; s.len && digit(s[0]) && n<200; s = cuthead(s, 1)) {
            n = 10*n + s[0] - '0';
        }
        if (n > s.len) {
            s = {};  // it's none
            break;
        } else if (!startswith(s, "_GLOBAL__N_")) {
            print(&b, "::");  // its whole name
            print(&b, takehead(s, n));
        }
        s = cuthead(s, n);
        if (!in) {
            break;
        }
    }
    b32     ok = s.len && s[0]==(in ? 'E' : 0) && b.len;
    DwFound f  = ok ? dwtypenamed(v, &a, finish(&b), NAMED_TYPE) : DwFound{};
    DwDie   is = f.many ? DwDie{} : f.e;
    v->tmp = was;
    if (dwisstruct(is.tag) && back<=0 && back>-(1<<20) && is.off!=dwbare(d, o.type).off) {
        o.type = is;
        o.at  += (u64)back;
    }
    return o;
}

static b32 dwkeyword(DwPath *p, Str word)  // take it, if it is next
{
    iz at = p->i;
    b32 r = dwword(p) == word;
    p->i = r ? p->i : at;
    return r;
}

static b32 dwtake(DwPath *p, u8 c)
{
    b32 r = dwpeek(p) == c;
    p->i += r;
    return r;
}

static b32 dwcalls(DwPath *p, u8 c, Str word)  // word and a ( or <, or it stays where it was
{
    iz  at = p->i;
    b32 r  = dwkeyword(p, word) && dwtake(p, c);
    p->i = r ? p->i : at;
    return r;
}

enum : i32 { SAID_TAG = 1, SAID_CONST = 2, SAID_VOLATILE = 4 };

// C's own names of numbers, in any order that C has them, and whether there
// was a struct, a union or an enum before what is next, or a const.
static i32 dwbuiltin(DwPath *p, i32 *said)  // of OWN_*, OWN_COUNT for void, or -1
{
    i32 r = -1, longs = 0, uns = 0;
    for (;;) {
        iz  at = p->i;
        Str w  = dwword(p);
        if (w=="const" || w=="volatile" || w=="typename") {
            *said |= w=="const" ? SAID_CONST : w=="volatile" ? SAID_VOLATILE : 0;
        } else if (w=="struct" || w=="union" || w=="enum" || w=="class") {
            *said |= SAID_TAG;
        } else if (w == "unsigned" || w == "signed") {
            uns = w == "unsigned" ? 1 : -1;
            r   = r<0 ? (i32)OWN_INT : r;
        } else if (w == "long") {
            longs++;
            r = r<0 ? (i32)OWN_INT : r;
        } else {
            i32 k = w=="int" ? OWN_INT : w=="char" ? OWN_CHAR : w=="short" ? OWN_SHORT :
                    w=="bool" || w=="_Bool" ? OWN_BOOL : w=="float" ? OWN_FLOAT :
                    w=="double" ? OWN_DOUBLE : w=="__int128" ? OWN_WIDE : w=="void" ? OWN_COUNT : -1;
            if (k < 0) {
                p->i = at;
                break;
            }
            r = k==OWN_INT && r>=0 ? r : k;
        }
    }
    r = longs && r==OWN_INT ? (longs>1 ? (i32)OWN_LONG : (i32)OWN_IPTR) :
        longs && r==OWN_DOUBLE ? (i32)OWN_QUAD : r;
    b32 is = r==OWN_LONG || r==OWN_CHAR || r==OWN_SHORT || r==OWN_INT || r==OWN_IPTR || r==OWN_WIDE;
    return is && uns>0 ? r+1 : r==OWN_CHAR && !uns ? (i32)OWN_PLAIN : r;
}

// Whether one of a rule's own names is next, $i, $# or $0 and up, and not
// a name that begins with a $, as a program may have.
static b32 dwholder(DwPath *p)
{
    if (dwpeek(p)!='$' || !p->of) {
        return 0;
    }
    iz  at = p->i;
    Str w  = dwword(p);
    b32 r  = w=="$" ? dwpeek(p)=='#' : w=="$i" || digit(w[1]);
    p->i = at;
    return r;
}

// The program's own char, which may have a sign or not.
static DwDie dwchar(DwView *v, Arena *a)
{
    DwDie t = dwtypenamed(v, a, "char", NAMED_TYPE).e;
    return t.tag==DW_TAG_base && dwbytesof(v, t)==1 ? t : dwentry(v->d, v->d->own[OWN_CHAR]);
}

// Have what is in a rule look names up as from the type that it is for, not
// as the function would, whose scopes this returns.
static Slice<DwScope> dwruled(DwView *v, Arena *a, DwPath *p)
{
    Slice<DwScope> r = v->scopes;
    if (p->of) {
        v->scopes = dwscopes(v->d, a, {0, dwnestat(v->d, dwbare(v->d, p->of->type).off)});
    }
    return r;
}

static i32 dwdims(DwPath *p, i64 *dims, i32 most)  // how many [4] are next, or -1
{
    i32 n = 0;
    for (; n<most && dwtake(p, '['); n++) {
        Int k = parseint(dwword(p));
        dims[n] = k.val;
        if (!k.ok || k.val<0 || !dwtake(p, ']')) {
            return -1;
        }
    }
    return n;
}

// What may follow a type's name: the * of a pointer, and of one to an array
// (*)[4], an array's own [4], and the & of a reference, the last two only if
// nothing else is after that.
static void dwdeclarator(DwView *v, DwPath *p, DwType *r)
{
    DwInfo *d = v->d;
    while (r->ok && !r->value && !r->ref) {
        DwPath q     = *p;
        i32    stars = 0;
        i64    dims[8];
        if (dwtake(p, '*')) {
            r->type  = dwpointerto(d, r->type);
            r->plain = 0;
            continue;
        } else if (b32 is = dwkeyword(p, "const"); is || dwkeyword(p, "volatile")) {
            r->type  = dwconstof(d, r->type, !is);
            r->plain = 0;
            continue;
        } else if (dwtake(&q, '&')) {
            dwtake(&q, '&');
            u8 c = dwpeek(&q);
            if (c && c!=')' && c!='>') {
                break;  // the operator
            }
            r->ref   = 1;
            r->plain = 0;
        } else {
            b32 in = dwtake(&q, '(');
            for (; in && dwtake(&q, '*'); stars++) {}
            i32 n = !in || (stars && dwtake(&q, ')')) ? dwdims(&q, dims, countof(dims)) : 0;
            u8  c = dwpeek(&q);
            if (n<1 || (!in && c && c!=')' && c!='>')) {
                break;  // a variable's of that name, for one
            }
            for (; n; n--) {
                r->type = dwarrayof(d, r->type, dims[n-1]);
            }
            for (; stars; stars--) {
                r->type = dwpointerto(d, r->type);
            }
            r->plain = r->plain && !in;
        }
        p->i = q.i;
    }
}

// A type at a place in a path, which stays where it was if there is none.
static DwType dwtyped(DwView *v, Arena *a, DwPath *p)
{
    DwType  r    = {};
    DwInfo *d    = v->d;
    iz      at   = p->i;
    i32     said = 0;
    i32     k    = -1;
    if (dwholder(p)) {
        p->i++;
        Int n = parseint(dwword(p));
        DwArg arg = {};
        if (n.ok && n.val>=0 && n.val<1000) {
            dwargs(v, a, dwbare(d, p->of->type), (i32)n.val, &arg);
        }
        r.ok    = arg.ok;
        r.type  = arg.type;
        r.value = arg.ok && arg.value.type.tag;
        r.is    = arg.value;
    } else if ((k = dwbuiltin(p, &said)) >= 0) {
        r.ok   = 1;
        r.type = k==OWN_COUNT ? DwDie{} : k==OWN_PLAIN ? dwchar(v, a) : dwentry(d, d->own[k]);
    } else {
        u8  c    = dwpeek(p);
        b32 of   = dwkeyword(p, "typeof");
        b32 func = !of && dwkeyword(p, "funcof");
        b32 cls  = !of && !func && dwkeyword(p, "classof");
        if ((of || func || cls) && dwtake(p, '(')) {
            DwObj o = dwexpr(v, a, p);
            r.type  = of ? dwreferent(d, o.type) : dwfuncof(v, &o, cls, &o.why);
            r.ok    = dwtake(p, ')') && r.type.tag;
            r.why   = o.why;
        } else if (dwnamebyte(c) || c==':') {
            Str         name = dwscoped(p);
            iz          beg  = p->i - name.len;
            ViewClause *let  = p->rule ? viewlet(v, p->rule, name) : 0;
            if (let && v->deep<DW_DEEP) {
                DwPath q = *p;
                q.s    = viewlets(let);
                q.i    = 0;
                q.self = p->of;
                q.rule = viewbefore(v, a, p->rule, let);
                v->deep++;
                r = dwtyped(v, a, &q);
                v->deep--;
                r.ok    = r.ok && !dwpeek(&q);
                r.plain = 0;
                name    = {};
            }
            if (name.len) {
                b32            tag = said & SAID_TAG;
                iz             end = p->i<p->s.len && p->s[p->i]=='<' ? dwpastargs(p->s, p->i) : p->i;
                Str            all = takehead(cuthead(p->s, beg), end-beg);
                Slice<DwScope> was = dwruled(v, a, p);
                DwFound        f   = dwtypenamed(v, a, all, tag && v->c ? NAMED_TAG : NAMED_TYPE);
                iz             t   = dwnamesof(d, dwbasehash(all));
                b32            any = end>p->i && t<d->names.len && d->names[t].name==dwbasehash(all);
                i32            own = all=="iptr" ? OWN_IPTR : all=="uptr" ? OWN_UPTR : OWN_COUNT;
                if (own!=OWN_COUNT && (p->of || !f.ok)) {  // but in a rule the program's comes first
                    f    = {};
                    f.ok = 1;
                    f.e  = dwentry(d, d->own[own]);
                }
                v->scopes = was;
                r.ok      = f.ok && !f.many;
                r.type    = r.ok ? f.e : r.type;
                r.plain   = !tag;
                r.why     = r.ok ? Str{} : f.many ? dwseveral :
                            tag || any ? dwbad(a, "there is no ", all, " here").why : Str{};
                p->i      = end;
            }
        }
    }
    for (; r.ok && p->i<p->s.len && p->s[p->i]=='<';) {  // its argument
        iz  was = p->i++;
        Int n   = parseint(dwword(p));
        if (!n.ok || n.val<0 || n.val>999 || !dwtake(p, '>') || r.value) {
            p->i = was;
            break;
        }
        DwArg arg = {};
        dwargs(v, a, dworigin(d, dwbare(d, r.type)), (i32)n.val, &arg);
        if (!arg.ok) {  // a function's are where it is defined, too
            dwargs(v, a, dwbare(d, r.type), (i32)n.val, &arg);
        }
        r.ok    = arg.ok;
        r.type  = arg.type;
        r.value = arg.ok && arg.value.type.tag;
        r.is    = arg.value;
    }
    r.type  = said & SAID_CONST ? dwconstof(d, r.type) : r.type;
    r.type  = said & SAID_VOLATILE ? dwconstof(d, r.type, 1) : r.type;
    r.plain = r.plain && !(said & (SAID_CONST|SAID_VOLATILE));
    dwdeclarator(v, p, &r);
    p->i = r.ok ? p->i : at;
    return r;
}


// Operands

static u128 dwextend(u128 u, i32 kind, i32 bits)  // from so many
{
    i32 s = 128 - bits;
    return kind==NUM_INT ? (u128)((i128)(u<<s) >> s) : u<<s>>s;
}

static i32 dwwidth(DwNum *n)  // in bits
{
    return n->bits ? n->bits : 8*n->size;
}

static i32 dwbitint(DwInfo *d, DwDie t)  // how many bits a _BitInt has, 0 for others
{
    i64 n = t.tag==DW_TAG_base ? dwnum(dwattr(d, &t, DW_AT_bitsize), 0) : 0;
    return n>0 && n<=128 ? (i32)n : 0;
}

static f128 dwround(f128 f, i32 size)
{
    return size==4 ? (f128)(f32)f : size==8 ? (f128)(f64)f : f;
}

// A number as one of another type, rounded once.
static DwNum dwconvert(DwNum n, i32 kind, i32 size, i32 rank)
{
    if (kind != NUM_FLOAT) {
        n.u = dwextend(n.u, kind, 8*size);
    } else {
        f128 f = n.kind==NUM_FLOAT ? n.f : n.kind==NUM_INT ? (f128)(i128)n.u : (f128)n.u;
        n.f = dwround(f, size);
    }
    n.kind = kind;
    n.size = size;
    n.rank = rank;
    n.bits = 0;
    return n;
}

// Two numbers as those of the type that C computes with for them.
static void dwbalance(DwNum *x, DwNum *y)
{
    b32 fx = x->kind == NUM_FLOAT;
    b32 fy = y->kind == NUM_FLOAT;
    if (fx || fy) {
        i32 size = fx && (!fy || x->size>y->size) ? x->size : y->size;
        *x = dwconvert(*x, NUM_FLOAT, size, 0);
        *y = dwconvert(*y, NUM_FLOAT, size, 0);
        return;
    }
    i32   more = dwwidth(y) - dwwidth(x);
    b32   up   = !x->bits && !y->bits ? x->rank<y->rank : more>0 || (!more && !y->bits);
    DwNum hi   = up ? *y : *x;
    DwNum lo   = up ? *x : *y;
    b32   uns  = hi.kind==NUM_UINT || (lo.kind==NUM_UINT && dwwidth(&lo)>=dwwidth(&hi));
    hi.to = uns && hi.kind!=NUM_UINT ? lo.to : hi.to;  // one of as many bits
    for (i32 i = 0; i < 2; i++) {
        DwNum *n = i ? y : x;
        *n = dwconvert(*n, uns ? NUM_UINT : NUM_INT, hi.size, hi.rank);
        n->bits = hi.bits;
        n->to   = hi.to;
        n->u    = dwextend(n->u, n->kind, dwwidth(n));
    }
}

// What is computed, as an object of C's own type for that.
static DwObj dwresult(DwView *v, Arena *a, DwNum n)
{
    if (n.kind == NUM_POINTER) {
        return dwmade(a, dwpointerto(v->d, n.to), dwextend(n.u, NUM_UINT, 8*dwasz(v->d)));
    } else if (n.kind == NUM_FLOAT) {
        f32  f = (f32)n.f;
        f64  g = (f64)n.f;
        u128 u = 0;
        copybytes(&u, n.size==4 ? (void *)&f : n.size==8 ? (void *)&g : (void *)&n.f, n.size);
        return dwnumber(v, a, n.size==4 ? OWN_FLOAT : n.size==8 ? OWN_DOUBLE : OWN_QUAD, u);
    } else if (n.bits) {
        return dwmade(a, n.to, n.u);
    }
    i32 own = n.rank>2 ? OWN_WIDE : n.rank>1 ? OWN_LONG : n.rank ? OWN_IPTR : OWN_INT;
    return dwnumber(v, a, own+(n.kind==NUM_UINT), n.u);
}

// An array's type, past dim of its dimensions.
static DwDie dwrest(DwView *v, DwDie t, i32 dim)
{
    DwDie r = dwfollow(v->d, &t, DW_AT_type);
    i32   n = dim;
    for (; n<dim+DW_DEEP && dwdim(v, t, n).ok; n++) {}
    for (n--; n >= dim; n--) {
        r = dwarrayof(v->d, r, dwdim(v, t, n).count);
    }
    return r;
}

// Whether C++ computes with an enum of 4 or 8 bytes as with numbers that have
// a sign, though it is kept as one that has none. It does so if no type was
// given for it, and one of its size with a sign has all of its values. A type
// was given if that has another name, or is wider than any value needs. That
// can't be told of an unsigned one whose values all fit an int, unless what
// it has there now doesn't.
static b32 dwenumsigned(DwInfo *d, DwDie t, i64 size, u64 value)
{
    i32   nest  = dwnestat(d, t.off);
    i32   wide  = nest<0 ? 3 : d->nests[nest].wide;
    DwDie of    = dwfollow(d, &t, DW_AT_type);
    b32   given = dwattr(d, &t, DW_AT_enumclass).u || of.tag==DW_TAG_typedef ||
                  (size==4 && find(dwname(d, of), "long")>=0);
    return !given && !(value>>(8*size-1)) && wide==(size==4 ? 0 : 2);
}

// What an object counts as: a number, as C would compute with it, a pointer,
// an array the pointer to its first, and something that but holds one, such
// as an atomic, as that.
static DwNum dwoperand(DwView *v, Arena *a, DwObj *o, Str *why)
{
    DwInfo *d   = v->d;
    i32     asz = dwasz(d);
    DwNum   r   = {};
    DwObj   x   = viewplain(v, a, *o);
    DwDie   t   = dwbare(d, x.type);
    *why = x.why;
    if (why->len) {
        return r;
    } else if (t.tag==DW_TAG_array && x.mem) {
        r.kind = NUM_POINTER;
        r.u    = x.at;
        r.to   = dwrest(v, t, x.dim+1);
    } else if (t.tag == DW_TAG_pointer) {
        r.kind = NUM_POINTER;
        r.u    = dwbits(v, &x, why);
        r.to   = dwfollow(d, &t, DW_AT_type);
    } else if (t.tag == DW_TAG_memberptr) {
        // One to a member is how far on that is, and none is -1: from 1 on
        // here. One to a function has a second word, whose lowest bit says
        // that the first is a virtual one's place.
        b32   func = dwbare(d, dwfollow(d, &t, DW_AT_type)).tag == DW_TAG_functype;
        DwCur c    = {dwload(v, &x, func ? 2*asz : asz, why)};
        u64   u    = dwint(&c, asz);
        r.kind = NUM_POINTER;
        r.u    = func ? u | (dwint(&c, asz) & 1) : dwmask(u+1, asz);
    } else if (t.tag==DW_TAG_enum || t.tag==DW_TAG_base) {
        DwDie is = t;  // the type that an enum's are kept in
        for (i32 i = 0; i<4 && is.tag==DW_TAG_enum; i++) {
            is = dwbare(d, dwfollow(d, &is, DW_AT_type));
        }
        i64 as = is.tag==DW_TAG_base ? dwnum(dwattr(d, &is, DW_AT_encoding), 0) : 0;
        i64 n  = dwbytesof(v, t);
        if (as==DW_ATE_float && (n==4 || n==8 || n==16)) {
            Str s = dwload(v, &x, n, why);
            f32 f = 0;
            f64 g = 0;
            if (s.len == n) {
                copybytes(n==4 ? (void *)&f : n==8 ? (void *)&g : (void *)&r.f, s.data, n);
            }
            r.f    = n==4 ? (f128)f : n==8 ? (f128)g : r.f;
            r.kind = NUM_FLOAT;
            r.size = (i32)n;
        } else if ((as==DW_ATE_signed || as==DW_ATE_unsigned) && n>8 && (!x.bits || x.bits>32)) {
            DwCur c = {x.bits ? Str{} : dwload(v, &x, n, why)};
            r.u    = x.bits ? dwfield(v, &x, why) : dwint(&c, 8);
            r.u   |= (u128)dwint(&c, 8) << 64;
            r.kind = dwissigned(v, t) ? NUM_INT : NUM_UINT;
            r.u    = x.bits ? dwextend(r.u, r.kind, x.bits) : r.u;
            r.size = 16;
            r.rank = 3;
            *why   = !why->len && n>16 ? dwbroad : *why;
        } else {
            b32 sign = dwissigned(v, t);
            b32 bits = x.bits && t.tag==DW_TAG_base;  // C goes by how many it has
            r.u    = as==DW_ATE_boolean ? dwbits(v, &x, why) : dwinteger(v, &x, why);
            n      = bits && x.bits<=32 ? (x.bits<32 ? 1 : 4) : n;
            sign  |= n<4 || as==DW_ATE_boolean;
            sign  |= t.tag==DW_TAG_enum && !v->c && !sign && dwenumsigned(d, t, n>4 ? 8 : 4, (u64)r.u);
            r.kind = sign ? NUM_INT : NUM_UINT;
            r.size = n>4 ? 8 : 4;
            r.u    = dwextend(r.u, r.kind, 8*r.size);
            Str name = n==asz && !bits ? dwname(d, is) : Str{};  // the size alone doesn't tell
            r.rank = find(name, "long")>=0 && find(name, "long long")<0 ? 1 : n>4 ? 2 : 0;
        }
        if (i32 bits = dwbitint(d, t); bits && r.kind!=NUM_FLOAT) {
            r.kind = dwissigned(v, t) ? NUM_INT : NUM_UINT;
            r.bits = bits;
            r.to   = t;
            r.u    = dwextend(r.u, r.kind, bits);
        }
    } else if (t.tag==DW_TAG_unknown && dwname(d, t)=="decltype(nullptr)") {
        r.kind = NUM_POINTER;
    } else if (dwisstruct(t.tag)) {
        *why = viewgone(v, a, &x);  // it might be one, if that were there
    }
    *why = !why->len && !r.kind ? Str("it isn't a number") : *why;
    r.kind = why->len ? 0 : r.kind;
    return r;
}

// The bytes of what is text, in UTF-8: a character array's or pointer's, up
// to a null one, and by its view another's.
static b32 viewtext(DwView *v, Arena *a, DwObj *o, Str *text);

// Whether something holds, by what its rule says of that (bool), or else as
// the number or the pointer that it is.
static b32 dwtrue(DwView *v, Arena *a, DwObj *o, Str *why)
{
    DwObj x = dwreferred(v, *o);
    for (i32 i = 0; i<4 && dwisstruct(dwbare(v->d, x.type).tag); i++) {
        i32 is = viewbool(v, a, &x, why);
        if (is >= 0) {
            return is;
        } else if (!viewthrough(v, a, &x)) {
            break;
        }
        x = dwreferred(v, x);
    }
    DwNum n = dwoperand(v, a, &x, why);
    return n.kind==NUM_FLOAT ? n.f!=0 : n.u!=0;
}

// A base class's part of an object, and how many of those it has. With
// apart, of an object that isn't there: none for one that is virtual, whose
// place only a real one tells.
static i32 dwbaseof(DwView *v, DwObj *o, DwDie base, b32 apart, DwObj *r, i32 deep = 0)
{
    DwInfo        *d = v->d;
    DwDie          t = dwbare(d, o->type);
    Slice<DwField> f = dwfields(d, t);
    i32            n = 0;
    for (iz i = 0; i<f.len && deep<16 && d->work-->0; i++) {
        DwDie e = dwdie(d, t.u, f[i].off);
        if (e.tag!=DW_TAG_inherit || (apart && dwattr(d, &e, DW_AT_virtual).u)) {
            continue;
        }
        DwObj in = dwmember(v, o, &e);
        DwObj is = in;
        b32   it = dwsameclass(d, dwbare(d, in.type), base);
        i32   k  = it ? 1 : dwbaseof(v, &in, base, apart, &is, deep+1);
        if (k && !(n==1 && k==1 && is.mem && r->mem && is.at==r->at)) {  // or it's a shared one
            *r = is;
            n += k;
        }
    }
    return n;
}

// A pointer to an object as one to its base class's part, or the other way
// around: that may be at another place. Others are but called something else.
// No number if only the object could tell, as for a virtual base, and doesn't.
static DwNum dwrepoint(DwView *v, DwNum p, DwDie to)
{
    DwInfo *d    = v->d;
    DwDie   from = dwbare(d, p.to);
    DwDie   is   = dwbare(d, to);
    p.to = to;
    if (p.u && dwisstruct(from.tag) && dwisstruct(is.tag) && !dwsameclass(d, from, is)) {
        DwObj r = {}, o = {from};
        o.mem = 1;
        o.at  = (u64)p.u;
        i32 up = dwbaseof(v, &o, is, 0, &r);
        if (up) {
            p.u    = r.at;
            p.kind = up==1 && !r.why.len ? p.kind : 0;
        } else {
            o     = {is};
            o.mem = 1;
            i32 n = dwbaseof(v, &o, from, 1, &r);
            p.u   -= n==1 ? r.at : 0;
            p.u    = dwextend(p.u, NUM_UINT, 8*dwasz(d));
            p.kind = n>1 ? 0 : p.kind;
            if (!n && dwbaseof(v, &o, from, 0, &r)) {
                o     = {from};
                o.mem = 1;
                o.at  = (u64)p.u;
                o     = dwdynamic(v, o);
                r     = o;
                n     = dwsameclass(d, dwbare(d, o.type), is) ? 1 : dwbaseof(v, &o, is, 0, &r);
                p.u    = r.at;
                p.kind = n==1 && !r.why.len ? p.kind : 0;
            }
        }
    }
    return p;
}

struct DwOp {
    i32 code;
    i32 level;
    i32 len;
};

static DwOp dwop(DwPath *p)
{
    static struct { char const s[3]; u8 code; u8 level; } const all[] = {
        {"||",'O',2}, {"&&",'A',3}, {"==",'e',7}, {"!=",'n',7}, {"<=",'l',8}, {">=",'g',8},
        {"<<",'L',9}, {">>",'R',9}, {"?",'?',1}, {"|",'|',4}, {"^",'^',5}, {"&",'&',6},
        {"<",'<',8}, {">",'>',8}, {"+",'+',10}, {"-",'-',10}, {"*",'*',11}, {"/",'/',11},
        {"%",'%',11},
    };
    u8  c = dwpeek(p);
    u8  d = p->i+1<p->s.len ? p->s[p->i+1] : 0;
    for (i32 i = 0; i < countof(all); i++) {
        if (c==(u8)all[i].s[0] && (!all[i].s[1] || d==(u8)all[i].s[1])) {
            return {all[i].code, all[i].level, all[i].s[1] ? 2 : 1};
        }
    }
    return {};
}

// Whether what is next would change something: = += ++ and the like.
static b32 dwchanges(DwPath *p)
{
    u8  c = dwpeek(p);
    Str s = cuthead(p->s, p->i);
    b32 r = (c=='+' || c=='-') && s.len>1 && s[1]==c;
    s = cuthead(s, startswith(s, "<<") || startswith(s, ">>") ? 2 :
                   s.len && find("+-*/%&|^", takehead(s, 1))>=0);
    b32 op = s.data != p->s.data+p->i;
    return r || (s.len && s[0]=='=' && (op || !(s.len>1 && s[1]=='=')));
}

// An array of bytes that aren't for text, such as a hash: all of it.
static b32 dwblob(DwView *v, DwObj *o, Str *r)
{
    DwDie t    = dwbare(v->d, o->type);
    DwDie of   = dwbare(v->d, dwfollow(v->d, &t, DW_AT_type));
    Str   name = dwname(v->d, of);
    Str   why  = {};
    i64   n    = dwbytesof(v, t, o->dim);
    b32   is   = t.tag==DW_TAG_array && of.tag==DW_TAG_base && dwbytesof(v, of)==1 && n>=0 &&
                 name!="char" && name!="char8_t";
    *r = is ? dwload(v, o, n, &why) : Str{};
    return is && !why.len;
}

template<typename T>
static T dwreal(i32 op, T x, T y)
{
    return op=='+' ? x+y : op=='-' ? x-y : op=='*' ? x*y : x/y;
}

static DwObj dwapply(DwView *v, Arena *a, i32 op, DwObj *x, DwObj *y)
{
    Str whyx = {}, whyy = {};
    b32 same = op=='e' || op=='n';
    b32 test = same || op=='<' || op=='>' || op=='l' || op=='g';
    if (op=='A' || op=='O') {
        b32 l = dwtrue(v, a, x, &whyx);
        if (whyx.len || l==(op=='O')) {
            return whyx.len ? dwnone({}, whyx) : dwtruth(v, a, l);
        }
        l = dwtrue(v, a, y, &whyy);
        return whyy.len ? dwnone({}, whyy) : dwtruth(v, a, l);
    } else if (same) {
        // Arrays are the same by what is in them, and texts of a class's or
        // of the path's own are by that also a pointer's. But C's == is by
        // the place of an array, if the other is a pointer.
        DwObj is[2]    = {dwreferred(v, *x), dwreferred(v, *y)};
        Str   text[2]  = {};
        i32   has[2]   = {};
        b32   own      = 0;
        i32   arrays   = 0;
        for (i32 i = 0; i < 2; i++) {
            u32   tag = dwbare(v->d, is[i].type).tag;
            DwObj in  = dwisstruct(tag) ? viewplain(v, a, is[i]) : is[i];
            own    |= dwisstruct(dwbare(v->d, in.type).tag) || (tag==DW_TAG_array && !is[i].mem);
            arrays += tag == DW_TAG_array;
            has[i]  = dwisstruct(tag) ? viewmay(v, a, &is[i]) : -1;
        }
        if (!is[0].why.len && !is[1].why.len) {
            if (!has[0] || !has[1]) {  // an optional that is empty is the same as another
                return dwtruth(v, a, (has[0]==has[1]) == (op=='e'));
            } else if ((own || arrays==2) && ((dwblob(v, &is[0], &text[0]) && dwblob(v, &is[1], &text[1])) ||
                    (viewtext(v, a, &is[0], &text[0]) && viewtext(v, a, &is[1], &text[1])))) {
                return dwtruth(v, a, (text[0]==text[1]) == (op=='e'));
            }
        }
    }
    DwNum l = dwoperand(v, a, x, &whyx);
    DwNum r = dwoperand(v, a, y, &whyy);
    if (whyx.len || whyy.len) {
        return dwnone({}, whyx.len ? whyx : whyy);
    }
    b32 lp  = l.kind == NUM_POINTER;
    b32 rp  = r.kind == NUM_POINTER;
    b32 any = l.kind==NUM_FLOAT || r.kind==NUM_FLOAT;
    i32 asz = dwasz(v->d);
    if (any && (lp || rp || !(test || op=='+' || op=='-' || op=='*' || op=='/'))) {
        return dwnone({}, "it isn't for fractions");
    } else if ((lp || rp) && test) {
        if (lp && rp) {
            DwNum up = dwrepoint(v, l, r.to);  // both as the one's base, if it's
            r = up.u==l.u ? dwrepoint(v, r, l.to) : r;  // that of the other's
            l = up;
        }
        l = dwconvert(l, NUM_UINT, asz, 0);
        r = dwconvert(r, NUM_UINT, asz, 0);
    } else if (lp || rp) {
        DwNum n    = lp ? l : r;
        u32   to   = dwbare(v->d, n.to).tag;
        i64   each = dwbytesof(v, n.to);
        each = to && to!=DW_TAG_functype ? each : 1;
        if (!(op=='-' && lp) && !(op=='+' && !(lp && rp))) {
            return dwnone({}, "it isn't for pointers");
        } else if (each < 0) {
            return dwnone({}, "the size of what it points to isn't known");
        } else if (!each && lp && rp) {
            return dwnone({}, dwbyzero);
        }
        if (lp && rp) {
            i64 by = dwsigned((u64)(l.u-r.u), asz);
            n   = {NUM_INT, asz, 1};
            n.u = (u128)(i128)(by/each);
        } else {
            u128 by = (lp ? r.u : l.u) * (u128)each;
            n.u = op=='-' ? n.u-by : n.u+by;
        }
        return dwresult(v, a, n);
    } else if (op=='L' || op=='R') {
        if (r.u >= (u128)dwwidth(&l)) {
            return dwnone({}, "it shifts by more bits than there are");
        }
        i32 by = (i32)r.u;
        l.u = op=='L' ? l.u<<by : l.kind==NUM_INT ? (u128)((i128)l.u>>by) : l.u>>by;
        l.u = dwextend(l.u, l.kind, dwwidth(&l));
        return dwresult(v, a, l);
    } else {
        dwbalance(&l, &r);
    }
    b32 less = any ? l.f< r.f : l.kind==NUM_INT ? (i128)l.u< (i128)r.u : l.u< r.u;
    b32 most = any ? l.f<=r.f : l.kind==NUM_INT ? (i128)l.u<=(i128)r.u : l.u<=r.u;
    b32 is   = any ? l.f==r.f : l.u==r.u;
    b32 nan  = any && (l.f!=l.f || r.f!=r.f);
    switch (op) {
    case 'e': return dwtruth(v, a, is);
    case 'n': return dwtruth(v, a, !is);
    case '<': return dwtruth(v, a, less);
    case 'l': return dwtruth(v, a, most);
    case '>': return dwtruth(v, a, !most && !nan);
    case 'g': return dwtruth(v, a, !less && !nan);
    }
    if (any) {
        l.f = l.size>8 ? dwreal(op, l.f, r.f) : (f128)dwreal(op, (f64)l.f, (f64)r.f);
        return dwresult(v, a, l);
    }
    i128 s = (i128)l.u, t = (i128)r.u;
    b32 sign = l.kind == NUM_INT;
    if ((op=='/' || op=='%') && !r.u) {
        return dwnone({}, dwbyzero);
    } else if ((op=='/' || op=='%') && sign && t==-1) {
        if (op=='/' && l.u==dwextend((u128)1<<(dwwidth(&l)-1), NUM_INT, dwwidth(&l))) {
            return dwnone({}, "it is more than its type can have");
        }
        s = op=='/' ? -s : 0;
        t = op=='/' ? 1 : 2;
    }
    switch (op) {
    case '+': l.u += r.u; break;
    case '-': l.u -= r.u; break;
    case '*': l.u *= r.u; break;
    case '/': l.u = sign ? (u128)(s/t) : l.u/r.u; break;
    case '%': l.u = sign ? (u128)(s%t) : l.u%r.u; break;
    case '&': l.u &= r.u; break;
    case '|': l.u |= r.u; break;
    case '^': l.u ^= r.u; break;
    }
    l.u = dwextend(l.u, l.kind, dwwidth(&l));
    return dwresult(v, a, l);
}

// A value as one of another type. With same, as reinterpret_cast has it,
// where a pointer stays what it is.
static DwObj dwcast(DwView *v, Arena *a, DwDie type, DwObj *o, b32 same)
{
    DwDie t   = dwbare(v->d, type);
    DwObj x   = dwreferred(v, *o);
    Str   why = {};
    b32   cls = dwisstruct(dwbare(v->d, x.type).tag);
    i64   as  = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    i64   k   = dwbytesof(v, t);
    if (dwisstruct(t.tag) && dwsameclass(v->d, t, dwbare(v->d, x.type))) {
        return x;
    } else if (cls && as==DW_ATE_boolean) {
        b32 is = dwtrue(v, a, &x, &why);
        return why.len ? dwnone(type, why) : dwmade(a, type, is!=0);
    }
    DwNum n = dwoperand(v, a, &x, &why);
    if (why.len) {
        return dwnone(type, why);
    } else if (as && (k<1 || k>16)) {
        return dwnone(type, k<1 ? dwuncast : dwbroad);
    } else if (as == DW_ATE_float) {
        if (k!=4 && k!=8 && k!=16) {
            return dwnone(type, dwuncast);
        }
        DwObj r = dwresult(v, a, dwconvert(n, NUM_FLOAT, (i32)k, 0));
        r.type = type;
        return r;
    } else if (as == DW_ATE_boolean) {
        return dwmade(a, type, n.kind==NUM_FLOAT ? n.f!=0 : n.u!=0);
    } else if (as && n.kind==NUM_FLOAT) {
        b32  sign = dwissigned(v, t);
        i32  room = dwbitint(v->d, t);
        i32  bits = (room ? room : (i32)(8*k)) - sign;
        f128 top  = (f128)((u128)1<<(bits-1)) * 2;
        f128 low  = sign ? -top : 0;
        b32  fits = n.f<top && (n.f>=low || n.f>low-1);
        return fits ? dwmade(a, type, n.f<0 ? (u128)(i128)n.f : (u128)n.f)
                    : dwnone(type, "it is more than its type can have");
    } else if (as || (t.tag==DW_TAG_enum && n.kind!=NUM_FLOAT)) {
        i32 bits = dwbitint(v->d, t);
        return dwmade(a, type, bits ? dwextend(n.u, dwissigned(v, t) ? NUM_INT : NUM_UINT, bits) : n.u);
    } else if (t.tag==DW_TAG_pointer && n.kind!=NUM_FLOAT) {
        DwDie to = dwfollow(v->d, &t, DW_AT_type);
        n = n.kind==NUM_POINTER && !same ? dwrepoint(v, n, to) : n;
        return n.kind ? dwmade(a, type, n.u) : dwnone(type, dwuncast);
    }
    return dwnone(type, dwuncast);
}

// The same as a cast has it: one to a reference is of what is at the place.
static DwObj dwcastto(DwView *v, Arena *a, DwType *t, DwObj *o, b32 same)
{
    if (!t->ref || o->why.len) {
        return dwcast(v, a, t->type, o, same);
    }
    DwObj x = dwreferred(v, *o);
    if (x.why.len || !x.mem || x.bits) {
        return dwnone(t->type, x.why.len ? x.why : Str("it has no address of its own"));
    }
    DwObj at = dwmade(a, dwpointerto(v->d, x.type), x.at);
    DwObj r  = dwcast(v, a, dwpointerto(v->d, t->type), &at, same);
    return r.why.len ? dwnone(t->type, r.why) : dwderef(v, &r);
}


// Reading them

// What is past a \, by what C has it for. But a \x has no more than two
// digits, as dwquote's do, whatever is next: the paths of keys have those.
static b32 dwescape(Buf *b, Str s, iz *i)
{
    static u8 const from[] = {'a','b','t','n','v','f','r','e','\\','\'','"','?'};
    static u8 const to[]   = { 7,  8,  9,  10, 11, 12, 13, 27,'\\','\'','"','?'};
    u8  c    = *i<s.len ? s[*i] : 0;
    b32 oct  = c>='0' && c<='7';
    b32 uni  = c=='u' || c=='U';
    i32 most = oct ? 3 : c=='x' ? 2 : c=='u' ? 4 : c=='U' ? 8 : 0;
    u32 base = oct ? 8 : 16;
    u32 u    = 0;
    i32 n    = 0;
    for (*i += !oct && *i<s.len; n<most && *i<s.len; n++, ++*i) {
        u8  k = lowercase(s[*i]);
        u32 x = digit(k) ? k-'0' : k>='a' && k<='f' ? (u32)(k-'a'+10) : base;
        if (x >= base) {
            break;
        }
        u = u*base + x;
    }
    if (uni) {
        u8 raw[4];
        b32 ok = n==most && u<0x110000 && !(u>=0xd800 && u<0xe000);
        print(b, ok ? Str{raw, utf8encode(raw, (i32)u)} : Str{});
        return ok;
    } else if (most) {
        putbyte(b, (u8)u);
        return n && u<256;
    }
    for (i32 k = 0; k < countof(from); k++) {
        if (c == from[k]) {
            putbyte(b, to[k]);
            return 1;
        }
    }
    return 0;
}

// Whether a literal is next: ' or ", with L, u, U or u8 before it.
static b32 dwquoted(DwPath *p)
{
    dwpeek(p);
    Str s = cuthead(p->s, p->i);
    s = cuthead(s, startswith(s, "u8") ? 2 : s.len>1 && (s[0]=='L' || s[0]=='u' || s[0]=='U'));
    return s.len && (s[0]=='\'' || s[0]=='"');
}

static DwObj dwliteral(DwView *v, Arena *a, DwPath *p)  // 'c' or "text"
{
    Str mark = dwword(p);
    u8  q    = p->s[p->i++];
    b32 ok   = 1;
    Buf b(a, 16);
    for (; p->i<p->s.len && p->s[p->i]!=q; p->i++) {
        if (p->s[p->i] == '\\') {
            p->i++;
            ok &= dwescape(&b, p->s, &p->i);
            p->i--;
        } else {
            putbyte(&b, p->s[p->i]);
        }
    }
    putbyte(&b, 0);
    Str all = finish(&b);
    Str s   = cuttail(all, 1);
    if (!dwtake(p, q)) {
        return dwwrong(p, "it lacks its closing quote");
    } else if (!ok) {
        return dwwrong(p, "there is no such escape");
    } else if (q == '\'') {
        iz  i   = 0;
        u64 u   = s.len==1 ? s[0] : s.len ? (u64)utf8decode(s, &i) : 0;
        b32 one = s.len==1 && !mark.len;
        i32 own = mark=="u8" ? OWN_UCHAR : mark=="u" ? OWN_USHORT : mark=="U" ? OWN_UINT : OWN_INT;
        if (one) {
            DwObj r = dwmade(a, dwchar(v, a), u);
            Str   no = {};
            return v->c ? dwresult(v, a, dwoperand(v, a, &r, &no)) : r;  // an int, in C
        }
        return s.len==1 || (i && i==s.len) ? dwnumber(v, a, own, u) : dwwrong(p, "it isn't a character");
    }
    DwObj r = {dwarrayof(v->d, dwentry(v->d, v->d->own[OWN_CHAR]), all.len)};
    r.bytes = all;
    return r;
}

// A fraction's digits, those of 0x1.8p-3 or of 2.5e-3, as the nearest that a
// float, a double or a long double has, by its size. More digits than 800
// are but more than none.
static f128 dwfraction(Arena a, Str s, b32 hex, i32 size, b32 *ok)
{
    enum { DIGITS = 800, WORDS = 720 };
    u32 *w    = alloc<u32>(&a, WORDS);  // an integer, its lowest word first,
    iz   n    = 0;                      //   and how many it has
    i64  e    = 0;                      // it is times 10, or 2, to this
    iz   kept = 0;
    b32  any  = 0;
    b32  past = 0;
    b32  rest = 0;                      // it's a little more than that
    iz   i    = 0;
    for (; i<s.len && s[i]!=(hex ? 'p' : 'e'); i++) {
        u8  c = s[i];
        i32 x = digit(c) ? c-'0' : hex && c>='a' && c<='f' ? c-'a'+10 : -1;
        *ok  &= x>=0 || (c=='.' && !past);
        past |= c == '.';
        if (x < 0) {
            continue;
        }
        b32 keep = kept < DIGITS;
        any   = 1;
        kept += keep && (kept || x);
        rest |= !keep && x;
        e    += (!keep - past)*(hex ? 4 : 1);
        u64 more = (u64)x;
        for (iz k = 0; keep && (k<n || more); k++) {
            more += (u64)w[k]*(hex ? 16 : 10);
            w[k]  = (u32)more;
            more >>= 32;
            n     = k<n ? n : k+1;
        }
    }
    b32 has = i < s.len;
    s = cuthead(s, has ? i+1 : i);
    b32 neg = s.len && s[0]=='-';
    s = cuthead(s, s.len && (s[0]=='-' || s[0]=='+'));
    i64 by  = 0;
    *ok &= any && (has ? s.len>0 : !hex);
    for (i = 0; i < s.len; i++) {
        *ok &= digit(s[i]);
        by   = by<100000 ? 10*by + s[i]-'0' : by;
    }
    e += neg ? -by : by;
    i64 high = e + kept*(hex ? 4 : 1);  // about how high it reaches
    if (!*ok || !n || high<(hex ? -16600 : -4980)) {
        return 0;
    } else if (high > (hex ? 16600 : 4980)) {
        return __builtin_inf();
    }

    i64 low = hex ? e : 0;  // now it's to be times 2 to this
    if (!hex && e<0) {
        iz up = (iz)(-e*10/3/32 + 5);  // so that 113 bits are left, and more
        for (iz k = n-1; k >= 0; k--) {
            w[k+up] = w[k];
            w[k]    = 0;
        }
        n  += up;
        low = -32*up;
    }
    for (i64 m = 0; !hex && e; e += e<0 ? m : -m) {
        u32 ten = 1;
        for (m = 0; m<9 && m!=e && m!=-e; m++) {
            ten *= 10;
        }
        u64 more = 0;
        for (iz k = n-1; e<0 && k>=0; k--) {
            more = more<<32 | w[k];
            w[k] = (u32)(more / ten);
            more = more % ten;
        }
        rest |= e<0 && more;
        for (iz k = 0; e>0 && (k<n || more); k++) {
            more += (u64)w[k]*ten;
            w[k]  = (u32)more;
            more >>= 32;
            n     = k<n ? n : k+1;
        }
        for (; !w[n-1]; n--) {}
    }

    i32  most = size==4 ? 24 : size==8 ? 53 : 113;
    i64  last = size==4 ? -149 : size==8 ? -1074 : -16494;  // the lowest bit of any
    i64  len  = 32*n - __builtin_clz(w[n-1]);
    i64  drop = (len+low-most > last ? len+low-most : last) - low;
    u128 u    = 0;
    for (i64 k = len-1; k >= 0; k--) {
        u32 bit = w[k/32]>>(k%32) & 1;
        u     = k>=drop ? u<<1 | bit : u;
        rest |= k<drop-1 && bit;
    }
    b32 half = drop>0 && drop<=len && (w[(drop-1)/32]>>((drop-1)%32) & 1);
    f128 r = (f128)(u + (half && (rest || u&1)));
    low += drop>0 ? drop : 0;
    for (; low >=  64; low -= 64) r *= (f128)((u128)1 << 64);
    for (; low <= -64; low += 64) r /= (f128)((u128)1 << 64);
    return low<0 ? r/(f128)((u128)1 << -low) : r*(f128)((u128)1 << low);
}

// A number: 0x1f, 017, 0b11, 1'000, 12u, 1.5e3f, .5, 0x1.8p3
static DwObj dwnumeral(DwView *v, Arena *a, DwPath *p)
{
    b32 hex  = 0;
    b32 real = 0;
    Buf b(a, 24);
    for (; p->i < p->s.len; p->i++) {
        u8  c    = lowercase(p->s[p->i]);
        u8  last = b.len ? b.data[b.len-1] : 0;
        b32 sign = (c=='+' || c=='-') && last==(hex ? 'p' : 'e');
        if (c=='\'' && b.len && p->i+1<p->s.len && dwnamebyte(p->s[p->i+1])) {
            continue;
        } else if (!sign && c!='.' && !dwnamebyte(c)) {
            break;
        }
        hex  |= c=='x' && b.len==1 && last=='0';
        real |= c=='.' || c==(hex ? 'p' : 'e');
        putbyte(&b, c);
    }
    Str   s = finish(&b);
    DwNum n = {NUM_FLOAT, endswith(s, "f") ? 4 : endswith(s, "l") ? 16 : 8};
    if (real) {
        b32 ok = 1;
        s   = cuttail(s, endswith(s, "f") || endswith(s, "l"));
        n.f = dwfraction(*a, cuthead(s, hex ? 2 : 0), hex, n.size, &ok);
        return ok ? dwresult(v, a, dwconvert(n, NUM_FLOAT, n.size, 0)) : dwwrong(p, "it isn't a number");
    }
    u64 base = hex ? 16 : startswith(s, "0b") ? 2 : s.len>1 && s[0]=='0' && digit(s[1]) ? 8 : 10;
    b32 uns  = 0;
    i32 rank = 0;
    s = cuthead(s, base==16 || base==2 ? 2 : 0);
    for (; s.len && (s[s.len-1]=='u' || s[s.len-1]=='l' || s[s.len-1]=='z'); s = cuttail(s, 1)) {
        uns  |= s[s.len-1] == 'u';
        rank += s[s.len-1] != 'u';
    }
    b32 bad = !s.len || rank>2;
    for (iz i = 0; i < s.len; i++) {
        u8  k = s[i];
        u64 x = digit(k) ? (u64)(k-'0') : k>='a' && k<='f' ? (u64)(k-'a'+10) : base;
        n.u  = n.u*base + x;
        bad |= x>=base || n.u>>64;
    }
    for (; !bad; rank++) {  // the first that has it, a decimal one signed if it can be
        n.rank = rank;
        n.size = rank>1 ? 8 : rank ? dwasz(v->d) : 4;
        u128 most = dwextend(~(u128)0, NUM_UINT, 8*n.size);
        n.kind = !uns && n.u<=most/2 ? NUM_INT : NUM_UINT;
        if (n.u<=most && (n.kind==NUM_INT || uns || base!=10 || rank==2)) {
            return dwresult(v, a, n);
        }
    }
    return dwwrong(p, "it isn't a number");
}

// Whether a class itself has a static member or an enumerator of a name, so
// that no base's of that name is meant.
static b32 dwhides(DwInfo *d, DwDie t, Str name)
{
    i32    nest = dwnestat(d, t.off);
    b32    r    = 0;
    DwKids k    = nest>=0 && d->nests[nest].more ? dwkids(d, &t) : DwKids{0, 0, 0, 1};
    for (DwDie e; !r && (e = dwkid(d, &k)).tag;) {
        if (e.tag==DW_TAG_enum && !dwattr(d, &e, DW_AT_enumclass).u) {
            DwKids in = dwkids(d, &e);
            for (DwDie x; !r && (x = dwkid(d, &in)).tag;) {
                r = dwname(d, x) == name;
            }
        } else if (e.tag==DW_TAG_variable || (e.tag==DW_TAG_member && dwattr(d, &e, DW_AT_declared).u)) {
            r = dwname(d, e) == name;
        }
    }
    return r;
}

// What has a name in an object, as C++ finds it: a class's own hides those of
// its bases, and what one of these has those of the bases that it has itself,
// however near they are to the class by another way.
struct DwHas {
    DwObj of;  // the part that is of the class which has it, no type if none does,
    DwObj is;  // and its member: no type if it's but the class's (dwstatic)
};

static DwHas dwhas(DwView *v, DwObj *o, Str name, i32 deep = 0)
{
    DwInfo        *d = v->d;
    DwDie          t = dwbare(d, o->type);
    Slice<DwField> f = dwfields(d, t);
    DwHas          r = {};
    for (iz i = 0; i<f.len && deep<16 && d->work>=0; i++) {
        DwDie e  = dwdie(d, t.u, f[i].off);
        Str   is = e.tag==DW_TAG_inherit ? Str{} : dwname(d, e);
        if (is.len && is==name) {
            return {*o, dwmember(v, o, &e)};
        } else if (!is.len && e.tag==DW_TAG_member) {
            DwObj in = dwmember(v, o, &e);
            DwHas k  = dwisstruct(dwbare(d, in.type).tag) ? dwhas(v, &in, name, deep+1) : DwHas{};
            if (k.of.type.tag) {
                return {*o, k.is};
            }
        }
    }
    if (dwhides(d, t, name)) {
        return {*o, {}};
    }
    for (iz i = 0; i<f.len && deep<16 && d->work>=0; i++) {
        DwDie e = dwdie(d, t.u, f[i].off);
        if (e.tag != DW_TAG_inherit) {
            continue;
        }
        DwObj in = dwmember(v, o, &e);
        DwDie of = dwbare(d, in.type);
        if (viewruled(v, &in) && dwbasename(d, of)==name) {
            return {in, in};  // it is a row of its own, by that
        }
        DwHas k   = dwisstruct(of.tag) ? dwhas(v, &in, name, deep+1) : DwHas{};
        i32   was = r.of.type.tag && k.of.type.tag ? dwnestat(d, dwbare(d, r.of.type).off) : -1;
        if (!r.of.type.tag || (was>=0 && dwinherits(d, dwbare(d, k.of.type), d->nests[was].full))) {
            r = k;
        }
    }
    return r;
}

static DwObj dwmemberof(DwView *v, DwObj *o, Str name)  // no type if none is
{
    DwInfo *d = v->d;
    DwHas   r = name.len ? dwhas(v, o, name) : DwHas{};
    b32 more = !r.of.type.tag && name.len && dwfields(d, dwbare(d, o->type)).len;
    if (more && fits(&v->tmp, 40<<10)) {
        Arena         was = v->tmp;
        Arena         a   = carve(&v->tmp, 16<<10);
        Slice<DwPart> p   = dwparts(v, &a, o, {}, 8);  // of Rust's enums, the one that it is
        for (iz i = 0; i<p.len && !r.is.type.tag; i++) {
            r.is = p[i].variant && p[i].name==name ? p[i].o : r.is;
        }
        v->tmp = was;
    }
    return r.is;
}

// What a class has of a name that is no part of its objects: a static member
// or an enumerator. No type if there is none.
static DwObj dwstatic(DwView *v, Arena *a, DwDie t, Str name)
{
    DwInfo *d = v->d;
    DwObj   r = {};
    DwObj   o = {t};
    o.why = dwobjectless;
    DwDie  of = dwisstruct(t.tag) && name.len ? dwbare(d, dwhas(v, &o, name).of.type) : DwDie{};
    DwKids k  = dwkids(d, &of);
    for (DwDie e; !r.type.tag && d->work-->0 && (e = dwkid(d, &k)).tag;) {
        if (e.tag==DW_TAG_enum && !dwattr(d, &e, DW_AT_enumclass).u) {
            DwKids in = dwkids(d, &e);
            for (DwDie x; !r.type.tag && (x = dwkid(d, &in)).tag;) {
                r = dwname(d, x)==name ? dwenumerator(v, a, x) : r;
            }
            continue;
        } else if ((e.tag!=DW_TAG_variable && e.tag!=DW_TAG_member) ||
                   dwname(d, e)!=name || !dwattr(d, &e, DW_AT_declared).u) {
            continue;
        }

        // Its value here is but what it begins with, unless it is const
        DwObj was   = dwattr(d, &e, DW_AT_value).form ? dwvariable(v, a, e) : DwObj{};
        b32   fixed = was.type.tag == DW_TAG_const;
        i32   in    = dwnestof(d, (i32)e.off);
        for (iz i = 0; i<d->globals.len && in>=0 && !r.type.tag && !fixed; i++) {
            DwGlobal *g    = &d->globals[i];
            DwDie     is   = g->name==dwhash(name) ? dwdie(d, &d->units[g->unit], g->off) : DwDie{};
            i32       nest = is.tag ? dwnestof(d, (i32)dworigin(d, is).off) : -1;
            r = nest>=0 && d->nests[nest].full==d->nests[in].full ? dwvariable(v, a, is) : r;
            d->work -= !(i & 63);
        }
        r = r.type.tag ? r : was;
    }
    return r;
}

// A variable of a function that has the call's in it, as that of a lambda is:
// a static one, or one whose value is known. The others are elsewhere, if
// they are at all. No type if it has none of that name.
static DwObj dwouter(DwView *v, Arena *a, DwDie of, Str name, i32 deep = 0)
{
    static u64 const want[] = {DW_AT_location, DW_AT_value};
    DwInfo *d    = v->d;
    DwObj   r    = {};
    DwDie   is   = {};
    i64     most = -1;
    DwKids  k    = dwkids(d, &of);
    for (DwDie e; (e = dwkid(d, &k)).tag;) {
        b32 var = (e.tag==DW_TAG_variable || e.tag==DW_TAG_param) && dwname(d, e)==name;
        i64 at  = var ? dwdeclline(v, e) : -1;
        is   = at>most ? e  : is;
        most = at>most ? at : most;
    }
    if (is.tag) {
        DwVal at[2] = {};
        dwattrs(d, &is, want, at, 2);
        b32 fixed = at[1].form || (at[0].s.len && (at[0].s[0]==0x03 || at[0].s[0]==0xa1));
        r = dwvariable(v, a, is);
        return fixed ? r : dwnone(r.type, "it is the outer function's, and not captured");
    }
    k = dwkids(d, &of);
    for (DwDie e; !r.type.tag && deep<DW_DEEP && (e = dwkid(d, &k)).tag;) {
        r = e.tag==DW_TAG_block ? dwouter(v, a, e, name, deep+1) : r;
    }
    return r;
}

// Where a function is in the table, as a pointer to it has that: no type if
// there is no such function.
static DwObj dwfunction(DwView *v, Arena *a, Str name)
{
    DwInfo *d = v->d;
    i32     f = -1;
    for (iz i = 0; i<d->calls.len && f<0 && d->work>DW_LOOK/2; i++) {
        f = d->calls[i].up<0 && dwname(d, dwcalldie(d, (i32)i))==name ? (i32)i : f;
    }
    i32 none = 0;  // in a row: past its end, and here and there in it
    for (u64 i = 1; f>=0 && v->placer && none<64 && d->work-->0; i++) {
        iz  at = v->placer(v->ctx, i);
        i32 k  = at<0 ? -1 : dwcallat(d, at);
        for (; k>=0 && d->calls[k].up>=0; k = d->calls[k].up) {}
        if (k == f) {
            return dwnumber(v, a, OWN_VOIDPTR, i);
        }
        none = at<0 ? none+1 : 0;
    }
    return f<0 ? DwObj{} : dwnone(dwentry(d, d->own[OWN_VOIDPTR]), dwunpointed);
}

// The objects whose members have names here: the one that the call's method
// is of, or a lambda's, and then that of the method that this is in. Each has
// its class for a type, also if it can't be had.
static i32 dwobjects(DwView *v, Arena *a, DwObj *r)  // how many, of 2
{
    DwInfo *d = v->d;
    DwObj   x = {};
    i32     n = 0;
    for (iz i = v->vars.len-1; i>=0 && !x.type.tag; i--) {
        x = v->vars[i].name=="this" ? dwvariable(v, a, v->vars[i].e) : x;
    }
    while (x.type.tag && n<2) {
        DwDie t   = dwbare(d, x.type);
        b32   to  = dwispointer(t.tag);  // else it has all of it, as by [*this]
        DwDie cls = to ? dwfollow(d, &t, DW_AT_type) : t;
        r[n]      = to ? dwderef(v, &x) : x;
        r[n].type = cls;
        cls       = dwbare(d, cls);
        x = dwisstruct(cls.tag) && !dwname(d, cls).len ? dwmemberof(v, &r[n], "this") : DwObj{};
        n++;
    }
    return n;
}

// What a class has of a name, as its own methods have it: a member of the
// object that is of the class, or has it for a base, or else what is of the
// class itself. No type if it has none.
static DwObj dwinclass(DwView *v, Arena *a, DwDie cls, Str name, DwObj *of, i32 objects)
{
    DwObj at = {cls};
    at.why = dwobjectless;
    b32 has = 0;
    for (i32 i = 0; i<objects && !has; i++) {
        DwObj r = of[i];
        has = dwsameclass(v->d, dwbare(v->d, r.type), cls) || dwbaseof(v, &of[i], cls, 0, &r)==1;
        at  = has ? r : at;
    }
    DwObj r = dwmemberof(v, &at, name);
    if (r.type.tag) {
        r.why     = at.why.len ? at.why : r.why;
        v->local |= has;
    }
    return r.type.tag ? r : dwstatic(v, a, cls, name);
}

// What a name alone is of: a variable of the call's, the nth of it from the
// innermost out, or else what C++ has it be, which looks through the scopes
// that the call is in from the inside out.
static DwObj dwnamed(DwView *v, Arena *a, Str name, i32 nth)
{
    DwInfo *d       = v->d;
    b32     self    = name == "this";
    DwObj   of[2]   = {};
    i32     objects = self ? dwobjects(v, a, of) : 0;
    b32     outer   = objects > 1;  // in a lambda, this is its method's, and hides its own
    i32     n       = nth - outer;
    for (iz i = v->vars.len-1; i>=0 && n>0; i--) {
        if (v->vars[i].name==name && !--n) {
            v->local = 1;
            return dwvariable(v, a, v->vars[i].e);
        }
    }
    if (nth > 1) {
        return dwbad(a, "there is no ", name, " here");
    } else if (outer) {
        DwDie to = dwpointerto(d, of[1].type);
        v->local = 1;
        return of[1].why.len ? dwnone(to, of[1].why) :
               of[1].mem     ? dwmade(a, to, of[1].at) : dwnone(to, "it isn't in memory");
    }
    objects = self ? objects : dwobjects(v, a, of);
    DwFound e = dwtypenamed(v, a, name, NAMED_VALUE);
    for (iz i = 0; i<v->scopes.len && !(e.ok && e.seen>dwnear(v, i)); i++) {
        DwDie t = dwscopedie(d, v->scopes[i]);
        DwObj r = i && v->scopes[i].func ? dwouter(v, a, t, name) :
                  dwisstruct(t.tag)      ? dwinclass(v, a, t, name, of, objects) : DwObj{};
        if (r.type.tag) {
            return r;
        }
    }
    DwFound g = dwglobalof(v, name);
    if (e.ok && !(g.ok && g.seen>=e.seen)) {
        return dwvalued(v, a, &e);
    }
    DwObj r = dwglobal(v, a, name);
    DwObj f = r.type.tag || g.ok || d->work<0 ? DwObj{} : dwfunction(v, a, name);
    return f.type.tag ? f : r;
}

// What a::b is, if it is no global: a member of the object here, a class's
// own constant, or an enumerator, also by another name of the class or the
// enum, or by that of a class that has it from its base. No type if it is
// none, but maybe a reason.
static DwObj dwwithscope(DwView *v, Arena *a, Str whole, DwObj *self)
{
    iz      cut  = dwscopelen(whole);
    Str     name = cuthead(whole, cut);
    DwFound in   = cut>2 ? dwtypenamed(v, a, cuttail(takehead(whole, cut), 2), NAMED_TYPE) : DwFound{};
    DwDie   cls  = in.ok && !in.many ? dwbare(v->d, in.e) : DwDie{};
    if (dwisstruct(cls.tag)) {
        DwObj of[2]   = {self ? *self : DwObj{}};
        i32   objects = self ? 1 : dwobjects(v, a, of);
        DwObj r       = dwinclass(v, a, cls, name, of, objects);
        if (r.type.tag) {
            return r;
        }
    }
    DwFound e = dwtypenamed(v, a, whole, NAMED_VALUE);
    DwKids  k = cls.tag==DW_TAG_enum && !e.ok ? dwkids(v->d, &cls) : DwKids{0, 0, 0, 1};
    for (DwDie x; !e.ok && (x = dwkid(v->d, &k)).tag;) {
        e.ok = dwname(v->d, x) == name;
        e.e  = x;
    }
    return e.ok ? dwvalued(v, a, &e) : DwObj{};
}

static DwObj dwnamedby(DwView *v, Arena *a, DwPath *p)  // what a name is of
{
    dwpeek(p);
    iz  beg  = p->i;
    Str name = dwscoped(p);
    if (!name.len || digit(name[0]) || name[name.len-1]==':') {
        return dwwrong(p, p->self ? Str("it isn't a member") : Str("it isn't a variable"));
    }
    i32 nth = 1;
    if (!p->self && p->i<p->s.len && p->s[p->i]=='#') {  // one that others hide (dwnth)
        p->i++;
        Int k = parseint(dwword(p));
        nth = k.ok && k.val>0 && k.val<=DW_VARS ? (i32)k.val : (i32)DW_VARS;
    }
    DwObj r = {};
    if (p->self && !dwscopelen(name)) {
        ViewClause *let = p->rule ? viewlet(v, p->rule, name) : 0;
        if (let) {
            DwPath q = *p;
            q.self = p->of;
            q.rule = viewbefore(v, a, p->rule, let);
            return viewexpr(v, a, q, viewlets(let));
        } else if (name == "this") {
            return p->self->mem ? dwmade(a, dwpointerto(v->d, p->self->type), p->self->at)
                                : dwnone({}, "it isn't in memory");
        }
        r = dwmemberof(v, p->self, name);
        r = r.type.tag ? r : dwstatic(v, a, dwbare(v->d, p->self->type), name);
        if (!r.type.tag) {
            Slice<DwScope> was = dwruled(v, a, p);
            DwFound        e   = dwtypenamed(v, a, name, NAMED_VALUE);
            r         = e.ok ? dwvalued(v, a, &e) : dwbad(a, "it has no ", name, {});
            v->scopes = was;
        }
    } else {
        Slice<DwScope> was = dwruled(v, a, p);
        name = find(name, "<")<0 ? name : dwspelled(v, a, name);
        if (!dwscopelen(name)) {
            r = dwnamed(v, a, name, nth);
        } else if (r = dwglobal(v, a, name), !r.type.tag || r.why.len) {
            DwObj is = dwwithscope(v, a, name, p->self);
            r = is.type.tag || (is.why.len && !r.type.tag) ? is : r;
        }
        v->scopes = was;
    }
    if (!r.type.tag && r.why.len && v->d->work>=0) {
        r = name=="true" || name=="false"   ? dwnumber(v, a, OWN_BOOL, name=="true") :
            name=="nullptr" || name=="NULL" ? dwnumber(v, a, OWN_VOIDPTR, 0) : r;
        p->bad |= !r.type.tag;
    } else if (!r.type.tag && beg==0 && p->i==p->s.len && v->d->work<0) {
        r.why = dwspent;
    }
    return r;
}

// The part of an object that is its base class of a name, or all of it if
// that is its own. No type if none is.
static DwObj dwasbase(DwView *v, DwObj *o, Str name, i32 deep = 0)
{
    DwInfo        *d = v->d;
    DwDie          t = dwbare(d, o->type);
    Slice<DwField> f = dwfields(d, t);
    DwObj          r = dwisstruct(t.tag) && dwbasename(d, t)==name ? *o : DwObj{};
    for (iz i = 0; i<f.len && deep<16 && !r.type.tag && d->work-->0; i++) {
        DwDie e = dwdie(d, t.u, f[i].off);
        if (e.tag == DW_TAG_inherit) {
            DwObj in = dwmember(v, o, &e);
            r = dwasbase(v, &in, name, deep+1);
        }
    }
    return r;
}

// What isn't there as what would be in it, or what it would point to: that
// has a type all the same, and so a size.
static DwObj dwabsent(DwView *v, DwObj o)
{
    DwDie t = dwbare(v->d, dwreferent(v->d, o.type));
    return dwnone(t.tag==DW_TAG_array  ? dwrest(v, t, o.dim+1) :
                  dwispointer(t.tag)   ? dwfollow(v->d, &t, DW_AT_type) : DwDie{}, o.why);
}

static DwObj dwpostfix(DwView *v, Arena *a, DwPath *p, DwObj o)
{
    for (;;) {
        u8  c     = dwpeek(p);
        b32 arrow = c=='-' && p->i+1<p->s.len && p->s[p->i+1]=='>';
        if (c=='.' || arrow) {
            p->i += arrow + 1;
            Str name = dwword(p);
            if (!name.len) {
                return dwwrong(p, o.why.len ? o.why : Str("it isn't a member"));
            } else if (dwtake(p, '(')) {
                b32 bare = dwtake(p, ')');
                p->bad |= !bare;
                o = o.why.len ? o : bare ? viewcall(v, a, o, name, arrow)
                                         : dwbad(a, {}, name, "() can't be called");
                continue;
            }
            for (; startswith(cuthead(p->s, p->i), "::"); name = dwword(p)) {  // a base's: x.A::y
                DwObj in = viewplain(v, a, o);
                in = dwbare(v->d, in.type).tag==DW_TAG_pointer ? dwderef(v, &in) : in;
                in = dwasbase(v, &in, name);
                o  = in.type.tag || o.why.len ? in : dwbad(a, "it has no ", name, {});
                p->i += 2;
            }
            for (i32 i = 0; i < 8; i++) {
                o = dwreferred(v, o);
                DwDie t   = dwbare(v->d, o.type);
                b32   cls = dwisstruct(t.tag);
                DwObj m   = cls ? dwmemberof(v, &o, name) : DwObj{};
                DwObj own = cls && !m.type.tag ? dwstatic(v, a, t, name) : DwObj{};
                if (own.type.tag) {
                    o = own;  // whether the object is there or not
                    break;
                } else if (o.why.len && t.tag==DW_TAG_pointer) {
                    o = dwabsent(v, o);
                    continue;
                } else if (o.why.len) {
                    m.why = m.type.tag && !m.why.len ? o.why : m.why;
                    o     = m.type.tag ? m : dwnone({}, o.why);
                    break;
                } else if (cls && !m.type.tag) {
                    DwObj is = dwdynamic(v, o);
                    m = is.type.off!=o.type.off ? dwmemberof(v, &is, name) : m;
                }
                if (m.type.tag) {
                    o = m;
                    break;
                } else if (!dwisstruct(t.tag) && viewthrough(v, a, &o)) {
                    continue;  // a handle's
                } else if (t.tag == DW_TAG_pointer) {
                    o = dwderef(v, &o);
                } else if (arrow && t.tag==DW_TAG_array) {
                    o = dwelement(v, &o, 0);
                } else if (!dwisstruct(t.tag)) {
                    o = dwnone({}, "it has no members");
                } else if (t.tag==DW_TAG_class && !dwname(v->d, t).len &&
                           (m = dwmemberof(v, &o, "this")).type.tag) {
                    o = m;  // in a lambda, the method's
                } else if (!viewthrough(v, a, &o)) {  // a smart pointer's
                    o = dwdeclared(v->d, &t)          ? dwnone({}, dwforeign) :
                        arrow && !viewmay(v, a, &o) ? dwnone({}, dwempty)   : dwbad(a, "it has no ", name, {});
                }
            }
        } else if (c == '[') {
            p->i++;
            b32   nth = dwtake(p, '#');  // of the items, whatever their keys
            DwObj i   = nth ? dwnumeral(v, a, p) : dwexpr(v, a, p);
            if (!dwtake(p, ']')) {
                p->bad = 1;
                return o.why.len ? o : dwnone({}, i.why.len ? i.why : Str("it lacks a ]"));
            } else if (o.why.len) {
                o = dwabsent(v, o);
                continue;
            }
            Str   why = {};
            b32   is  = 0;
            DwNum n   = dwoperand(v, a, &i, &why);
            o = dwreferred(v, o);
            if ((nth || dwbare(v->d, i.type).tag==DW_TAG_array) &&
                    dwbare(v->d, o.type).tag==DW_TAG_pointer) {
                o = dwderef(v, &o);  // no place in an array, so in what it is to
            }
            DwObj e = viewitem(v, a, &o, (i64)n.u, nth ? 0 : &i, &is);
            if (is) {
                o = e;
                continue;
            } else if (why.len || n.kind==NUM_FLOAT) {
                o = dwnone({}, why.len ? why : Str("its index isn't a whole number"));
                continue;
            }
            DwSlice s = dwslice(v, *a, &o);
            i64     k = (i64)n.u;
            if (s.ok && (k<0 || k>=s.len)) {
                o = dwnone({}, "it is past the end");
                continue;
            }
            o = s.ok ? s.data : o;
            o = dwelement(v, &o, k);
        } else if (c == '(') {
            p->i   = p->s.len;
            p->bad = 1;
            b32 is = !o.why.len || o.why.data==dwunpointed.data;
            return is ? dwnone({}, dwuncalled) : o;  // (T)(x) of no T that is known
        } else {
            return o;
        }
    }
}

// Whether the name at a place in a path is a variable's, a member's or an
// enumerator's, and so not that of a type which has the same. If it is but
// a function's, the type is meant: that's for the struct before it to say.
static b32 dwtaken(DwView *v, Arena *a, DwPath p, iz at)
{
    p.i = at;
    DwDie t = dwnamedby(v, a, &p).type;
    return t.tag && t.off!=v->d->own[OWN_VOIDPTR];
}

// The rest of a cast that is written as a call: its value, and a ).
static DwObj dwcalled(DwView *v, Arena *a, DwPath *p, DwType t, b32 same)
{
    DwObj x = dwexpr(v, a, p);
    return !dwtake(p, ')') ? dwwrong(p, x.why.len ? x.why : Str("it lacks a )"))
                           : dwcastto(v, a, &t, &x, same);
}

static DwObj dwsizeof(DwView *v, Arena *a, DwPath *p)
{
    DwType t  = {};
    DwObj  x  = {};
    iz     at = p->i;
    if (dwtake(p, '(')) {
        iz in = p->i;
        t    = dwtyped(v, a, p);
        t.ok = t.ok && !t.value && dwtake(p, ')') && !(t.plain && dwtaken(v, a, *p, in));
        p->i = t.ok ? p->i : at;
    }
    if (t.ok) {
        x.type = t.type;
    } else {
        x = dwreferred(v, dwexpr(v, a, p, 12));
    }
    x.type = dwreferent(v->d, x.type);  // as it may be one, if what that is to isn't there
    i64 n = t.ok && !dwbare(v->d, x.type).tag ? 1 : dwbytesof(v, x.type, x.dim);  // void's is 1
    return n<0 ? dwnone({}, x.why.len && !x.type.tag ? (t.why.len ? t.why : x.why) : Str("its size isn't known"))
               : dwnumber(v, a, OWN_UPTR, (u64)n);
}

// What has a word of its own, and what is in < > and ( ) for it: none if
// nothing of that kind is next, with p where it was.
static DwObj dwspecial(DwView *v, Arena *a, DwPath *p, b32 *is)
{
    *is = 1;
    if (dwkeyword(p, "sizeof")) {
        return dwsizeof(v, a, p);
    } else if (dwcalls(p, '(', "alignof")) {
        DwType t = dwtyped(v, a, p);
        i64    n = t.ok && !t.value ? dwalignof(v, t.type) : 0;
        b32 end = dwtake(p, ')');
        p->bad |= !end;
        return end && n>0 ? dwnumber(v, a, OWN_UPTR, (u64)n)
                          : dwnone({}, t.why.len ? t.why : Str("its alignment isn't known"));
    } else if (dwcalls(p, '(', "is")) {
        DwType t    = dwtyped(v, a, p);
        b32    ok   = t.ok && dwtake(p, ',');
        Str    rest = cuthead(p->s, p->i);
        Str    want = viewcut(&rest, ")");
        p->i = p->s.len - rest.len;
        return ok ? dwtruth(v, a, viewmatch(v->d, want, dwname(v->d, dwbare(v->d, t.type))))
                  : dwwrong(p, t.why.len ? t.why : Str("it is to be: is(type, name)"));
    }
    b32 same = dwcalls(p, '<', "reinterpret_cast");
    if (same || dwcalls(p, '<', "static_cast") || dwcalls(p, '<', "const_cast")) {
        DwType t = dwtyped(v, a, p);
        return t.ok && !t.value && dwtake(p, '>') && dwtake(p, '(') ? dwcalled(v, a, p, t, same) :
               dwwrong(p, t.ok ? dwuncast : t.why.len ? t.why : Str("there is no such type here"));
    }
    *is = 0;
    return {};
}

static DwObj dwunary(DwView *v, Arena *a, DwPath *p)
{
    u8 c = dwpeek(p);
    u8 d = p->i+1<p->s.len ? p->s[p->i+1] : 0;
    if ((c=='+' || c=='-') && d==c) {
        p->i = p->s.len;
        return dwwrong(p, dwunchanged);
    } else if (c=='*' || c=='&' || c=='-' || c=='!' || c=='~' || c=='+') {
        iz at = ++p->i;
        if (c=='*' && p->self && dwword(p)=="this") {  // wherever it is
            DwObj r = *p->self;
            r.raw = 1;
            return r;
        }
        p->i = at;
        DwObj o   = dwexpr(v, a, p, 12);
        Str   why = o.why;
        if (c=='&' && o.mem && (why.data==dwpast.data || why.data==dwnull.data)) {
            why = o.why = {};  // C has that of the one past the last, too
        }
        if (why.len) {
            DwDie t = dwreferent(v->d, o.type);
            return c=='*' ? dwabsent(v, o) : dwnone(c=='&' && t.tag ? dwpointerto(v->d, t) : DwDie{}, why);
        } else if (c == '*') {
            DwObj r   = dwreferred(v, o);
            i32   may = viewmay(v, a, &r);
            if (!may) {
                return dwnone({}, dwempty);
            } else if (viewthrough(v, a, &r)) {
                r = dwreferred(v, r);
                DwObj in = r;
                if (may>0 || dwbare(v->d, r.type).tag!=DW_TAG_pointer || viewthrough(v, a, &in)) {
                    return r;
                }
            }
            DwDie t  = dwbare(v->d, r.type);
            DwDie to = dwbare(v->d, dwfollow(v->d, &t, DW_AT_type));
            return t.tag==DW_TAG_array ? dwelement(v, &r, 0) :
                   to.tag==DW_TAG_functype && t.tag==DW_TAG_pointer ? r : dwderef(v, &r);
        } else if (c == '&') {
            o = dwreferred(v, o);
            DwDie t = o.dim ? dwrest(v, dwbare(v->d, o.type), o.dim) : o.type;
            return !o.mem || o.bits || !t.tag ? dwnone({}, "it has no address of its own")
                                              : dwmade(a, dwpointerto(v->d, t), o.at);
        } else if (c == '!') {
            b32 is = dwtrue(v, a, &o, &why);
            return why.len ? dwnone({}, why) : dwtruth(v, a, !is);
        }
        DwNum n = dwoperand(v, a, &o, &why);
        if (why.len) {
            return dwnone({}, why);
        } else if (n.kind==NUM_POINTER && c!='+') {
            return dwnone({}, "it isn't for pointers");
        } else if (n.kind==NUM_FLOAT && c=='~') {
            return dwnone({}, "it isn't for fractions");
        }
        n.f = c=='-' ? -n.f : n.f;
        n.u = c=='-' ? 0-n.u : c=='~' ? ~n.u : n.u;
        b32 whole = n.kind==NUM_INT || n.kind==NUM_UINT;
        n.u = whole ? dwextend(n.u, n.kind, dwwidth(&n)) : n.u;
        return dwresult(v, a, n);
    }
    DwObj o  = {};
    b32   is = 0;
    if (c == '(') {
        iz     at  = ++p->i;
        DwType t   = dwtyped(v, a, p);
        b32    any = t.ok && !t.value;
        if (any && dwtake(p, ')')) {
            u8  n    = dwpeek(p);
            u8  m    = p->i+1<p->s.len ? p->s[p->i+1] : 0;
            b32 sure = dwnamebyte(n) || n=='(' || n=='$' || n=='\'' || n=='"' ||
                        (n==':' && m==':') || (n=='.' && digit(m));
            b32 may  = n=='*' || n=='!' || n=='~' || n=='+' || (n=='-' && m!='>') || (n=='&' && m!='&');
            may  = may && !(n=='!' && m=='=');
            if (sure || (may && !(t.plain && dwtaken(v, a, *p, at)))) {
                DwObj x = dwexpr(v, a, p, 12);
                return dwcastto(v, a, &t, &x, 0);
            }
        } else if (any && startswith(cuthead(p->s, p->i), "(*")) {
            t.why = dwuncast;  // a function's pointer
        }
        p->i = at;
        o = dwexpr(v, a, p);
        if (dwpeek(p) == ',') {
            viewformat(v, a, p, &o);
        }
        o.why = o.why.len && !o.type.tag && t.why.len ? t.why : o.why;
        if (!dwtake(p, ')')) {
            p->bad = 1;
            return o.why.len ? o : dwnone({}, "it lacks a )");
        }
    } else if (dwquoted(p)) {
        o = dwliteral(v, a, p);
    } else if (digit(c) || (c=='.' && digit(d))) {
        o = dwnumeral(v, a, p);
    } else if (dwholder(p)) {
        u8 kind = p->s[p->i+1];
        if (kind == 'i') {
            p->i += 2;
            o = dwnumber(v, a, OWN_LONG, (u64)p->index);
        } else if (kind == '#') {
            p->i += 2;
            DwArg none = {};
            o = dwnumber(v, a, OWN_LONG, (u64)dwargs(v, a, dwbare(v->d, p->of->type), -1, &none));
        } else {
            DwType t = dwtyped(v, a, p);
            o = t.ok && t.value ? t.is : dwnone({}, "it isn't a value");
            p->i = t.ok ? p->i : p->s.len;
        }
    } else if (o = dwspecial(v, a, p, &is), !is) {
        DwPath q = *p;
        o = dwnamedby(v, a, p);
        if (!o.type.tag && dwpeek(p)!=':') {  // int(x), or a function's name
            iz     end = p->i;
            DwType t   = dwtyped(v, a, &q);
            if (t.ok && !t.value && dwtake(&q, '(')) {
                o      = dwcalled(v, a, &q, t, 0);
                p->i   = q.i;
                p->bad = q.bad;
            } else {
                p->i  = end;
                o.why = dwpeek(p)=='(' ? dwuncalled : t.why.len ? t.why : o.why;
            }
        }
    }
    return dwpostfix(v, a, p, o);
}

// What ?: comes to, by the other that it might have been: of two kinds of
// numbers it is of the one that C computes with, and 0 may be a pointer.
static DwObj dweither(DwView *v, Arena *a, DwObj *is, DwObj *other)
{
    Str   why[2] = {};
    DwObj x      = dwreferred(v, *is);
    DwObj y      = dwreferred(v, *other);
    DwDie s      = dwbare(v->d, x.type);
    DwDie t      = dwbare(v->d, y.type);
    b32   same   = !x.bits && !y.bits &&
                   (s.off==t.off || (s.tag==t.tag && dwname(v->d, s)==dwname(v->d, t)));
    b32   number = !same && !dwisstruct(s.tag) && !dwisstruct(t.tag);
    DwNum m      = number ? dwoperand(v, a, &x, &why[0]) : DwNum{};
    DwNum n      = number ? dwoperand(v, a, &y, &why[1]) : DwNum{};
    if (!m.kind || !n.kind || (m.kind==NUM_POINTER && s.tag!=DW_TAG_array)) {
        return *is;
    } else if (m.kind == NUM_POINTER) {
        return dwresult(v, a, m);  // to an array's first
    } else if (n.kind == NUM_POINTER) {
        n.u = m.u;
        return m.kind==NUM_FLOAT ? *is : dwresult(v, a, n);
    }
    dwbalance(&m, &n);
    return dwresult(v, a, m);
}

static DwObj dwexpr(DwView *v, Arena *a, DwPath *p, i32 level)
{
    if (v->deep>=DW_DEEP || !fits(a, 24<<10) || v->d->work<0) {
        return dwnone({}, v->d->work<0 ? dwspent : v->deep>=DW_DEEP ? dwtoodeep : Str("it is too long"));
    }
    v->deep++;
    DwObj x = dwunary(v, a, p);
    for (DwOp op; level < 12;) {
        if (dwchanges(p)) {
            p->i = p->s.len;
            x    = dwwrong(p, dwunchanged);
            break;
        }
        op = dwop(p);
        if (!op.code || op.level<level) {
            break;
        }
        p->i += op.len;
        if (op.code == '?') {
            Str   why = {};
            b32   is  = dwtrue(v, a, &x, &why);
            DwObj y   = dwexpr(v, a, p, 1);
            if (!dwtake(p, ':')) {
                x = dwwrong(p, p->bad && y.why.len ? y.why : Str("it lacks a :"));
                break;
            }
            DwObj z = dwexpr(v, a, p, 1);
            why = why.len || !p->bad ? why : y.why.len ? y.why : z.why;  // also of what isn't taken
            x   = why.len ? dwnone({}, why) : dweither(v, a, is ? &y : &z, is ? &z : &y);
        } else {
            b32   was = p->bad;
            DwObj y   = dwexpr(v, a, p, op.level+1);
            b32   bad = p->bad && !was && y.why.len;
            x = bad ? dwnone({}, y.why) : dwapply(v, a, op.code, &x, &y);
        }
    }
    v->deep--;
    return x;
}

// What an expression, the user's or a row's path, comes to.
static DwObj dwfind(DwView *v, Arena *a, Str path)
{
    DwPath p = {};
    p.s = path;
    DwObj r = dwexpr(v, a, &p);
    if (dwpeek(&p) == ',') {
        viewformat(v, a, &p, &r);
    }
    b32 rest = dwpeek(&p) != 0;
    return v->d->work<0       ? dwnone({}, r.why.data==dwfar.data ? dwfar : dwspent) :
           !r.why.len && rest ? dwnone({}, "there is more after it than it can have") : r;
}
