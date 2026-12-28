// Expressions: what a watch, a condition, or a view's rule comes to
//
// C's and C++'s, of what a stopped call holds: members, elements, casts,
// comparisons, arithmetic with the widths and signs that the program's has.
// Nothing is called and nothing is changed. Text compares by its bytes
// (name == "main"). What has a view tells its size(), empty(), front(),
// back(), get() and value().
//
//     expr = expr OP expr | expr ? expr : expr | (* & - + ! ~) expr
//          | (type) expr | type(expr) | static_cast<type>(expr) | sizeof(type)
//          | sizeof expr | (expr) | (expr,format) | expr.name | expr->name
//          | expr[expr] | expr[#n] | name | name#n | a::b
//          | 12 | 0x1f | 017 | 1.5f | 'c' | "text" | true | false | nullptr
//     type = (name | typeof(expr) | funcof(expr) | classof(expr)) {<n>} {*}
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
static DwObj viewplain(DwView *v, Arena *a, DwObj o);
static i32   viewbool(DwView *v, Arena *a, DwObj *o, Str *why);
static ViewClause *viewlet(DwView *v, ViewRule *r, Str name);
static Str   viewlets(ViewClause *c);  // to what
static DwObj viewitem(DwView *v, Arena *a, DwObj *o, i64 i, DwObj *key, b32 *is);
static DwObj viewcall(DwView *v, Arena *a, DwObj o, Str name, b32 arrow);
static Str   dwfar       = "there are more items than it looks through";
static Str   dwtoodeep   = "it is nested too deep";
static Str   dwuncalled  = "nothing is called here";
static Str   dwunchanged = "nothing is changed here";
static Str   dwseveral   = "there are several of that name: say which, as in a::name";
static void  viewformat(DwView *v, Arena *a, DwPath *p, DwObj *o);
static b32   viewmatch(DwInfo *d, Str p, Str s);
static Str   viewcut(Str *s, Str sep);
static ViewRule *viewbefore(DwView *v, Arena *a, ViewRule *r, ViewClause *c);

// A value of a type, of its lowest bytes.
static DwObj dwmade(Arena *a, DwDie type, u64 u)
{
    DwObj r = {type};
    r.bytes = {alloc<u8>(a, 8), 8};
    for (i32 i = 0; i < 8; i++) {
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

static DwObj dwnumber(DwView *v, Arena *a, i32 own, u64 u)
{
    return dwmade(a, dwentry(v->d, v->d->own[own]), u);
}

// A type's template argument, those of a pack one by one: a type, or if it
// is a value, that. Those of a function are had by its declaration.
struct DwArg {
    b32   ok;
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
                static u64 const want[] = {DW_AT_type, DW_AT_value};
                DwVal at[2] = {};
                dwattrs(v->d, &e, want, at, 2);
                DwDie of = dwref(v->d, e.u, at[0]);
                r->ok = 1;
                if (e.tag == DW_TAG_valuearg) {
                    r->value = dwmade(a, of, at[1].u);
                } else {
                    r->type = of;
                }
            }
        } else if (count) {
            break;  // Clang has them first, before much else
        }
    }
    return count;
}

static iz dwscopelen(Str whole)  // up to the name itself
{
    iz  cut = whole.len;
    i32 in  = 0;  // <> that it is in
    for (; cut && (in || whole[cut-1]!=':'); cut--) {
        in += whole[cut-1]=='>' ? 1 : whole[cut-1]=='<' ? -1 : 0;
    }
    return cut;
}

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

// A type, or if so asked, an enumerator, by its name or that and what it is
// in, as the function would have it: its own, or else what goes for globals
// (dwglobalof) goes for these. Each unit has its own of those that they share.
static DwFound dwtypenamed(DwView *v, Str whole, u32 tag)
{
    DwInfo *d    = v->d;
    iz      cut  = dwscopelen(whole);
    Str     in   = takehead(whole, cut);
    u32     name = dwhash(cuthead(whole, cut));
    b32     one  = tag == DW_TAG_enumerator;
    DwFound r    = {};
    i32     most = -1;
    u64     was  = 0;
    for (iz i = dwnamesof(d, name); i<d->names.len && d->names[i].name==name && d->work>0; i++) {
        DwDie e    = dwentry(d, d->names[i].off);
        i32   nest = dwnestof(d, (i32)e.off);
        d->work--;
        if (!name || (e.tag==DW_TAG_enumerator)!=one || dwisin(d, nest, in)==DW_NOWHERE) {
            continue;
        }
        b32 own  = e.off>v->from && e.off<v->to;
        i32 rank = own ? 1<<16 : 2*dwseen(v, nest) + (e.u==v->unit);
        u64 is   = one ? dwattr(d, &e, DW_AT_value).u  // what tells it from another
                       : dwfullname(d->nests, nest, name)*31 + (u64)dwbytesof(v, e);
        r.many = rank>most ? 0 : r.many | (rank==most && is!=was);
        r.e    = rank>most ? e : r.e;
        was    = rank>most ? is : was;
        most   = rank>most ? rank : most;
    }
    return r;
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
    Str   s    = type.bad || text>=(u64)v->mem.len ? Str{} : takehead(cuthead(v->mem, (iz)text), 200);
    Arena a    = v->tmp;
    Buf   b(&a, 256);
    b32   in   = s.len && s[0]=='N';
    for (s = cuthead(s, in); s.len && digit(s[0]);) {
        iz n = 0;
        for (; s.len && digit(s[0]) && n<200; s = cuthead(s, 1)) {
            n = 10*n + s[0] - '0';
        }
        if (n > s.len) {
            return o;
        } else if (!startswith(s, "_GLOBAL__N_")) {
            print(&b, "::");  // its whole name
            print(&b, takehead(s, n));
        }
        s = cuthead(s, n);
        if (!in) {
            break;
        }
    }
    DwFound f  = s.len && s[0]==(in ? 'E' : 0) && b.len ? dwtypenamed(v, finish(&b), 0) : DwFound{};
    DwDie   is = f.many ? DwDie{} : f.e;
    if (dwisstruct(is.tag) && back<=0 && back>-(1<<20) && is.off!=dwbare(d, o.type).off) {
        o.type = is;
        o.at  += (u64)back;
    }
    return o;
}

struct DwType {
    b32   ok;     // it is a type
    b32   plain;  // it is no more than a name, which may be a variable's
    b32   value;  // it is a template's argument that is a value
    DwDie type;   // none for void
    DwObj is;
    Str   why;
};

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

// C's own names of numbers, in any order that C has them.
static i32 dwbuiltin(DwPath *p)  // of OWN_*, OWN_COUNT for void, or -1
{
    i32 r = -1, longs = 0, uns = 0;
    for (;;) {
        iz  at = p->i;
        Str w  = dwword(p);
        if (w=="const" || w=="volatile" || w=="struct" || w=="union" || w=="enum" || w=="class") {
            continue;
        } else if (w == "unsigned" || w == "signed") {
            uns = w == "unsigned";
            r   = r<0 ? (i32)OWN_INT : r;
        } else if (w == "long") {
            longs++;
            r = r<0 ? (i32)OWN_INT : r;
        } else {
            i32 k = w=="int" ? OWN_INT : w=="char" ? OWN_CHAR : w=="short" ? OWN_SHORT :
                    w=="bool" || w=="_Bool" ? OWN_BOOL : w=="float" ? OWN_FLOAT :
                    w=="double" ? OWN_DOUBLE : w=="iptr" ? OWN_IPTR : w=="uptr" ? OWN_UPTR :
                    w=="void" ? OWN_COUNT : -1;
            if (k < 0) {
                p->i = at;
                break;
            }
            r = k==OWN_INT && r>=0 ? r : k;
        }
    }
    r = longs && r==OWN_INT ? (longs>1 ? (i32)OWN_LONG : (i32)OWN_IPTR) :
        longs && r==OWN_DOUBLE ? (i32)OWN_QUAD : r;
    b32 is = r==OWN_LONG || r==OWN_CHAR || r==OWN_SHORT || r==OWN_INT || r==OWN_IPTR;
    return r + (uns && is);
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

// A type at a place in a path, which stays where it was if there is none.
static DwType dwtyped(DwView *v, Arena *a, DwPath *p)
{
    DwType  r  = {};
    DwInfo *d  = v->d;
    iz      at = p->i;
    u8      c  = dwpeek(p);
    i32     k  = -1;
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
    } else if ((k = dwbuiltin(p)) >= 0) {
        r.ok   = 1;
        r.type = k==OWN_COUNT ? DwDie{} : dwentry(d, d->own[k]);
    } else {
        b32 of   = dwkeyword(p, "typeof");
        b32 func = !of && dwkeyword(p, "funcof");
        b32 cls  = !of && !func && dwkeyword(p, "classof");
        if ((of || func || cls) && dwtake(p, '(')) {
            DwObj o = dwexpr(v, a, p);
            r.type  = of ? o.type : dwfuncof(v, &o, cls, &o.why);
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
            i32 in   = 0;
            iz  end  = p->i;  // past its arguments, for one of a template's
            for (iz i = p->i; i<p->s.len && (in || p->s[i]=='<'); i++) {
                in += p->s[i]=='<' ? 1 : p->s[i]=='>' ? -1 : 0;
                end = in ? end : i+1;
            }
            if (name.len) {
                DwFound f = dwtypenamed(v, takehead(cuthead(p->s, beg), end-beg), 0);
                r.type  = f.many ? DwDie{} : f.e;
                r.why   = f.many ? dwseveral : Str{};
                r.ok    = r.type.tag != 0;
                r.plain = 1;
                p->i    = end;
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
    for (; r.ok && !r.value && dwpeek(p)=='*'; p->i++) {
        r.type  = dwpointerto(d, r.type);
        r.plain = 0;
    }
    p->i = r.ok ? p->i : at;
    return r;
}


// Operands

enum : i32 { NUM_INT = 1, NUM_UINT, NUM_FLOAT, NUM_POINTER };

struct DwNum {
    i32   kind = {};  // 0 for none
    i32   size = {};  // in bytes, as C computes with it: 4 or 8
    i32   rank = {};  // 0 for an int, 1 for a long, 2 for a long long
    u64   u    = {};  // extended to 64 bits, by its sign
    f64   f    = {};
    DwDie to   = {};  // what a pointer is to
};

static u64 dwextend(u64 u, i32 kind, i32 size)
{
    return kind==NUM_INT ? (u64)dwsigned(u, size) : dwmask(u, size);
}

// A number as one of another type, rounded once.
static DwNum dwconvert(DwNum n, i32 kind, i32 size, i32 rank)
{
    if (kind != NUM_FLOAT) {
        n.u = dwextend(n.u, kind, size);
    } else if (n.kind == NUM_INT) {
        n.f = size==4 ? (f64)(f32)(i64)n.u : (f64)(i64)n.u;
    } else if (n.kind != NUM_FLOAT) {
        n.f = size==4 ? (f64)(f32)n.u : (f64)n.u;
    } else {
        n.f = size==4 ? (f64)(f32)n.f : n.f;
    }
    n.kind = kind;
    n.size = size;
    n.rank = rank;
    return n;
}

// Two numbers as those of the type that C computes with for them.
static void dwbalance(DwNum *x, DwNum *y)
{
    if (x->kind==NUM_FLOAT || y->kind==NUM_FLOAT) {
        i32 size = (x->kind==NUM_FLOAT && x->size==8) || (y->kind==NUM_FLOAT && y->size==8) ? 8 : 4;
        *x = dwconvert(*x, NUM_FLOAT, size, 0);
        *y = dwconvert(*y, NUM_FLOAT, size, 0);
        return;
    }
    DwNum hi  = x->rank<y->rank ? *y : *x;
    DwNum lo  = x->rank<y->rank ? *x : *y;
    b32   uns = hi.kind==NUM_UINT || (lo.kind==NUM_UINT && lo.size>=hi.size);
    *x = dwconvert(*x, uns ? NUM_UINT : NUM_INT, hi.size, hi.rank);
    *y = dwconvert(*y, uns ? NUM_UINT : NUM_INT, hi.size, hi.rank);
}

// What is computed, as an object of C's own type for that.
static DwObj dwresult(DwView *v, Arena *a, DwNum n)
{
    if (n.kind == NUM_POINTER) {
        return dwmade(a, dwpointerto(v->d, n.to), dwmask(n.u, dwasz(v->d)));
    } else if (n.kind == NUM_FLOAT) {
        f32 f = (f32)n.f;
        u64 u = 0;
        copybytes(&u, n.size==4 ? (void *)&f : (void *)&n.f, n.size==4 ? 4 : 8);
        return dwnumber(v, a, n.size==4 ? OWN_FLOAT : OWN_DOUBLE, u);
    }
    i32 own = n.rank>1 ? OWN_LONG : n.rank ? OWN_IPTR : OWN_INT;
    return dwnumber(v, a, own+(n.kind==NUM_UINT), n.u);
}

// Whether a unit is in C, where the enumerations without a negative value
// are unsigned: in C++ they become an int if that has all of theirs.
static b32 dwisc(DwInfo *d, DwUnit *u)
{
    DwDie e = u ? dwdie(d, u, u->die) : DwDie{};
    i64   k = e.tag ? dwnum(dwattr(d, &e, DW_AT_language), 0) : 0;
    return k==1 || k==2 || k==0x0c || k==0x1d || k==0x2c || k==0x3e;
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
        if (as==DW_ATE_float && (n==4 || n==8)) {
            u64 u = dwbits(v, &x, why);
            f32 f = 0;
            u32 w = (u32)u;
            copybytes(&f, &w, 4);
            copybytes(&r.f, &u, 8);
            r.f    = n==4 ? f : r.f;
            r.kind = NUM_FLOAT;
            r.size = (i32)n;
        } else if (as==DW_ATE_float && n==16) {  // as near as a double can be
            DwCur c  = {dwload(v, &x, n, why)};
            u64   lo = dwint(&c, 8);
            r.f    = dwquadf(lo, dwint(&c, 8)).f;
            r.kind = NUM_FLOAT;
            r.size = 8;
        } else {
            b32 sign = dwissigned(v, t);
            b32 bits = x.bits && t.tag==DW_TAG_base;  // C goes by how many it has
            r.u    = as==DW_ATE_boolean ? dwbits(v, &x, why) : dwinteger(v, &x, why);
            n      = bits && x.bits<=32 ? (x.bits<32 ? 1 : 4) : n;
            sign  |= n < 4;
            sign  |= t.tag==DW_TAG_enum && n==4 && !(r.u>>31) && !dwisc(d, v->unit) &&
                     !dwattr(d, &t, DW_AT_enumclass).u;
            r.kind = sign ? NUM_INT : NUM_UINT;
            r.size = n>4 ? 8 : 4;
            Str name = n==asz ? dwname(d, is) : Str{};  // the size alone doesn't tell
            r.rank = find(name, "long")>=0 && find(name, "long long")<0 ? 1 : n>4 ? 2 : 0;
        }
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

static b32 dwsameclass(DwInfo *d, DwDie x, DwDie y)  // each unit has its own of one
{
    u64 full[2] = {1, 2};
    for (i32 i = 0; i < 2; i++) {
        iz  off = i ? y.off : x.off;
        i32 k   = dwnestof(d, (i32)off+1);
        full[i] = k>=0 && d->nests[k].off==off && d->nests[k].name ? d->nests[k].full : full[i];
    }
    return x.off==y.off || full[0]==full[1];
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
        if (dwsameclass(d, dwbare(d, in.type), base)) {
            *r = in;
            n++;
        } else {
            n += dwbaseof(v, &in, base, apart, r, deep+1);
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
        o.at  = p.u;
        if (dwbaseof(v, &o, is, 0, &r)==1 && !r.why.len) {
            p.u = r.at;
        } else {
            o     = {is};
            o.mem = 1;
            i32 n = dwbaseof(v, &o, from, 1, &r);
            p.u  -= n==1 ? r.at : 0;
            if (!n && dwbaseof(v, &o, from, 0, &r)) {
                o     = {from};
                o.mem = 1;
                o.at  = p.u;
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

static DwObj dwapply(DwView *v, Arena *a, i32 op, DwObj *x, DwObj *y)
{
    Str whyx = {}, whyy = {};
    b32 same = op=='e' || op=='n';
    b32 test = same || op=='<' || op=='>' || op=='l' || op=='g';
    if (op=='A' || op=='O') {
        b32 l = dwtrue(v, a, x, &whyx);
        if (whyx.len || l==(op=='O')) {
            return whyx.len ? dwnone({}, whyx) : dwnumber(v, a, OWN_BOOL, (u64)l);
        }
        l = dwtrue(v, a, y, &whyy);
        return whyy.len ? dwnone({}, whyy) : dwnumber(v, a, OWN_BOOL, (u64)l);
    } else if (same) {
        DwObj p  = dwreferred(v, *x);
        DwObj q  = dwreferred(v, *y);
        u32   tp = dwbare(v->d, p.type).tag;
        u32   tq = dwbare(v->d, q.type).tag;
        b32   is = tp==DW_TAG_array || tq==DW_TAG_array || (dwisstruct(tp) && dwisstruct(tq));
        Str s = {}, t = {};
        if (is && !p.why.len && !q.why.len && ((dwblob(v, &p, &s) && dwblob(v, &q, &t)) ||
                (viewtext(v, a, &p, &s) && viewtext(v, a, &q, &t)))) {
            return dwnumber(v, a, OWN_BOOL, (u64)((s==t) == (op=='e')));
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
        i64   each = dwbytesof(v, n.to);
        each = each>0 ? each : 1;
        if (lp && rp && op=='-') {
            n   = {NUM_INT, asz, 1};
            n.u = (u64)(dwsigned(l.u-r.u, asz)/each);
        } else if (!(op=='+' && !(lp && rp)) && !(op=='-' && !rp)) {
            return dwnone({}, "it isn't for pointers");
        } else {
            u64 by = (lp ? r.u : l.u) * (u64)each;
            n.u = op=='-' ? n.u-by : n.u+by;
        }
        return dwresult(v, a, n);
    } else if (op=='L' || op=='R') {
        if (r.u >= (u64)(8*l.size)) {
            return dwnone({}, "it shifts by more bits than there are");
        }
        l.u = op=='L' ? l.u<<r.u : l.kind==NUM_INT ? (u64)((i64)l.u>>r.u) : l.u>>r.u;
        l.u = dwextend(l.u, l.kind, l.size);
        return dwresult(v, a, l);
    } else {
        dwbalance(&l, &r);
    }
    b32 less = any ? l.f< r.f : l.kind==NUM_INT ? (i64)l.u< (i64)r.u : l.u< r.u;
    b32 most = any ? l.f<=r.f : l.kind==NUM_INT ? (i64)l.u<=(i64)r.u : l.u<=r.u;
    b32 is   = any ? l.f==r.f : l.u==r.u;
    b32 nan  = any && (l.f!=l.f || r.f!=r.f);
    switch (op) {
    case 'e': return dwnumber(v, a, OWN_BOOL, (u64)is);
    case 'n': return dwnumber(v, a, OWN_BOOL, (u64)!is);
    case '<': return dwnumber(v, a, OWN_BOOL, (u64)less);
    case 'l': return dwnumber(v, a, OWN_BOOL, (u64)most);
    case '>': return dwnumber(v, a, OWN_BOOL, (u64)(!most && !nan));
    case 'g': return dwnumber(v, a, OWN_BOOL, (u64)(!less && !nan));
    }
    if (any) {
        l.f = op=='+' ? l.f+r.f : op=='-' ? l.f-r.f : op=='*' ? l.f*r.f : l.f/r.f;
        return dwresult(v, a, l);
    }
    i64 s = (i64)l.u, t = (i64)r.u;
    b32 sign = l.kind == NUM_INT;
    if ((op=='/' || op=='%') && !r.u) {
        return dwnone({}, "it divides by zero");
    } else if ((op=='/' || op=='%') && sign && t==-1) {
        if (op=='/' && s==dwsigned((u64)1<<(8*l.size-1), l.size)) {
            return dwnone({}, "it is more than its type can have");
        }
        s = op=='/' ? -s : 0;
        t = op=='/' ? 1 : 2;
    }
    switch (op) {
    case '+': l.u += r.u; break;
    case '-': l.u -= r.u; break;
    case '*': l.u *= r.u; break;
    case '/': l.u = sign ? (u64)(s/t) : l.u/r.u; break;
    case '%': l.u = sign ? (u64)(s%t) : l.u%r.u; break;
    case '&': l.u &= r.u; break;
    case '|': l.u |= r.u; break;
    case '^': l.u ^= r.u; break;
    }
    return dwresult(v, a, l);
}

// A value as one of another type. With same, as reinterpret_cast has it,
// where a pointer stays what it is.
static DwObj dwcast(DwView *v, Arena *a, DwDie type, DwObj *o, b32 same)
{
    DwDie t   = dwbare(v->d, type);
    DwObj x   = dwreferred(v, *o);
    Str   why = {};
    if (dwisstruct(t.tag) && dwsameclass(v->d, t, dwbare(v->d, x.type))) {
        return x;
    }
    DwNum n = dwoperand(v, a, &x, &why);
    i64   k = dwbytesof(v, t);
    if (why.len) {
        return dwnone(type, why);
    } else if (t.tag == DW_TAG_base) {
        i64 as = dwnum(dwattr(v->d, &t, DW_AT_encoding), 0);
        if (as == DW_ATE_float) {
            if (k!=4 && k!=8) {
                return dwnone(type, dwwide);
            }
            DwObj r = dwresult(v, a, dwconvert(n, NUM_FLOAT, (i32)k, 0));
            r.type = type;
            return r;
        } else if (as == DW_ATE_boolean) {
            return dwmade(a, type, n.kind==NUM_FLOAT ? n.f!=0 : n.u!=0);
        } else if (n.kind == NUM_FLOAT) {
            b32 sign = dwissigned(v, t);
            i32 bits = (i32)(k<8 ? 8*k : 64) - sign;
            f64 top  = (f64)((u64)1<<(bits-1)) * 2;
            f64 low  = sign ? -top : 0;
            b32 fits = n.f<top && (n.f>=low || n.f>low-1);
            return fits ? dwmade(a, type, n.f<0 ? (u64)(i64)n.f : (u64)n.f)
                        : dwnone(type, "it is more than its type can have");
        }
        return k>8 ? dwnone(type, dwwide) : dwmade(a, type, n.u);
    } else if (t.tag==DW_TAG_enum && n.kind!=NUM_FLOAT) {
        return dwmade(a, type, n.u);
    } else if (t.tag==DW_TAG_pointer && n.kind!=NUM_FLOAT) {
        DwDie to = dwfollow(v->d, &t, DW_AT_type);
        n = n.kind==NUM_POINTER && !same ? dwrepoint(v, n, to) : n;
        return n.kind ? dwmade(a, type, n.u) : dwnone(type, "it can't be cast to that");
    }
    return dwnone(type, "it can't be cast to that");
}


// Reading them

// The program's own char, which may have a sign or not.
static DwDie dwchar(DwView *v)
{
    DwDie t = dwtypenamed(v, "char", 0).e;
    return t.tag==DW_TAG_base && dwbytesof(v, t)==1 ? t : dwentry(v->d, v->d->own[OWN_CHAR]);
}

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
        return dwnone({}, "it lacks its closing quote");
    } else if (!ok) {
        return dwnone({}, "there is no such escape");
    } else if (q == '\'') {
        iz    i = 0;
        DwNum n = {mark=="U" ? NUM_UINT : NUM_INT, 4};
        n.u = s.len==1 ? s[0] : s.len ? (u64)utf8decode(s, &i) : 0;
        return s.len==1 && !mark.len       ? dwmade(a, dwchar(v), n.u) :
               s.len==1 || (i && i==s.len) ? dwresult(v, a, n) : dwnone({}, "it isn't a character");
    }
    DwObj r = {dwarrayof(v->d, dwentry(v->d, v->d->own[OWN_CHAR]), all.len)};
    r.bytes = all;
    return r;
}

// A number: 0x1f, 017, 0b11, 1'000, 12u, 1.5e3f, .5
static DwObj dwnumeral(DwView *v, Arena *a, DwPath *p)
{
    b32 hex  = 0;
    b32 real = 0;
    Buf b(a, 24);
    for (; p->i < p->s.len; p->i++) {
        u8  c    = lowercase(p->s[p->i]);
        u8  last = b.len ? b.data[b.len-1] : 0;
        b32 sign = (c=='+' || c=='-') && last=='e' && !hex;
        if (c=='\'' && b.len && p->i+1<p->s.len && dwnamebyte(p->s[p->i+1])) {
            continue;
        } else if (!sign && c!='.' && !dwnamebyte(c)) {
            break;
        }
        hex  |= c=='x' && b.len==1 && last=='0';
        real |= c=='.' || (c=='e' && !hex);
        putbyte(&b, c);
    }
    Str   s = finish(&b);
    DwNum n = {NUM_FLOAT, endswith(s, "f") ? 4 : 8};
    if (real) {
        s = cuttail(s, endswith(s, "f") || endswith(s, "l"));
        for (; s.len>1 && s[0]=='0' && digit(s[1]); s = cuthead(s, 1)) {}
        iz dot = find(s, ".");
        if (dot >= 0) {  // with a digit on either side
            Str head = takehead(s, dot);
            Str tail = cuthead(s, dot+1);
            head = concat(a, head.len ? head : "0", tail.len && digit(tail[0]) ? Str(".") : ".0");
            s    = concat(a, head, tail);
        }
        Float f = parsefloat(s);
        n.f = f.val;
        return f.ok ? dwresult(v, a, dwconvert(n, NUM_FLOAT, n.size, 0)) : dwnone({}, "it isn't a number");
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
        bad |= x>=base || n.u>((u64)-1-x)/base;
        n.u  = n.u*base + x;
    }
    for (; !bad; rank++) {  // the first that has it, a decimal one signed if it can be
        n.rank = rank;
        n.size = rank>1 ? 8 : rank ? dwasz(v->d) : 4;
        u64 most = dwmask(~(u64)0, n.size);
        n.kind = !uns && n.u<=most/2 ? NUM_INT : NUM_UINT;
        if (n.u<=most && (n.kind==NUM_INT || uns || base!=10 || rank==2)) {
            return dwresult(v, a, n);
        }
    }
    return dwnone({}, "it isn't a number");
}

// A member by its name, as C++ finds it: a class's own hides its bases'.
static DwObj dwmemberof(DwView *v, DwObj *o, Str name, i32 deep = 0)  // no type if none is
{
    DwInfo        *d = v->d;
    DwDie          t = dwbare(d, o->type);
    Slice<DwField> f = dwfields(d, t);
    for (i32 pass = 0; pass<2 && deep<16 && name.len; pass++) {
        for (iz i = 0; i<f.len && d->work>=0; i++) {
            DwDie e    = dwdie(d, t.u, f[i].off);
            b32   base = e.tag == DW_TAG_inherit;
            Str   is   = pass==base && !base ? dwname(d, e) : Str{};
            if (is.len && is==name) {
                return dwmember(v, o, &e);
            } else if (pass==base && !is.len && (base || e.tag==DW_TAG_member)) {
                DwObj in = dwmember(v, o, &e);
                DwDie of = dwbare(d, in.type);
                if (base && viewruled(v, &in) && dwbasename(d, of)==name) {
                    return in;
                }
                in = dwisstruct(of.tag) ? dwmemberof(v, &in, name, deep+1) : DwObj{};
                if (in.type.tag) {
                    return in;
                }
            }
        }
    }
    if (!deep && f.len && name.len) {  // of Rust's enums, the one that it is
        Arena         a = v->tmp;
        Slice<DwPart> p = dwparts(v, &a, o, {}, 8);
        for (iz i = 0; i < p.len; i++) {
            if (p[i].variant && p[i].name==name) {
                return p[i].o;
            }
        }
    }
    return {};
}

// A class's static member by its name: the constant that the class has for
// it, or where it is defined. No type if there is none.
static DwObj dwstatic(DwView *v, Arena *a, DwDie t, Str name, i32 deep)
{
    DwInfo *d = v->d;
    DwObj   r = {};
    for (i32 pass = 0; pass<2 && deep<16 && name.len && dwisstruct(t.tag); pass++) {
        DwKids k = dwkids(d, &t);
        for (DwDie e; !r.type.tag && d->work-->0 && (e = dwkid(d, &k)).tag;) {
            if (pass && e.tag==DW_TAG_inherit) {
                r = dwstatic(v, a, dwbare(d, dwfollow(d, &e, DW_AT_type)), name, deep+1);
            } else if (pass || (e.tag!=DW_TAG_variable && e.tag!=DW_TAG_member) ||
                       dwname(d, e)!=name || !dwattr(d, &e, DW_AT_declared).u) {
                continue;
            } else if (dwattr(d, &e, DW_AT_value).form) {
                r = dwvariable(v, a, e);
                continue;
            }
            i32 in = dwnestof(d, (i32)e.off);
            for (iz i = 0; i<d->globals.len && in>=0 && !r.type.tag; i++) {
                DwGlobal *g    = &d->globals[i];
                DwDie     is   = g->name==dwhash(name) ? dwdie(d, &d->units[g->unit], g->off) : DwDie{};
                i32       nest = is.tag ? dwnestof(d, (i32)dworigin(d, is).off) : -1;
                r = nest>=0 && d->nests[nest].full==d->nests[in].full ? dwvariable(v, a, is) : r;
                d->work -= !(i & 63);
            }
        }
    }
    return r;
}

static DwObj dwnamedby(DwView *v, Arena *a, DwPath *p)  // what a name is of
{
    dwpeek(p);
    iz  beg  = p->i;
    Str name = dwscoped(p);
    if (!name.len || digit(name[0]) || name[name.len-1]==':') {
        return dwnone({}, p->self ? Str("it isn't a member") : Str("it isn't a variable"));
    }
    i32 nth = 1;
    if (!p->self && p->i<p->s.len && p->s[p->i]=='#') {  // one that others hide (dwnth)
        p->i++;
        Int k = parseint(dwword(p));
        nth = k.ok && k.val>0 && k.val<=DW_VARS ? (i32)k.val : (i32)DW_VARS;
    }
    b32   whole = find(name, "::") >= 0;
    DwObj r     = {};
    if (p->self && !whole) {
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
        if (r.type.tag) {
            return r;
        }
        r = dwbad(a, "it has no ", name, {});
    } else {
        r = whole ? dwglobal(v, a, name) : dwnamed(v, a, name, nth);
    }
    if (r.type.tag || !r.why.len) {
        return r;
    }
    iz      cut = dwscopelen(name);
    DwFound in  = whole ? dwtypenamed(v, cuttail(takehead(name, cut), cut<2 ? 0 : 2), 0) : DwFound{};
    DwDie   of  = in.e.tag && !in.many ? dwbare(v->d, in.e) : DwDie{};
    if (dwisstruct(of.tag)) {  // a class's own constant
        DwObj is = dwstatic(v, a, of, cuthead(name, cut));
        if (is.type.tag) {
            return is;
        }
    }
    DwFound e = dwtypenamed(v, name, DW_TAG_enumerator);
    DwKids  k = dwkids(v->d, &of);
    for (DwDie x; !e.e.tag && of.tag==DW_TAG_enum && (x = dwkid(v->d, &k)).tag;) {
        e.e = dwname(v->d, x)==cuthead(name, cut) ? x : e.e;  // by another name of its enum
    }
    if (e.many) {
        r.why = dwseveral;
    } else if (e.e.tag) {  // as an int, as in C, if it is one's
        DwVal at = dwattr(v->d, &e.e, DW_AT_value);
        b32   sm = at.u == (u64)dwsigned(at.u, 4);
        DwNum n  = {sm || at.form==DW_FORM_sdata ? NUM_INT : NUM_UINT, sm || !(at.u>>32) ? 4 : 8};
        n.rank = n.size>4 ? 2 : 0;
        n.u    = at.u;
        r = dwresult(v, a, n);
    } else if (name=="true" || name=="false") {
        r = dwnumber(v, a, OWN_BOOL, name=="true");
    } else if (name=="nullptr" || name=="NULL") {
        r = dwnumber(v, a, OWN_VOIDPTR, 0);
    } else if (beg==0 && p->i==p->s.len && v->d->work<0) {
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
    DwDie t = dwbare(v->d, o.type);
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
            if (dwtake(p, '(')) {
                b32 bare = dwtake(p, ')');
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
                DwDie t = dwbare(v->d, o.type);
                DwObj m = dwisstruct(t.tag) ? dwmemberof(v, &o, name) : DwObj{};
                if (o.why.len) {
                    m.why = m.type.tag && !m.why.len ? o.why : m.why;
                    o     = m.type.tag ? m : dwnone({}, o.why);
                    break;
                } else if (!m.type.tag && dwisstruct(t.tag)) {
                    DwObj is = dwdynamic(v, o);
                    m = is.type.off!=o.type.off ? dwmemberof(v, &is, name) : m;
                    m = m.type.tag ? m : dwstatic(v, a, t, name);
                }
                if (m.type.tag) {
                    o = m;
                    break;
                } else if (!dwisstruct(t.tag) && viewthrough(v, a, &o)) {
                    continue;  // a handle's
                } else if (t.tag == DW_TAG_pointer) {
                    o = dwderef(v, &o);
                } else if (!dwisstruct(t.tag)) {
                    o = dwnone({}, "it has no members");
                } else if (t.tag==DW_TAG_class && !dwname(v->d, t).len &&
                           (m = dwmemberof(v, &o, "this")).type.tag) {
                    o = m;  // in a lambda, the method's
                } else if (!viewthrough(v, a, &o)) {  // a smart pointer's
                    o = dwdeclared(v->d, &t) ? dwnone({}, dwforeign) : dwbad(a, "it has no ", name, {});
                }
            }
        } else if (c == '[') {
            p->i++;
            b32   nth = dwtake(p, '#');  // of the items, whatever their keys
            DwObj i   = nth ? dwnumeral(v, a, p) : dwexpr(v, a, p);
            if (!dwtake(p, ']')) {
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
            p->i = p->s.len;
            return o.why.len ? o : dwnone({}, dwuncalled);  // (T)(x) of no T that is known
        } else {
            return o;
        }
    }
}

// Whether the name at a place in a path is a variable's, a member's or an
// enumerator's, and so not that of a type which has the same.
static b32 dwtaken(DwView *v, Arena *a, DwPath p, iz at)
{
    p.i = at;
    return dwnamedby(v, a, &p).type.tag != 0;
}

// The rest of a cast that is written as a call: its value, and a ).
static DwObj dwcalled(DwView *v, Arena *a, DwPath *p, DwType t, b32 same)
{
    DwObj x = dwexpr(v, a, p);
    return !dwtake(p, ')') ? dwnone({}, x.why.len ? x.why : Str("it lacks a )")) :
                             dwcast(v, a, t.type, &x, same);
}

static DwObj dwsizeof(DwView *v, Arena *a, DwPath *p)
{
    DwType t  = {};
    DwObj  x  = {};
    b32    in = dwtake(p, '(');
    iz     at = p->i;
    if (in) {
        t    = dwtyped(v, a, p);
        t.ok = t.ok && !t.value && dwpeek(p)==')' && !(t.plain && dwtaken(v, a, *p, at));
        p->i = t.ok ? p->i : at;
    }
    if (t.ok) {
        DwDie is = dwbare(v->d, t.type);
        x.type = is.tag==DW_TAG_reference || is.tag==DW_TAG_rvalue ? dwfollow(v->d, &is, DW_AT_type) : t.type;
    } else {
        x = dwreferred(v, dwexpr(v, a, p, in ? 0 : 12));
    }
    i64 n = t.ok && !t.type.tag ? 1 : dwbytesof(v, x.type, x.dim);  // void's is 1
    if (in && !dwtake(p, ')')) {
        return dwnone({}, x.why.len ? x.why : Str("it lacks a )"));
    }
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
        return dwtake(p, ')') && n>0 ? dwnumber(v, a, OWN_UPTR, (u64)n)
                                     : dwnone({}, t.why.len ? t.why : Str("its alignment isn't known"));
    } else if (dwcalls(p, '(', "is")) {
        DwType t    = dwtyped(v, a, p);
        b32    ok   = t.ok && dwtake(p, ',');
        Str    rest = cuthead(p->s, p->i);
        Str    want = viewcut(&rest, ")");
        p->i = p->s.len - rest.len;
        return ok ? dwnumber(v, a, OWN_BOOL, (u64)viewmatch(v->d, want, dwname(v->d, dwbare(v->d, t.type))))
                  : dwnone({}, t.why.len ? t.why : Str("it is to be: is(type, name)"));
    }
    b32 same = dwcalls(p, '<', "reinterpret_cast");
    if (same || dwcalls(p, '<', "static_cast") || dwcalls(p, '<', "const_cast")) {
        DwType t = dwtyped(v, a, p);
        return t.ok && !t.value && dwtake(p, '>') && dwtake(p, '(') ? dwcalled(v, a, p, t, same)
                                    : dwnone({}, t.why.len ? t.why : Str("there is no such type here"));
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
        return dwnone({}, dwunchanged);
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
            return c=='*' ? dwabsent(v, o) : o;
        } else if (c == '*') {
            DwObj r = dwreferred(v, o);
            if (viewthrough(v, a, &r)) {
                r = dwreferred(v, r);
                DwObj in = r;
                if (dwbare(v->d, r.type).tag!=DW_TAG_pointer || viewthrough(v, a, &in)) {
                    return r;  // an optional's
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
            return why.len ? dwnone({}, why) : dwnumber(v, a, OWN_BOOL, !is);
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
        n.u = n.kind==NUM_POINTER ? n.u : dwextend(n.u, n.kind, n.size);
        return dwresult(v, a, n);
    }
    DwObj o  = {};
    b32   is = 0;
    if (c == '(') {
        iz     at = ++p->i;
        DwType t  = dwtyped(v, a, p);
        if (t.ok && !t.value && dwtake(p, ')')) {
            u8  n    = dwpeek(p);
            u8  m    = p->i+1<p->s.len ? p->s[p->i+1] : 0;
            b32 sure = dwnamebyte(n) || n=='(' || n=='$' || n=='\'' || n=='"' ||
                        (n==':' && m==':') || (n=='.' && digit(m));
            b32 may  = n=='*' || n=='!' || n=='~' || n=='+' || (n=='-' && m!='>') || (n=='&' && m!='&');
            may  = may && !(n=='!' && m=='=');
            if (sure || (may && !(t.plain && dwtaken(v, a, *p, at)))) {
                DwObj x = dwexpr(v, a, p, 12);
                return dwcast(v, a, t.type, &x, 0);
            }
        }
        p->i = at;
        o = dwexpr(v, a, p);
        if (dwpeek(p) == ',') {
            viewformat(v, a, p, &o);
        }
        if (!dwtake(p, ')')) {
            return o.why.len ? o : dwnone({}, "it lacks a )");
        }
        o.why = o.why.len && !o.type.tag && t.why.len ? t.why : o.why;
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
        iz at = p->i;
        o = dwnamedby(v, a, p);
        if (!o.type.tag && dwpeek(p)!=':') {  // int(x), or a function's name
            iz     end = p->i;
            DwPath q   = *p;
            q.i = at;
            DwType t = dwtyped(v, a, &q);
            if (t.ok && !t.value && dwtake(&q, '(')) {
                o    = dwcalled(v, a, &q, t, 0);
                p->i = q.i;
            } else {
                p->i = end;
                o.why = dwpeek(p)=='(' ? dwuncalled : o.why;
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
    if (!m.kind || !n.kind || m.kind==NUM_POINTER) {
        return *is;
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
            x    = dwnone({}, dwunchanged);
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
                x = dwnone({}, "it lacks a :");
                break;
            }
            DwObj z = dwexpr(v, a, p, 1);
            x = why.len ? dwnone({}, why) : dweither(v, a, is ? &y : &z, is ? &z : &y);
        } else {
            DwObj y = dwexpr(v, a, p, op.level+1);
            x = dwapply(v, a, op.code, &x, &y);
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
