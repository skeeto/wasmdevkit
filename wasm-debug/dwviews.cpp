// Views: how values of some types are shown, by rules that are text
//
//     # a comment, on a line of its own
//     TYPE [CLAUSE]           a type's name, * for any part of it
//         [if COND:] CLAUSE   the first that holds, and that can be had
//
//     show EXPR               as if it were that
//     text[N] PTR             text of so many units, or up to a null one
//     array[N] PTR            so many in a row
//     each[N] ITEM            what an expression with $i in it comes to
//     bits[N] PTR             so many bits, of words in a row
//     list[N] HEAD, NEXT, ITEM            [N] can be left out from here on
//     tree[N] ROOT, LEFT, RIGHT, ITEM     in order
//     trie[N] ROOT, LINKS, ITEM           an array of links in each
//     nth[I] HEAD, NEXT, ITEM             that of the one so many on
//     bases EXPR              its base classes, as a tuple's
//     say TEXT                a line for it, with {EXPR} in it: others may
//                             follow, for what is in it
//     bool EXPR               whether it holds, for !x, x && y and x ? y : z
//     name TEXT               what to call the type
//     let NAME = EXPR         for use in those that follow
//
// An ITEM may be KEY => VALUE, and end in "where COND", for the ones that
// count. The expressions are dwexpr.cpp's, where names are members of what
// the rule is for, or in NEXT, ITEM and the like, of the node at hand. Rules
// for several types have their names on lines one after another. The first
// rule that fits a type is its only one, so the user's come before others.
//
// Data may be damaged, or not be there yet: a rule for it that comes to
// nothing leaves the value as it is. What is looked through has bounds: the
// count is no more than memory would hold, a list is not gone around twice,
// a tree is so deep and no deeper, and all of it takes from DwInfo.work.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    VIEW_HITS  = 512,    // types whose rule is kept (a power of two)
    VIEW_STACK = 1024,   // links to go back to in a tree
    VIEW_WHY   = 256,    // bytes of why a walk couldn't go on
    VIEW_COUNT = 1000,   // nodes looked at to count what has no count
    VIEW_SLOTS = 1<<17,  // items in a row that "where" leaves out, if that's but a number's place
    VIEW_NTH   = 1000,
};

enum : i32 {
    VIEW_NONE, VIEW_SHOW, VIEW_TEXT, VIEW_ARRAY, VIEW_EACH, VIEW_BITS, VIEW_LIST, VIEW_TREE,
    VIEW_TRIE, VIEW_NTHOF, VIEW_BASES, VIEW_SAY, VIEW_NAME, VIEW_LET, VIEW_BOOL,
};

struct ViewClause {
    i32 kind;
    i32 line;      // in the user's file, 0 for a rule that is built in
    Str cond;      // null for always
    Str count;     // null if it has none
    Str arg[3];
    Str key;       // null if its items have none
    Str item;
    Str where;     // null for all
};

struct ViewRule {
    Str scope;     // as "std::", null for any
    Str name;
    i32 first;     // its clauses, in ViewRules
    i32 end;
};

struct ViewRules {
    Slice<ViewRule>   rules;
    Slice<ViewClause> clauses;
};

struct ViewErr {
    Str why;       // null for none
    i32 line;
};

struct ViewHit {
    i32 off;       // a type's entry
    i32 rule;      // and its rule's place, or -1
};


// Rules

// What precedes the first sep that is in no brackets or quotes, and past it
// the rest: all of it, if there is none.
static Str viewcut(Str *s, Str sep)
{
    i32 in = 0;
    u8  q  = 0;
    for (iz i = 0; i < s->len; i++) {
        u8 c = s->data[i];
        if (q) {
            i += c == '\\';
            q  = c==q ? 0 : q;
        } else if (!in && startswith(cuthead(*s, i), sep)) {
            Str r = takehead(*s, i);
            *s = cuthead(*s, i+sep.len);
            return trim(r);
        } else {
            q   = c=='"' || c=='\'' ? c : q;
            in += c=='(' || c=='[' || c=='{' ? 1 : c==')' || c==']' || c=='}' ? -1 : 0;
        }
    }
    Str r = *s;
    *s = {};
    return trim(r);
}

static Str viewclause(ViewClause *c, Str s)  // why it isn't one
{
    static struct { char const name[8]; u8 kind; u8 count; u8 args; u8 item; } const all[] = {
        {"show",  VIEW_SHOW,  0, 1, 0}, {"text", VIEW_TEXT, 1, 1, 0}, {"array", VIEW_ARRAY, 1, 1, 0},
        {"each",  VIEW_EACH,  2, 0, 1}, {"bits", VIEW_BITS, 2, 1, 0}, {"list",  VIEW_LIST,  1, 2, 1},
        {"tree",  VIEW_TREE,  1, 3, 1}, {"trie", VIEW_TRIE, 1, 2, 1}, {"nth",   VIEW_NTHOF, 2, 2, 1},
        {"bases", VIEW_BASES, 0, 1, 0}, {"say",  VIEW_SAY,  0, 0, 0}, {"name",  VIEW_NAME,  0, 0, 0},
        {"let",   VIEW_LET,   0, 0, 0}, {"bool", VIEW_BOOL, 0, 1, 0},
    };
    if (startswith(s, "if ")) {
        s = cuthead(s, 3);
        c->cond = viewcut(&s, ": ");
        s = trim(s);
        if (!c->cond.len || !s.len) {
            return "a condition is to be: if this: that";
        }
    }
    iz n = 0;
    for (; n<s.len && letter(s[n]); n++) {}
    Str word = takehead(s, n);
    i32 k    = 0;
    for (; k<countof(all) && word!=Str{(u8 *)all[k].name, (iz)__builtin_strlen(all[k].name)}; k++) {}
    if (k == countof(all)) {
        return "there is no such kind of view";
    }
    c->kind = all[k].kind;
    s = cuthead(s, n);
    if (s.len && s[0]=='[') {
        Str rest = cuthead(s, 1);
        c->count = viewcut(&rest, "]");
        s = rest;
        if (!all[k].count) {
            return "it has no use for a count";
        } else if (!c->count.len) {
            return "there is no count in its []";
        }
    } else if (all[k].count == 2) {
        return "it needs a count, as in each[n]";
    }
    s = trim(s);
    if (c->kind==VIEW_SAY || c->kind==VIEW_NAME) {
        c->arg[0] = s;
        return s.len ? Str{} : Str("it needs a text");
    } else if (c->kind == VIEW_LET) {
        c->arg[0] = viewcut(&s, "=");
        c->arg[1] = trim(s);
        return c->arg[0].len && c->arg[1].len ? Str{} : Str("it is to be: let name = value");
    }
    for (i32 i = 0; i < all[k].args; i++) {
        c->arg[i] = i+1<all[k].args || all[k].item ? viewcut(&s, ",") : trim(s);
        if (!c->arg[i].len) {
            return "it lacks some of what it takes";
        }
    }
    if (all[k].item) {
        Str is = viewcut(&s, " where ");
        c->where = trim(s);
        c->where = c->where.len ? c->where : Str{};
        c->item  = viewcut(&is, "=>");
        if (is.len) {
            c->key  = c->item;
            c->item = trim(is);
        }
        return c->item.len ? Str{} : Str("it lacks what to show of each");
    }
    return {};
}

// Add a text's rules after others. An error leaves those as they were. With
// own they are the user's.
static ViewRules *viewparse(Arena *perm, ViewRules *old, Str text, ViewErr *err, b32 own)
{
    ViewRules *r = alloc<ViewRules>(perm);
    *r = old ? *old : *r;
    r->rules.cap   = r->rules.len;  // so that what is there is copied
    r->clauses.cap = r->clauses.len;
    iz  head  = r->rules.len;       // of those that the next clause is for
    b32 begun = 1;
    for (i32 line = 1; text.len; line++) {
        Cut c = cut(text, '\n');
        Str s = trimright(c.head);
        text  = c.tail;
        b32 deep = s.len && whitespace(s[0]);
        s = trim(s);
        if (!s.len || s[0]=='#') {
            continue;
        }
        if (!deep) {
            iz  n   = 0;
            iz  cut = 0;
            i32 in  = 0;
            for (; n<s.len && (in || !whitespace(s[n])); n++) {
                in += s[n]=='<' || s[n]=='(' ? 1 : s[n]=='>' || s[n]==')' ? -1 : 0;
                cut = !in && s[n]==':' ? n+1 : cut;
            }
            head  = begun ? r->rules.len : head;
            begun = 0;
            ViewRule k = {};
            k.scope = takehead(s, cut);
            k.name  = takehead(cuthead(s, cut), n-cut);
            k.first = k.end = (i32)r->clauses.len;
            r->rules = push(perm, r->rules, k);
            if (!k.name.len) {
                *err = {"it is no type's name", line};
                return old;
            }
            s = trim(cuthead(s, n));
            if (!s.len) {
                continue;
            }
        }
        ViewClause k = {};
        k.line   = own ? line : 0;
        err->why = head==r->rules.len ? Str("it is for no type") : viewclause(&k, s);
        if (err->why.len) {
            err->line = line;
            return old;
        }
        begun = 1;
        r->clauses = push(perm, r->clauses, k);
        for (iz i = head; i < r->rules.len; i++) {
            r->rules[i].end = (i32)r->clauses.len;
        }
    }
    return r;
}

// A name by a pattern, spaces aside, and what C++ has numbers end in, as
// 4UL: * is for anything whose <> are in pairs, and \* for a *.
static b32 viewmatch(DwInfo *d, Str p, Str s)
{
    for (;; d->work--) {
        for (; p.len && p[0]==' '; p = cuthead(p, 1)) {}
        for (; s.len && s[0]==' '; s = cuthead(s, 1)) {}
        b32 star = p.len>1 && p[0]=='\\' && p[1]=='*';
        if (star && s.len && s[0]=='*') {
            p = cuthead(p, 1);
        } else if (!p.len || p[0]=='*' || !s.len || p[0]!=s[0]) {
            break;
        }
        b32 number = digit(s[0]);
        p = cuthead(p, 1);
        s = cuthead(s, 1);
        for (; number && s.len && (s[0]=='U' || s[0]=='L') && !(p.len && p[0]==s[0]);) {
            s = cuthead(s, 1);
        }
    }
    if (!p.len || p[0]!='*') {
        return !p.len && !s.len;
    }
    p = cuthead(p, 1);
    for (i32 in = 0; in>=0 && d->work>=0; s = cuthead(s, 1)) {
        if (!in && viewmatch(d, p, s)) {
            return 1;
        } else if (!s.len) {
            break;
        }
        in += s[0]=='<' ? 1 : s[0]=='>' ? -1 : 0;
    }
    return 0;
}

// Whether a class is the one that a rule names with its arguments, by what
// these are and not how they are written: <int const *> or <const int *>.
static b32 viewargs(DwView *v, DwDie t, Str name, Str rule)
{
    iz cut = find(rule, "<");
    if (cut<1 || dwpastargs(rule, cut)!=rule.len || !startswith(name, takehead(rule, cut+1)) ||
            !fits(&v->tmp, 40<<10)) {
        return 0;
    }
    Arena          was    = v->tmp;
    Arena          a      = carve(&v->tmp, 28<<10);
    Slice<DwScope> scopes = v->scopes;
    v->scopes = {};  // what is named is by its whole name
    b32 r = dwsameargs(v, &a, t, cuttail(cuthead(rule, cut+1), 1), 1);
    v->scopes = scopes;
    v->tmp    = was;
    return r;
}

static ViewHit *viewhits(Arena *a)
{
    return alloc<ViewHit>(a, VIEW_HITS);
}

// The rule for a type, by the name it was declared with, or else by those
// that that is for. Null for none.
static ViewRule *viewrule(DwView *v, DwDie type)
{
    DwInfo    *d = v->d;
    ViewRules *r = v->rules;
    if (!r || !v->hits || !type.tag) {
        return 0;
    }
    i32      off = (i32)type.off;
    ViewHit *hit = &v->hits[(u64)off*0x9e3779b97f4a7c15u >> 55];
    if (hit->off == off) {
        return hit->rule<0 ? 0 : &r->rules[hit->rule];
    }
    i32 found = -1;
    for (i32 i = 0; i<DW_DEEP && type.tag && found<0; i++) {
        b32 named = type.tag==DW_TAG_typedef || type.tag==DW_TAG_enum || dwisstruct(type.tag);
        Str name  = named ? dwname(d, type) : Str{};
        for (iz k = 0; k<r->rules.len && name.len && found<0; k++) {
            ViewRule *x = &r->rules[k];
            if (x->name[0]!=name[0] && x->name[0]!='*') {
                continue;
            } else if (!viewmatch(d, x->name, name) &&
                       !(dwisstruct(type.tag) && viewargs(v, type, name, x->name))) {
                continue;
            }
            DwScope s = {0, dwnestof(d, (i32)type.off)};
            found = !x->scope.len || dwisin(d, &s, x->scope) ? (i32)k : -1;
        }
        type = dwnamesonly(type.tag) ? dwfollow(d, &type, DW_AT_type) : DwDie{};
    }
    if (d->work >= 0) {
        *hit = {off, found};
    }
    return found<0 ? 0 : &r->rules[found];
}

static b32 viewruled(DwView *v, DwObj *o)
{
    return !o->raw && viewrule(v, o->type);
}


// What a rule comes to

struct ViewShown {
    ViewClause *c;     // null for none: it is shown as it is,
    ViewClause *say;   // but for this, if there is one
    ViewRule   *rule;
    DwObj       o;     // what is shown, or has its items
    i64         n;     // how many of them, or -1
    b32         gone;  // no more than how many is known
    Str         why;   // the first of its clauses that came to nothing,
    i32         line;  // and where it is
};

static i64 viewlength(Str s, i64 each);

static DwObj viewexpr(DwView *v, Arena *a, DwPath p, Str s)
{
    p.s = s;
    p.i = 0;
    DwObj r = dwexpr(v, a, &p);
    if (dwpeek(&p) == ',') {
        viewformat(v, a, &p, &r);
    }
    return !r.why.len && dwpeek(&p) ? dwnone({}, "there is more after it than it can have") : r;
}

// A rule up to one of its clauses, so that no name in that is its own.
static ViewRule *viewbefore(DwView *v, Arena *a, ViewRule *r, ViewClause *c)
{
    ViewRule *k = alloc<ViewRule>(a);
    *k     = *r;
    k->end = (i32)(c - v->rules->clauses.data);
    return k;
}

// What a name in a rule was given by "let".
static ViewClause *viewlet(DwView *v, ViewRule *r, Str name)
{
    for (i32 i = r->first; i < r->end; i++) {
        ViewClause *c = &v->rules->clauses[i];
        if (c->kind==VIEW_LET && c->arg[0]==name) {
            return c;
        }
    }
    return 0;
}

static Str viewlets(ViewClause *c)
{
    return c->arg[1];
}

// Past what stands for something else: an array, a pointer, a number.
static DwObj viewplain(DwView *v, Arena *a, DwObj o)
{
    o = dwreferred(v, o);
    for (i32 i = 0; i<4 && dwisstruct(dwbare(v->d, o.type).tag) && viewthrough(v, a, &o); i++) {
        o = dwreferred(v, o);
    }
    return o;
}

// The first base class's part that has a rule, of something that has none: a
// class made from one of the library's has items and a size() from that. As
// it was, if there is no such base.
static DwObj viewbased(DwView *v, DwObj o, i32 deep = 0)
{
    DwInfo        *d = v->d;
    DwDie          t = dwbare(d, o.type);
    Slice<DwField> f = o.raw || viewruled(v, &o) ? Slice<DwField>{} : dwfields(d, t);
    for (iz i = 0; i<f.len && deep<8 && d->work-->0; i++) {
        DwDie e  = dwdie(d, t.u, f[i].off);
        DwObj in = e.tag==DW_TAG_inherit ? viewbased(v, dwmember(v, &o, &e), deep+1) : DwObj{};
        if (in.type.tag && viewruled(v, &in)) {
            return in;
        }
    }
    return o;
}

// The same, and past a number or a pointer whose type has a rule by which
// it stands for something, as a handle does.
static DwObj viewshown(DwView *v, Arena *a, DwObj o)
{
    o = viewbased(v, dwreferred(v, o));
    for (i32 i = 0; i<4 && viewthrough(v, a, &o); i++) {
        o = viewbased(v, dwreferred(v, o));
    }
    return o;
}

// The next { } of a text, null for none: what precedes it is printed, for
// {{ and }} one of them.
static Str viewpiece(Buf *b, Str *s)
{
    for (iz i = 0; i < s->len; i++) {
        u8 c = s->data[i];
        if ((c=='{' || c=='}') && i+1<s->len && s->data[i+1]==c) {
            i++;
        } else if (c == '{') {
            Str rest = cuthead(*s, i+1);
            Str r    = viewcut(&rest, "}");
            *s = rest;
            return r.len ? r : Str("?");
        }
        if (b) {
            putbyte(b, c);
        }
    }
    *s = {};
    return {};
}

// An object's view: none for one that is raw, or for which there is no rule
// or none that works.
static ViewShown viewof(DwView *v, Arena *a, DwObj *o)
{
    ViewShown r = {};
    r.rule = o->raw || o->why.len || v->d->work<0 || !fits(a, 32<<10) ? 0 : viewrule(v, o->type);
    if (!r.rule || v->deep>=DW_DEEP) {
        r.rule = 0;
        return r;
    }
    v->deep++;
    DwPath p = {};
    p.self = p.of = o;
    p.rule = r.rule;
    for (i32 i = r.rule->first; i<r.rule->end && !r.c; i++) {
        ViewClause *c   = &v->rules->clauses[i];
        Str         why = {};
        b32         is  = 1;
        r.n = -1;
        if (c->kind == VIEW_BOOL) {
            continue;
        } else if (c->cond.data) {
            DwObj x = viewexpr(v, a, p, c->cond);
            is = dwtrue(v, a, &x, &why);
        }
        if (c->kind==VIEW_LET || c->kind==VIEW_NAME || (!is && !why.len)) {
            continue;
        } else if (!why.len && c->kind==VIEW_SAY) {
            Str rest = c->arg[0];
            for (Str s; !why.len && (s = viewpiece(0, &rest)).data;) {
                DwObj x = viewexpr(v, a, p, s);
                DwPath t = p;
                t.s = s;
                why = x.why.len && !x.type.tag && !dwtyped(v, a, &t).ok ? x.why : Str{};
            }
            r.say = !why.len && !r.say ? c : r.say;
        } else if (!why.len) {
            if (c->count.data) {
                DwObj x = viewexpr(v, a, p, c->count);
                DwNum n = dwoperand(v, a, &x, &why);
                i64 most = c->kind==VIEW_BITS ? 8*v->mem.len : v->mem.len;
                r.n = why.len || n.kind==NUM_FLOAT ? -1 : (i64)n.u;
                why = why.len ? why : r.n<0 || r.n>most ? Str("its count can't be right") : Str{};
            }
            DwObj x = why.len || !c->arg[0].data ? DwObj{} : viewexpr(v, a, p, c->arg[0]);
            // With no items, where they would be doesn't matter
            b32 fine = x.type.tag && (c->kind==VIEW_SHOW || (c->kind<=VIEW_BITS && !r.n));
            why = why.len ? why : fine ? Str{} : x.why;
            if (!why.len && c->kind==VIEW_NTHOF) {
                for (i64 k = 0; k<r.n && !why.len; k++) {
                    p.self = &x;
                    x   = k<VIEW_NTH ? viewexpr(v, a, p, c->arg[1]) : dwnone({}, "it is too far");
                    why = x.why;
                }
                p.self = &x;
                x      = why.len ? x : viewexpr(v, a, p, c->item);
                why    = x.type.tag ? Str{} : x.why;
                p.self = o;
            } else if (!why.len && (c->kind==VIEW_TEXT || c->kind==VIEW_ARRAY || c->kind==VIEW_BITS)) {
                i32 radix = x.radix;
                x       = viewplain(v, a, x);
                x.radix = radix ? radix : x.radix;
                DwDie t    = dwbare(v->d, x.type);
                b32   all  = t.tag == DW_TAG_array;
                DwDie of   = t.tag==DW_TAG_base ? t : dwfollow(v->d, &t, DW_AT_type);
                i64   each = dwbytesof(v, of);
                if (!all && t.tag!=DW_TAG_pointer && !(c->kind==VIEW_BITS && t.tag==DW_TAG_base)) {
                    why = "it isn't a pointer or an array";
                } else if (each < 1) {
                    why = "the size of what it points to isn't known";
                } else if (c->kind==VIEW_TEXT && each!=1 && each!=2 && each!=4) {
                    why = "it isn't made of characters";
                } else if (all && r.n<0) {
                    r.n = dwdim(v, t, x.dim).count;
                    if (c->kind==VIEW_TEXT && r.n>0 && r.n<=v->mem.len/each) {
                        Str s = dwload(v, &x, r.n*each, &why);
                        r.n = viewlength(s, each);
                    }
                } else if (t.tag==DW_TAG_pointer && r.n) {
                    u64 at = dwbits(v, &x, &why);
                    if (r.n<0 && c->kind==VIEW_TEXT) {
                        Str s = dwmem(v, at, 0);
                        s   = s.data ? cuthead(v->mem, (iz)at) : s;
                        r.n = at ? viewlength(s, each) : 0;
                    }
                    i64 n = c->kind==VIEW_BITS ? (r.n + 8*each - 1)/(8*each) : r.n;
                    why = why.len ? why : n<0 ? Str("it lacks a count") :
                          n && (!at || n>v->mem.len/each || !dwmem(v, at, n*each).data) ? dwlost : why;
                }
            }
            r.o = x;
            r.c = why.len ? 0 : c;
        }
        r.line = why.len && !r.why.len ? c->line : r.line;
        r.why  = why.len && !r.why.len ? why : r.why;
        if (dwaway(why)) {
            r.gone = c->kind!=VIEW_SHOW && r.n>=0;
            break;  // what comes next may count on it
        }
    }
    v->deep--;
    r.why  = r.c || r.say ? Str{} : r.why;
    r.gone = r.gone && r.why.len;
    return r;
}

// Whether something holds, by its rule: -1 if that doesn't say.
static i32 viewbool(DwView *v, Arena *a, DwObj *o, Str *why)
{
    ViewRule *r  = o->raw || o->why.len || !fits(a, 32<<10) ? 0 : viewrule(v, o->type);
    i32       is = -1;
    DwPath    p  = {};
    p.self = p.of = o;
    p.rule = r;
    v->deep++;
    for (i32 i = r ? r->first : 0; r && i<r->end && is<0 && v->deep<DW_DEEP; i++) {
        ViewClause *c  = &v->rules->clauses[i];
        Str         no = {};
        b32         on = c->kind == VIEW_BOOL;
        if (on && c->cond.data) {
            DwObj x = viewexpr(v, a, p, c->cond);
            on = dwtrue(v, a, &x, &no);
        }
        if (on && !no.len) {
            DwObj x = viewexpr(v, a, p, c->arg[0]);
            is = dwtrue(v, a, &x, &no);
            is = no.len ? -1 : is;
        }
        *why = why->len ? *why : no;
    }
    v->deep--;
    *why = is<0 ? *why : Str{};
    return why->len ? 0 : is;
}

// Whether what may be without a value has one, as an optional: 0 if not, and
// -1 if it's nothing like that. Its rule says when it does (bool), and shows
// the value under a condition.
static i32 viewmay(DwView *v, Arena *a, DwObj *o)
{
    ViewRule *r   = o->raw ? 0 : viewrule(v, o->type);
    b32       may = 0;
    Str       no  = {};
    for (i32 i = r ? r->first : 0; r && i<r->end && !may; i++) {
        ViewClause *c = &v->rules->clauses[i];
        may = c->kind==VIEW_SHOW && c->cond.data;
    }
    i32 is = may ? viewbool(v, a, o, &no) : -1;
    return no.len ? 1 : is;  // what tells isn't there, but it may have one
}

// Why what a view would have of something isn't there, null if that's not it.
static Str viewgone(DwView *v, Arena *a, DwObj *o)
{
    ViewShown w = viewof(v, a, o);
    return dwaway(w.why) ? w.why : Str{};
}

// What stands for something in its view, if there is such a thing: a smart
// pointer's pointer, an optional's value.
static b32 viewthrough(DwView *v, Arena *a, DwObj *o)
{
    ViewShown w = viewof(v, a, o);
    b32  r = w.c && (w.c->kind==VIEW_SHOW || w.c->kind==VIEW_NTHOF);
    if (r) {
        *o = w.o;
    }
    return r;
}


// Items

struct ViewItem {
    DwObj key;
    DwObj value;
    b32   keyed;
};

enum : i32 { VIEW_NEXT, VIEW_AFTER, VIEW_KEY, VIEW_ITEM, VIEW_WHERE, VIEW_EXPRS };

struct ViewWalk {
    DwView *v;
    ViewShown *w;
    DwObj  *of;
    i64     step;    // how many it has come to, those that don't count too
    DwDie   node;    // what links are to
    u64     at;      // the node it is at,
    u64     first;
    u64     mark;    // and one that it was at
    u64    *stack;   // VIEW_STACK, of a tree's yet to come
    i32     depth;
    DwDie   base;    // the class that it is at
    iz      field;
    Str     why;     // it couldn't go on (viewstop)
    u8     *room;    // VIEW_WHY, for that
    DwObj   same[VIEW_EXPRS];  // members, by how far on in a node they are, or
    i64     each[VIEW_EXPRS];  //   the first of an array's, and how far the next is:
    i32     is[VIEW_EXPRS];    //   1 for such, 2 for a pointer, -1 for others
    i64     missed;            // in a row, by "where",
    i32     size;              //   which is of so many bytes each time, or 0
};

// Where a link leads, 0 for nowhere: it may be a smart pointer, or the
// first may be a node itself.
static u64 viewlink(DwView *v, Arena *a, DwObj o, DwDie *node, Str *why)
{
    o = viewplain(v, a, o);
    DwDie t = dwbare(v->d, o.type);
    *why = o.why;
    if (!why->len && dwisstruct(t.tag) && o.mem) {
        *node = o.type;
        return o.at;
    } else if (!why->len && t.tag!=DW_TAG_pointer && t.tag!=DW_TAG_base) {
        *why = "it isn't a pointer";
    }
    *node = dwfollow(v->d, &t, DW_AT_type);
    return why->len ? 0 : dwbits(v, &o, why);
}

static ViewWalk viewwalk(DwView *v, Arena *a, ViewShown *w, DwObj *of)
{
    ViewWalk r = {};
    r.v  = v;
    r.w  = w;
    r.of = of;
    if (!fits(a, VIEW_STACK*8+VIEW_WHY+64)) {
        r.why = "it is too deep";
        return r;
    }
    r.room = allocbytes(a, VIEW_WHY);
    i32 kind = w->c->kind;
    if (kind==VIEW_LIST || kind==VIEW_TREE || kind==VIEW_TRIE) {
        r.stack = alloc<u64>(a, VIEW_STACK);
        r.first = viewlink(v, a, w->o, &r.node, &r.why);
    }
    return r;
}

// Go no further, if there is a reason, which may be in memory for scratch.
static void viewstop(ViewWalk *w, Str why)
{
    if (why.len && !w->why.len) {
        w->why = {w->room, utf8head(why, VIEW_WHY).len};
        copybytes(w->room, why.data, w->why.len);
    }
}

static DwObj viewnode(ViewWalk *w)
{
    DwObj r = {w->node};
    r.mem = 1;
    r.at  = w->at;
    return r;
}

static DwPath viewpath(ViewWalk *w, DwObj *self)
{
    DwPath p = {};
    p.self  = self;
    p.of    = w->of;
    p.rule  = w->w->rule;
    p.index = w->step - 1;
    return p;
}

// Whether an expression is a member of an array's or a pointer's element that
// $i says, or all of that, as slots[$i].used: it's the same in the others.
static b32 viewsteps(ViewWalk *w, Arena a, Str s)
{
    static Str const index = "[$i]";
    iz  at = find(s, index);
    b32 ok = at > 0;
    for (iz i = 0; i<s.len && ok; i++) {
        b32 arrow = i<at && startswith(cuthead(s, i), "->");
        i += arrow ? 1 : i==at ? index.len-1 : 0;
        ok = arrow || i==at+index.len-1 || letter(s[i]) || digit(s[i]) || cpin("_.", s[i]);
    }
    Str head = takehead(s, ok ? at : 0);
    iz  end  = 0;
    for (; end<head.len && head[end]!='.' && head[end]!='-'; end++) {}
    if (!ok || viewlet(w->v, w->w->rule, takehead(head, end))) {
        return 0;
    }
    DwObj o = viewexpr(w->v, &a, viewpath(w, w->of), head);
    u32   t = dwbare(w->v->d, o.type).tag;
    return t==DW_TAG_array || t==DW_TAG_pointer;
}

static u64 viewat(ViewWalk *w, i32 which)  // where such a member is
{
    u64 on = w->w->c->kind==VIEW_EACH ? (u64)(w->step-1)*(u64)w->each[which] : w->at;
    return w->same[which].at + on;
}

// One of the clause's expressions, of the node or the item it is at. What is
// but a member, or a member's, is found once: in the others it is as far on.
static DwObj viewpart(ViewWalk *w, Arena *a, i32 which, Str s)
{
    b32    each = w->w->c->kind == VIEW_EACH;
    DwObj  self = each ? *w->of : viewnode(w);
    DwObj *same = &w->same[which];
    if (!w->is[which] && each) {
        DwObj o[2] = {};
        b32   is   = viewsteps(w, *a, s);
        for (i32 i = 0; i<2 && is; i++) {
            DwPath p = viewpath(w, w->of);
            p.index = i;
            o[i] = viewexpr(w->v, a, p, s);
            is   = o[i].type.tag && o[i].mem && !o[i].why.len;
        }
        w->is[which]   = is ? 1 : -1;
        w->each[which] = (i64)(o[1].at - o[0].at);
        *same          = o[0];
    } else if (!w->is[which]) {
        DwObj o = self;
        for (Str rest = s; rest.len && o.type.tag;) {
            Str name = viewcut(&rest, ".");
            b32 in   = dwisstruct(dwbare(w->v->d, o.type).tag) && !viewlet(w->v, w->w->rule, name);
            o = in ? dwmemberof(w->v, &o, name) : DwObj{};
        }
        w->is[which] = o.type.tag && o.mem && !o.why.len ? 1 : -1;
        *same        = o;
        same->at    -= self.at;
    }
    DwObj r = *same;
    r.at = viewat(w, which);
    return w->is[which]>0 ? r : viewexpr(w->v, a, viewpath(w, &self), s);
}

static u64 viewfollow(ViewWalk *w, Arena a, i32 which, Str link)  // from the node it is at
{
    DwDie   node = {};
    Str     why  = {};
    DwInfo *d    = w->v->d;
    if (w->is[which] == 2) {
        DwCur c = {dwmem(w->v, w->at+w->same[which].at, dwasz(d))};
        viewstop(w, c.b.data ? Str{} : dwlost);
        d->work--;
        return dwint(&c, dwasz(d));
    }
    u64 r = viewlink(w->v, &a, viewpart(w, &a, which, link), &node, &why);
    if (w->is[which]==1 && dwbare(d, w->same[which].type).tag==DW_TAG_pointer) {
        w->is[which] = 2;
    }
    viewstop(w, why);
    return r;
}

static void viewpush(ViewWalk *w, u64 at)
{
    if (at && w->depth==VIEW_STACK) {
        viewstop(w, "it is too deep");
    } else if (at) {
        w->stack[w->depth++] = at;
    }
}

// How many bytes there are of a whole number or a pointer in memory, so that
// those that are as far on can be read as that, or 0 if there's more to it.
static i32 viewbytes(DwView *v, Arena a, DwObj *o)
{
    Str why  = {};
    u32 tag  = dwbare(v->d, o->type).tag;
    b32 is   = tag==DW_TAG_base || tag==DW_TAG_enum || tag==DW_TAG_pointer;
    i32 kind = is && o->mem && !o->bits ? dwoperand(v, &a, o, &why).kind : 0;
    i64 n    = dwbytesof(v, o->type);
    is = kind==NUM_INT || kind==NUM_UINT || kind==NUM_POINTER;
    return is && !why.len && n>=1 && n<=8 ? (i32)n : 0;
}

// Go on to the next item, if there is one.
static b32 viewmove(ViewWalk *w, Arena a)
{
    DwView     *v = w->v;
    ViewClause *c = w->w->c;
    while (!w->why.len && (w->w->n<0 || w->step<w->w->n)) {
        b32 begun = w->step++ > 0;
        if (v->d->work < 0) {
            viewstop(w, dwspent);
        } else if (c->kind == VIEW_BASES) {
            Slice<DwField> f = dwfields(v->d, dwbare(v->d, w->w->o.type));
            w->base = {};
            for (; w->field<f.len && w->base.tag!=DW_TAG_inherit; w->field++) {
                w->base = dwdie(v->d, dwbare(v->d, w->w->o.type).u, f[w->field].off);
            }
            if (w->base.tag != DW_TAG_inherit) {
                return 0;
            }
        } else if (c->kind == VIEW_LIST) {
            w->at = begun ? viewfollow(w, a, VIEW_NEXT, c->arg[1]) : w->first;
            if (!w->at || (begun && w->at==w->first)) {
                viewstop(w, w->w->n>0 ? Str("it ends too soon") : Str{});
                return 0;
            } else if (w->at == w->mark) {
                viewstop(w, "it goes in circles");
            }
            w->mark = w->step & (w->step-1) ? w->mark : w->at;
        } else if (c->kind == VIEW_TREE) {
            u64 at = begun ? viewfollow(w, a, VIEW_AFTER, c->arg[2]) : w->first;
            while (at && !w->why.len) {
                viewpush(w, at);
                w->at = at;
                at    = viewfollow(w, a, VIEW_NEXT, c->arg[1]);
            }
            if (!w->depth) {
                viewstop(w, w->w->n>0 ? Str("it ends too soon") : Str{});
                return 0;
            }
            w->at = w->stack[--w->depth];
        } else if (c->kind == VIEW_TRIE) {
            if (begun) {
                Arena t    = a;
                DwObj all  = viewplain(v, &t, viewpart(w, &t, VIEW_NEXT, c->arg[1]));
                DwDie is   = dwbare(v->d, all.type);
                i64   n    = is.tag==DW_TAG_array ? dwdim(v, is, all.dim).count : -1;
                viewstop(w, all.why.len ? all.why : n<0 || n>256 ? Str("it isn't an array of links") : Str{});
                for (i64 i = n; i>0 && !w->why.len; i--) {
                    Arena t2   = t;
                    DwDie node = {};
                    Str   why  = {};
                    u64   at   = viewlink(v, &t2, dwelement(v, &all, i-1), &node, &why);
                    viewstop(w, why);
                    viewpush(w, at);
                }
            } else {
                viewpush(w, w->first);
            }
            if (!w->depth) {
                viewstop(w, w->w->n>0 ? Str("it ends too soon") : Str{});
                return 0;
            }
            w->at = w->stack[--w->depth];
        }
        if (!w->why.len && c->where.data) {
            Arena t   = a;
            Str   why = {};
            b32   yes = 0;
            if (w->size) {
                DwCur n = {dwmem(v, viewat(w, VIEW_WHERE), w->size)};
                yes = dwint(&n, w->size) != 0;
                why = n.b.data ? why : dwlost;
                v->d->work -= !(w->step & 7);
            } else {
                DwObj is = viewpart(w, &t, VIEW_WHERE, c->where);
                yes     = dwtrue(v, &t, &is, &why);
                w->size = w->is[VIEW_WHERE]>0 && !why.len ? viewbytes(v, t, &is) : 0;
            }
            viewstop(w, why);
            if (!yes && !why.len) {
                i64 most = w->size ? (i64)VIEW_SLOTS : 2*VIEW_COUNT;
                viewstop(w, ++w->missed>most ? dwfar : Str{});
                continue;
            }
            w->missed = 0;
        }
        return !w->why.len;
    }
    return 0;
}

static ViewItem viewget(ViewWalk *w, Arena *a)  // the one that it is at
{
    ViewItem    r = {};
    DwView     *v = w->v;
    ViewClause *c = w->w->c;
    i64         i = w->step - 1;
    DwObj      *o = &w->w->o;
    if (c->kind==VIEW_TEXT || c->kind==VIEW_ARRAY) {
        r.value = dwelement(v, o, i);
    } else if (c->kind == VIEW_BASES) {
        r.value = dwmember(v, o, &w->base);
        viewthrough(v, a, &r.value);
    } else if (c->kind == VIEW_BITS) {
        DwDie t    = dwbare(v->d, o->type);
        b32   one  = t.tag == DW_TAG_base;
        i64   bits = 8*dwbytesof(v, one ? t : dwfollow(v->d, &t, DW_AT_type));
        bits = bits<8 ? 8 : bits;
        DwObj e = one ? *o : dwelement(v, o, i/bits);
        u64   u = dwbits(v, &e, &e.why);
        r.value = e.why.len ? e : dwnumber(v, a, OWN_BOOL, u>>(i%bits) & 1);
    } else {
        r.value = viewpart(w, a, VIEW_ITEM, c->item);
        r.keyed = c->key.data != 0;
        r.key   = r.keyed ? viewpart(w, a, VIEW_KEY, c->key) : r.key;
    }
    return r;
}

// How many items there are, as far as they are counted, and why there may be
// more, or null.
static i64 viewcount(DwView *v, Arena *a, ViewShown *w, DwObj *of, Str *more)
{
    *more = {};
    if (w->n>=0 && !w->c->where.data) {
        return w->n;
    }
    ViewWalk k = viewwalk(v, a, w, of);
    i64      n = 0;
    for (; n<VIEW_COUNT && viewmove(&k, *a); n++) {}
    *more = k.why.len ? k.why : n==VIEW_COUNT ? dwfar : Str{};
    return n;
}

// The item with a key, or by its place where there are none, or if no key
// is given. If it is no view with items, *is is 0, and o what stands for it.
static DwObj viewitem(DwView *v, Arena *a, DwObj *o, i64 i, DwObj *key, b32 *is)
{
    *o = viewshown(v, a, *o);
    ViewShown w = viewof(v, a, o);
    *is = w.c && w.c->kind!=VIEW_SHOW && w.c->kind!=VIEW_NTHOF;
    if (!*is) {
        *is = dwaway(w.why);
        return *is ? dwnone({}, w.why) : DwObj{};
    }
    i32 kind = w.c->kind;
    b32 at   = kind==VIEW_TEXT || kind==VIEW_ARRAY || kind==VIEW_BITS || (kind==VIEW_EACH && !w.c->where.data);
    if (at && !w.c->key.data) {
        ViewWalk k = {};
        k.v    = v;
        k.w    = &w;
        k.of   = o;
        k.step = i + 1;
        return i<0 || i>=w.n ? dwnone({}, "it is past the end") : viewget(&k, a).value;
    }
    ViewWalk k    = viewwalk(v, a, &w, o);
    i32      size = 0;  // of the keys that are integers, so that most are
    u64      want = 0;  // passed by for having other bytes
    DwObj    as   = {};
    if (key && w.c->key.data) {  // a number is taken as one of the keys' type first
        ViewWalk one = viewwalk(v, a, &w, o);
        DwObj    has = viewmove(&one, *a) ? viewpart(&one, a, VIEW_KEY, w.c->key) : DwObj{};
        DwDie    of  = dwbare(v->d, dwreferred(v, has).type);
        as  = of.tag==DW_TAG_base ? dwcast(v, a, of, key, 0) : *key;
        key = as.why.len ? key : &as;
    }
    for (i64 n = 0; viewmove(&k, *a); n++) {
        Arena t  = *a;
        b32   it = n == i;
        if (key && w.c->key.data) {
            if (size) {
                DwCur c = {dwmem(v, viewat(&k, VIEW_KEY), size)};
                v->d->work--;
                if (!c.b.data || dwint(&c, size)!=want) {
                    continue;
                }
            }
            Str   why  = {};
            DwObj has  = viewpart(&k, &t, VIEW_KEY, w.c->key);
            DwObj same = dwapply(v, &t, 'e', &has, key);
            it = dwtrue(v, &t, &same, &why) && !why.len;
            if (!n && k.is[VIEW_KEY] > 0) {
                i32   each = viewbytes(v, t, &has);
                DwNum x    = dwoperand(v, &t, &has, &why);
                DwNum y    = dwoperand(v, &t, key, &why);
                if (x.kind==NUM_POINTER && y.kind==NUM_POINTER) {
                    y = dwrepoint(v, y, x.to);
                }
                size = y.kind==NUM_INT || y.kind==NUM_UINT || y.kind==NUM_POINTER ? each : 0;
                want = size ? dwmask((u64)y.u, size) : 0;
            }
        }
        if (it) {
            return viewget(&k, a).value;
        }
    }
    return dwnone({}, v->d->work<0 ? dwfar : k.why.len ? k.why : key && w.c->key.data ? Str("it has no such key")
                                                               : Str("it is past the end"));
}

// What a call of the library's would return, if a view tells: how many items
// there are, the first or the last of them, where they are if in a row, or
// what a pointer or an optional has. The call itself isn't made.
static DwObj viewcall(DwView *v, Arena *a, DwObj o, Str name, b32 arrow)
{
    b32 none = name == "empty";
    b32 back = name == "back";
    o = dwreferred(v, o);
    if (arrow && dwisstruct(dwbare(v->d, o.type).tag)) {
        viewthrough(v, a, &o);  // a smart pointer's
    }
    if (dwbare(v->d, o.type).tag == DW_TAG_pointer) {
        o = dwreferred(v, dwderef(v, &o));
    }
    if (o.why.len) {
        return o;
    } else if (name=="get" || name=="value") {
        b32 say = viewof(v, a, &o).say != 0;
        return viewthrough(v, a, &o) ? o : say ? dwnone({}, dwempty)
                                               : dwbad(a, {}, name, "() can't be called");
    }
    o = viewshown(v, a, o);
    ViewShown w    = viewof(v, a, &o);
    DwDie     t    = dwbare(v->d, o.type);
    Str       more = {};
    i64       n    = w.c                  ? viewcount(v, a, &w, &o, &more)
                   : w.gone               ? w.n
                   : t.tag==DW_TAG_array ? dwdim(v, t, o.dim).count : -1;
    b32 row = w.c ? w.c->kind==VIEW_TEXT || w.c->kind==VIEW_ARRAY : t.tag==DW_TAG_array;
    if (row && (name=="data" || name=="c_str")) {
        Str   why = {};
        DwNum at  = dwoperand(v, a, w.c ? &w.o : &o, &why);
        return why.len ? dwnone({}, why) : dwresult(v, a, at);
    } else if (!(none || back || name=="size" || name=="length" || name=="front")) {
        return dwbad(a, {}, name, "() can't be called");
    } else if (n < 0) {
        return dwaway(w.why) ? dwnone({}, w.why) : dwbad(a, {}, name, "() can't be called");
    } else if (more.len && !(n && (none || name=="front"))) {
        return dwnone({}, more);
    } else if (back || name=="front") {
        b32   is = 0;
        DwObj r  = n ? viewitem(v, a, &o, back ? n-1 : 0, 0, &is) : dwnone({}, dwempty);
        return is || !n ? r : dwelement(v, &o, back ? n-1 : 0);
    }
    return dwnumber(v, a, none ? OWN_BOOL : OWN_UPTR, none ? !n : (u64)n);
}


// Text

// The units of a text before the null one, all if there is none.
static i64 viewlength(Str s, i64 each)
{
    i64 n = 0;
    for (; (n+1)*each <= s.len; n++) {
        u8 any = 0;
        for (i64 k = 0; k < each; k++) any |= s[(iz)(n*each + k)];
        if (!any) break;
    }
    return n;
}

// A text of units of 2 or 4 bytes in UTF-8, or the first of it.
static Str viewutf8(Arena *a, Str s, i64 each, iz most)
{
    if (each == 1) {
        return s;
    }
    Buf b(a, 64);
    for (DwCur c = {s}; c.at+each<=s.len && b.len<=most;) {
        u32 u = (u32)dwint(&c, (i32)each);
        if (each==2 && u>=0xd800 && u<0xdc00 && c.at+2<=s.len) {
            DwCur n = c;
            u32   x = (u32)dwint(&n, 2);
            c = x>=0xdc00 && x<0xe000 ? n : c;
            u = x>=0xdc00 && x<0xe000 ? 0x10000 + ((u-0xd800)<<10) + (x-0xdc00) : u;
        }
        u8 raw[4];
        u = u>0x10ffff || (u>=0xd800 && u<0xe000) ? 0xfffd : u;
        print(&b, Str{raw, utf8encode(raw, (i32)u)});
    }
    return finish(&b);
}

// The size of the units of a type's text, if its values are for text: 1, 2
// or 4, else 0.
static i64 viewunits(DwView *v, DwDie type)
{
    DwDie t  = dwbare(v->d, type);
    i64   as = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    i64   n  = as ? dwbytesof(v, t) : 0;
    b32   is = as==DW_ATE_utf || (n>1 && dwname(v->d, t)=="wchar_t");
    return dwisbyte(v, t) ? 1 : is && (n==2 || n==4) ? n : 0;
}

// The text that something is: an array's or a pointer's up to a null, or
// that of its view, or of a slice's.
static b32 viewtext(DwView *v, Arena *a, DwObj *of, Str *text)
{
    DwObj     o     = viewshown(v, a, *of);
    ViewShown w     = viewof(v, a, &o);
    b32       own   = !o.mem && o.type.off>=v->d->made &&  // one written in an expression
                      dwbare(v->d, o.type).tag==DW_TAG_array;
    b32       whole = own || (w.c && w.c->kind==VIEW_TEXT);
    i64       n     = own ? o.bytes.len-1 : w.n;
    o = whole && !own ? viewplain(v, a, w.o) : o;
    DwDie t = dwbare(v->d, o.type);
    if (dwisstruct(t.tag)) {
        DwSlice s = dwslice(v, *a, &o);
        *text = s.all;
        return s.ok && dwisbyte(v, s.type);
    } else if (t.tag!=DW_TAG_array && t.tag!=DW_TAG_pointer) {
        return 0;
    }
    i64 each = viewunits(v, dwfollow(v->d, &t, DW_AT_type));
    Str why  = {};
    Str s    = {};
    if (!each) {
        return 0;
    } else if (t.tag == DW_TAG_array) {
        i64 count = dwdim(v, t, o.dim).count;
        s = dwload(v, &o, (whole && n<count ? n : count)*each, &why);
    } else {
        u64 at = dwbits(v, &o, &why);
        s = why.len ? s : whole ? dwmem(v, at, n*each) : dwmem(v, at, 0).data ? cuthead(v->mem, (iz)at) : s;
        why = why.len || s.data ? why : dwlost;
    }
    s = whole ? s : takehead(s, (iz)(viewlength(s, each)*each));
    *text = why.len ? Str{} : viewutf8(a, s, each, 1<<16);
    return !why.len;
}

static void viewsay(DwView *v, Arena a, Buf *b, DwObj *o, ViewShown *w, i32 deep)
{
    DwPath p = {};
    p.self = p.of = o;
    p.rule = w->rule;
    Str rest = w->say->arg[0];
    for (Str s; (s = viewpiece(b, &rest)).data;) {
        Arena  t = a;
        DwObj  x = viewexpr(v, &t, p, s);
        DwPath q = p;
        q.s = s;
        DwType is = x.why.len && !x.type.tag ? dwtyped(v, &t, &q) : DwType{};
        if (is.ok) {
            dwtypename(v, b, is.type);
        } else if (x.why.len) {
            putbyte(b, '<');
            print(b, x.why);
            putbyte(b, '>');
        } else {
            dwvalue(v, t, b, &x, deep);
        }
    }
}

// Print what something holds by its view, if it has one.
static b32 viewvalue(DwView *v, Arena a, Buf *b, DwObj *o, i32 deep)
{
    if (v->deep >= DW_DEEP) {
        putbyte(b, '<');
        print(b, dwtoodeep);
        putbyte(b, '>');
        return 1;
    }
    ViewShown   w   = viewof(v, &a, o);
    ViewClause *c   = w.c;
    b32         top = !deep || v->via;
    v->via = 0;
    if (w.say) {
        v->deep++;
        viewsay(v, a, b, o, &w, deep);
        v->deep--;
        return 1;
    } else if (w.gone) {
        putbyte(b, '[');
        print(b, w.n);
        print(b, "] ");
        print(b, w.why);
        return 1;
    } else if (!c) {
        return 0;
    } else if (c->kind==VIEW_SHOW || c->kind==VIEW_NTHOF) {
        v->deep++;
        dwvalue(v, a, b, &w.o, deep);
        v->deep--;
        return 1;
    } else if (c->kind == VIEW_TEXT) {
        DwDie t    = dwbare(v->d, viewplain(v, &a, w.o).type);
        i64   each = dwbytesof(v, dwfollow(v->d, &t, DW_AT_type));
        iz    most = dwlong(v, DW_STRING);
        Str   why  = {};
        i64   n    = w.n<most+8 ? w.n : most+8;
        DwObj x    = viewplain(v, &a, w.o);
        if (t.tag == DW_TAG_pointer) {
            u64 at = dwbits(v, &x, &why);
            x.bytes = n ? dwmem(v, at, n*each) : Str{};
        } else {
            x.bytes = dwload(v, &x, n*each, &why);
        }
        if (why.len) {
            print(b, why);
        } else {
            dwquote(b, viewutf8(&a, x.bytes, each, most), most, n==w.n);
        }
        return 1;
    }
    b32 all  = c->kind == VIEW_BASES;
    b32 more = 0;
    i64 n    = 0;
    {
        Arena t   = a;
        Str   why = {};
        n    = viewcount(v, &t, &w, o, &why);
        more = why.len != 0;
    }
    if (top && (n || more) && !all) {
        putbyte(b, '[');
        print(b, n);
        print(b, more ? Str("+] ") : Str("] "));
    }
    ViewWalk k = viewwalk(v, &a, &w, o);
    if (c->kind == VIEW_BITS) {
        for (i64 i = 0; i<n && !k.why.len; i++) {
            Arena t = a;
            if (i == (v->most ? v->most : 64)) {
                print(b, "...");
                break;
            }
            viewmove(&k, t);
            Str   why = {};
            DwObj e   = viewget(&k, &t).value;
            u8    bit = (u8)('0' + dwbits(v, &e, &why));
            print(b, why.len ? Str{} : Str{&bit, 1});
            viewstop(&k, why);
        }
        print(b, n ? k.why : Str("{}"));
        return 1;
    }
    putbyte(b, all ? '(' : '{');
    i64 i = 0;
    for (; viewmove(&k, a); i++) {
        Arena t = a;
        print(b, i ? Str(", ") : Str{});
        if (b->len>dwlong(v, DW_VALUE) || i==dwmany(v)) {
            print(b, "...");
            break;
        }
        ViewItem e = viewget(&k, &t);
        if (e.keyed) {
            dwvalue(v, t, b, &e.key, deep+1);
            print(b, ": ");
        }
        dwvalue(v, t, b, &e.value, deep+1);
    }
    if (k.why.len) {
        print(b, i ? Str(", <") : Str("<"));
        print(b, k.why);
        putbyte(b, '>');
    }
    putbyte(b, all ? ')' : '}');
    return 1;
}

// The nth of a template's arguments as its name has it, null if it has none.
static Str viewargtext(Str name, i32 nth)
{
    iz  beg = find(name, "<") + 1;
    i32 in  = beg > 0;  // how deep in brackets
    for (iz i = beg; i<name.len && in; i++) {
        u8  c     = name[i];
        b32 arrow = c=='>' && name[i-1]=='-';
        if (c=='"' || c=='\'') {
            for (i++; i<name.len && name[i]!=c; i += 1 + (name[i]=='\\')) {}
        } else if (in==1 && (c==',' || (c=='>' && !arrow))) {
            if (!nth--) {
                return trim(takehead(cuthead(name, beg), i-beg));
            }
            beg = i + 1;
        }
        in += cpin("<([{", c) ? 1 : cpin(">)]}", c) && !arrow ? -1 : 0;
    }
    return {};
}

// A template's name with only the arguments that aren't what they would be
// anyway, or what a rule calls it.
static b32 viewtypename(DwView *v, Buf *b, DwDie t, i32 deep)
{
    if (!dwisstruct(t.tag) || deep>8 || b->len>DW_VALUE) {
        return 0;
    }
    ViewRule *r = viewrule(v, t);
    for (i32 i = r ? r->first : 0; r && i<r->end; i++) {
        if (v->rules->clauses[i].kind == VIEW_NAME) {
            print(b, v->rules->clauses[i].arg[0]);
            return 1;
        }
    }
    Str name = dwname(v->d, t);
    iz  n    = find(name, "<");
    if (n<=0 || name[0]=='(') {
        return 0;
    }
    DwKids in[2] = {dwkids(v->d, &t)};
    b32    some  = 0;  // one that is but declared has its arguments in its name alone
    for (DwDie e; !some && (e = dwkid(v->d, &in[0])).tag;) {
        in[1] = dwkids(v->d, &e);
        e     = e.tag==DW_TAG_argpack ? dwkid(v->d, &in[1]) : e;
        some  = e.tag==DW_TAG_typearg || e.tag==DW_TAG_valuearg || e.tag==DW_TAG_tmplarg;
    }
    if (!some) {
        return 0;
    }
    print(b, utf8head(takehead(name, n), DW_VALUE));
    putbyte(b, '<');
    in[0] = dwkids(v->d, &t);
    i32    level = 0;
    b32    any   = 0;
    i32    nth   = -1;
    while (level>=0 && b->len<=DW_VALUE) {
        static u64 const want[] = {DW_AT_type, DW_AT_dflt, DW_AT_value};
        DwDie e     = dwkid(v->d, &in[level]);
        DwVal at[3] = {};
        if (e.tag==DW_TAG_argpack && !level) {
            in[++level] = dwkids(v->d, &e);
            continue;
        } else if (e.tag!=DW_TAG_typearg && e.tag!=DW_TAG_valuearg && e.tag!=DW_TAG_tmplarg) {
            level -= !e.tag || any ? 1 : 0;
            continue;
        }
        nth++;
        dwattrs(v->d, &e, want, at, 3);
        if (at[1].form) {
            continue;
        }
        DwDie of = dwref(v->d, e.u, at[0]);
        print(b, any ? Str(", ") : Str{});
        any = 1;
        if (e.tag == DW_TAG_tmplarg) {
            DwVal is = dwattr(v->d, &e, DW_AT_tmplname);
            print(b, utf8head(dwtext(&v->d->in, e.u->strbase, is), DW_VALUE));
        } else if (e.tag == DW_TAG_typearg) {
            dwtypename(v, b, of, 0, deep+1);
        } else if (!at[2].form || dwbare(v->d, of).tag==DW_TAG_memberptr || !fits(&v->tmp, 80<<10)) {
            Str said = viewargtext(name, nth);  // of an object, or an address, &x
            print(b, said.len ? utf8head(said, DW_VALUE) : Str("..."));
        } else {
            Arena was = v->tmp;
            Arena a   = carve(&v->tmp, (v->tmp.end - v->tmp.beg)/2);
            DwObj x   = dwargvalue(v, &a, e);
            dwvalue(v, a, b, &x, 2);
            v->tmp = was;
        }
    }
    print(b, b->len>DW_VALUE ? Str("...>") : Str(">"));
    return 1;
}


// Formats: what may follow an expression after a comma
//
//     ,x ,d ,b    numbers in hexadecimal, decimal, binary
//     ,c ,s       a number as a character, a pointer as one to text
//     ,12 ,[n]    so many of what a pointer is to, as an array
//     ,!          as it is, whatever the rules say

static void viewformat(DwView *v, Arena *a, DwPath *p, DwObj *o)
{
    i32 radix = o->radix;
    for (; dwtake(p, ','); o->radix = radix) {
        u8  c   = dwpeek(p);
        Str why = o->why;
        i64 n   = -1;
        if (c == '!') {
            p->i++;
            *o = dwreferred(v, *o);
            o->raw = 1;
            continue;
        } else if (c=='[' || digit(c)) {
            p->i += c == '[';
            DwObj x = dwexpr(v, a, p, 2);
            DwNum k = dwoperand(v, a, &x, &why);
            n   = k.kind==NUM_FLOAT ? -1 : (i64)k.u;
            why = why.len ? why : n<0 || n>v->mem.len ? Str("its count can't be right") : o->why;
            if (c=='[' && !dwtake(p, ']')) {
                why = "it lacks a ]";
            }
        } else {
            Str w = dwword(p);
            i32 k = w=="x" || w=="h" ? 16 : w=="d" ? 10 : w=="b" ? 2 : w=="s" ? 1 : w=="c" ? 3 : 0;
            if (k!=1 && k!=3) {
                radix  = k ? k : radix;
                o->why = k ? o->why : Str("there is no such format");
                continue;
            } else if (k==3 && !why.len) {
                *o = dwcast(v, a, dwentry(v->d, v->d->own[OWN_CHAR]), o, 0);
                continue;
            }
        }
        DwNum at = why.len ? DwNum{} : dwoperand(v, a, o, &why);
        if (why.len || at.kind!=NUM_POINTER) {
            *o = dwnone({}, why.len ? why : Str("it isn't a pointer"));
            continue;
        }
        DwDie to = at.to;
        if (n < 0) {  // text
            i64 each = viewunits(v, to);
            to = each>1 ? to : dwentry(v->d, v->d->own[OWN_CHAR]);
            *o = dwmade(a, dwpointerto(v->d, to), at.u);
        } else {
            DwObj r = {dwarrayof(v->d, to, n)};
            r.mem = 1;
            r.at  = (u64)at.u;
            r.why = !to.tag     ? Str("the size of what it points to isn't known") :
                    !r.type.tag ? Str("it is too much") : !at.u && n ? dwnull : Str{};
            *o = r;
        }
    }
}
