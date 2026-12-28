// demangle.cpp: a C++ type's name from its type_info's (Itanium ABI, 5.1.5)
//
// Types as one would write them: "const char *", "void (*)(int)",
// "std::runtime_error", "(anonymous namespace)::Foo", "main::Local". What
// nobody writes is left out: libc++'s inline namespaces, and the defaults of
// a string. A function's name appears only around a type of its own, without
// its parameters. What this can't read stays as it is.
//
// This is free and unencumbered software released into the public domain.

enum : i64 { DM_ROOM = 1<<20 };  // bytes of text for one name: substitutions could grow
                                 // it without end
enum : i32 { DM_DEEP = 100 };    // of types in types

enum : u8 { DM_PLAIN, DM_FUNCTION, DM_ARRAY, DM_POINTER };

struct Dm {   // a type: what goes before a declarator, and what after it, as
    Str l;    // in "void (*" and ")(int)"
    Str r;
    u8  kind;
};

struct Demangler {
    Arena    *a;
    Str       s;
    iz        at;
    b32       bad;
    i32       depth;
    i64       room;  // of DM_ROOM, still
    Slice<Dm> subs;  // that it may refer to again, by S_,
    Slice<Dm> args;  //   and by T_
};

static Dm dmtype(Demangler *);
static Dm dmname(Demangler *, b32 *istemplate);

static Str dmcat(Demangler *d, Str a, Str b, Str c = {})
{
    iz len = a.len + b.len + c.len;
    d->room -= len + 16;
    if (d->room < 0) {
        d->bad = 1;
        return {};
    }
    Str r = {allocbytes(d->a, len), len};
    copybytes(r.data,             a.data, a.len);
    copybytes(r.data+a.len,       b.data, b.len);
    copybytes(r.data+a.len+b.len, c.data, c.len);
    return r;
}

static Slice<Dm> dmpush(Demangler *d, Slice<Dm> to, Dm t)
{
    d->room -= 4*(iz)sizeof(Dm);
    d->bad  |= d->room < 0;
    return d->bad ? to : push(d->a, to, t);
}

static void dmremember(Demangler *d, Dm t)
{
    d->subs = dmpush(d, d->subs, t);
}

static u8 dmpeek(Demangler *d, iz ahead = 0)
{
    return d->at+ahead<d->s.len ? d->s[d->at+ahead] : (u8)0;
}

static b32 dmeat(Demangler *d, Str s)
{
    b32 r = startswith(cuthead(d->s, d->at), s);
    d->at += r ? s.len : 0;
    return r;
}

static Str dmdigits(Demangler *d)
{
    iz beg = d->at;
    for (; digit(dmpeek(d)); d->at++) {}
    return takehead(cuthead(d->s, beg), d->at-beg);
}

static Str dmwhole(Demangler *d, Dm t)
{
    return t.r.len ? dmcat(d, t.l, t.r) : t.l;
}

// The rest of S_, S0_, ... or of T_, T0_, ...: one of those before.
static Dm dmpast(Demangler *d, Slice<Dm> from, i32 base)
{
    iz i = 0;
    if (dmpeek(d) != '_') {
        for (u8 c; (c = dmpeek(d)) && c!='_'; d->at++) {
            i32 v = digit(c) ? c-'0' : c>='A' && c<='Z' ? c-'A'+10 : 99;
            if (v>=base || i>1<<20) {
                d->bad = 1;
                return {};
            }
            i = i*base + v;
        }
        i++;
    }
    if (!dmeat(d, "_") || i>=from.len) {
        d->bad = 1;
        return {};
    }
    return from[i];
}

static Str dmsource(Demangler *d)  // a name with its length before it
{
    Str r = {};
    do {
        Int n = parseint(dmdigits(d));
        if (!n.ok || n.val>d->s.len-d->at) {
            d->bad = 1;
            return {};
        }
        r      = r.data ? r : takehead(cuthead(d->s, d->at), (iz)n.val);
        d->at += (iz)n.val;
    } while (dmeat(d, "B"));  // an ABI tag, which isn't shown
    return startswith(r, "_GLOBAL__N") ? Str("(anonymous namespace)") : r;
}

// A template's argument that is a value, past its L.
static Str dmliteral(Demangler *d)
{
    Str r = {};
    if (dmeat(d, "_Z")) {
        r = dmcat(d, "&", dmwhole(d, dmname(d, 0)));
        while (!d->bad && !dmeat(d, "E")) {
            dmtype(d);
        }
        return r;
    }
    u8  c     = dmpeek(d);
    Str type  = dmwhole(d, dmtype(d));
    Str minus = dmeat(d, "n") ? Str("-") : Str("");
    Str v     = dmdigits(d);
    switch (c) {
    case 'b':
        r = v==Str("1") ? Str("true") : Str("false");
        break;
    case 'i': case 'l': case 'x': case 's':
        r = dmcat(d, minus, v);
        break;
    case 'j': case 'm': case 'y': case 't': case 'h':
        r = v;
        break;
    default:
        r = dmcat(d, dmcat(d, "(", type, ")"), minus, v);
    }
    d->bad |= !dmeat(d, "E");
    return r;
}

// A list of template arguments, up to its E.
static Str dmargs(Demangler *d, Slice<Dm> *list)
{
    Str r = {};
    d->bad |= d->depth++ > DM_DEEP;
    for (i32 n = 0; !d->bad && !dmeat(d, "E"); n++) {
        Dm t = {};
        if (dmeat(d, "J")) {  // a pack
            t.l = dmargs(d, 0);
            if (!t.l.len) {
                n--;
                continue;
            }
        } else if (dmeat(d, "L")) {
            t.l = dmliteral(d);
        } else if (dmpeek(d) == 'X') {
            d->bad = 1;  // an expression
        } else {
            t = dmtype(d);
        }
        if (list) {
            *list = dmpush(d, *list, t);
        }
        r = dmcat(d, r, n ? Str(", ") : Str(""), dmwhole(d, t));
    }
    d->depth--;
    return r;
}

static Str dmtemplate(Demangler *d, Str name)
{
    Slice<Dm> args = {};
    Str       list = dmargs(d, &args);
    d->args = args;
    if (name == "std::basic_string") {  // of the usual kind
        if (list == "char, std::char_traits<char>, std::allocator<char>") {
            return "std::string";
        } else if (list == "wchar_t, std::char_traits<wchar_t>, std::allocator<wchar_t>") {
            return "std::wstring";
        }
    }
    return dmcat(d, name, dmcat(d, "<", list, ">"));
}

static Str dmoperator(Demangler *d)
{
    static struct { Str code; Str name; } const ops[] = {
        {"nw", "new"}, {"na", "new[]"}, {"dl", "delete"}, {"da", "delete[]"}, {"ps", "+"},
        {"ng", "-"},   {"ad", "&"},     {"de", "*"},      {"co", "~"},        {"pl", "+"},
        {"mi", "-"},   {"ml", "*"},     {"dv", "/"},      {"rm", "%"},        {"an", "&"},
        {"or", "|"},   {"eo", "^"},     {"aS", "="},      {"pL", "+="},       {"mI", "-="},
        {"mL", "*="},  {"dV", "/="},    {"rM", "%="},     {"aN", "&="},       {"oR", "|="},
        {"eO", "^="},  {"ls", "<<"},    {"rs", ">>"},     {"lS", "<<="},      {"rS", ">>="},
        {"eq", "=="},  {"ne", "!="},    {"lt", "<"},      {"gt", ">"},        {"le", "<="},
        {"ge", ">="},  {"ss", "<=>"},   {"nt", "!"},      {"aa", "&&"},       {"oo", "||"},
        {"pp", "++"},  {"mm", "--"},    {"cm", ","},      {"pm", "->*"},      {"pt", "->"},
        {"cl", "()"},  {"ix", "[]"},
    };
    for (iz i = 0; i < countof(ops); i++) {
        if (dmeat(d, ops[i].code)) {
            return dmcat(d, "operator", ops[i].name);
        }
    }
    if (dmeat(d, "cv")) {
        return dmcat(d, "operator ", dmwhole(d, dmtype(d)));
    }
    d->bad = 1;
    return {};
}

static Str dmunqualified(Demangler *d, Str scope)
{
    dmeat(d, "L");  // it has internal linkage
    u8 c = dmpeek(d);
    if (c>='1' && c<='9') {
        return dmsource(d);
    } else if (dmeat(d, "Ut")) {
        dmdigits(d);
        d->bad |= !dmeat(d, "_");
        return "(unnamed)";
    } else if (dmeat(d, "Ul")) {
        dmargs(d, 0);
        dmdigits(d);
        d->bad |= !dmeat(d, "_");
        return "(lambda)";
    } else if ((c=='C' || c=='D') && dmpeek(d, 1)>='0' && dmpeek(d, 1)<='5') {
        d->at += 2;  // a constructor or a destructor: its class's name
        iz beg = scope.len;
        for (; beg && scope[beg-1]!=':'; beg--) {}
        Str name = cuthead(scope, beg);
        return c=='D' ? dmcat(d, "~", name) : name;
    }
    return dmoperator(d);
}

static Str dmscoped(Demangler *d, Str scope, Str name)
{
    b32 inner = scope=="std" && startswith(name, "__") && name.len>2 && digit(name[2]);
    if (inner) {
        return scope;  // libc++'s std::__2
    }
    return scope.len ? dmcat(d, dmcat(d, scope, "::"), name) : name;
}

// One of the abbreviations after an S, or null data.
static Str dmabbreviated(Demangler *d)
{
    static struct { Str code; Str name; } const all[] = {
        {"t", "std"},          {"a", "std::allocator"}, {"b", "std::basic_string"},
        {"s", "std::string"},  {"i", "std::istream"},   {"o", "std::ostream"},
        {"d", "std::iostream"},
    };
    for (iz i = 0; i < countof(all); i++) {
        if (dmeat(d, all[i].code)) {
            return all[i].name;
        }
    }
    return {};
}

static Str dmnested(Demangler *d, b32 *istemplate)  // past its N
{
    Str scope = {};
    while (dmeat(d, "K") || dmeat(d, "V") || dmeat(d, "r")) {}
    if (!dmeat(d, "R")) {
        dmeat(d, "O");
    }
    while (!d->bad && !dmeat(d, "E")) {
        b32 args = 0;
        b32 past = 0;
        if (dmeat(d, "S")) {
            Str s = dmabbreviated(d);
            past  = 1;
            scope = s.data ? s : dmwhole(d, dmpast(d, d->subs, 36));
        } else if (dmeat(d, "T")) {
            scope = dmwhole(d, dmpast(d, d->args, 36));
        } else if (dmeat(d, "I")) {
            scope = dmtemplate(d, scope);
            args  = 1;
        } else {
            scope = dmscoped(d, scope, dmunqualified(d, scope));
        }
        *istemplate = args;
        if (!past && dmpeek(d)!='E') {
            dmremember(d, {scope, {}, 0});
        }
    }
    return scope;
}

static Str dmlocal(Demangler *d, b32 *istemplate)  // in a function, past its Z
{
    b32 args = 0;
    Str r    = dmname(d, &args).l;
    while (!d->bad && !dmeat(d, "E")) {
        dmtype(d);  // of its parameters, as one may be referred to
    }
    *istemplate = 0;
    if (!dmeat(d, "s")) {
        if (dmeat(d, "d")) {
            dmdigits(d);
            dmeat(d, "_");
        }
        r = dmcat(d, r, "::", dmname(d, istemplate).l);
    }
    if (dmeat(d, "__")) {  // which one of that name
        dmdigits(d);
        dmeat(d, "_");
    } else if (dmpeek(d)=='_' && digit(dmpeek(d, 1))) {
        d->at += 2;
    }
    return r;
}

static Dm dmname(Demangler *d, b32 *istemplate)
{
    Dm  r    = {};
    b32 args = 0;
    if (d->bad || d->depth>DM_DEEP) {
        d->bad = 1;
        return r;
    }
    d->depth++;
    if (dmeat(d, "N")) {
        r.l = dmnested(d, &args);
    } else if (dmeat(d, "Z")) {
        r.l = dmlocal(d, &args);
    } else {
        b32 past = dmpeek(d)=='S' && dmpeek(d, 1)!='t';
        if (past) {
            d->at++;
            Str s = dmabbreviated(d);
            r.l = s.data ? s : dmwhole(d, dmpast(d, d->subs, 36));
        } else {
            Str scope = dmeat(d, "St") ? Str("std") : Str{};
            r.l = dmscoped(d, scope, dmunqualified(d, scope));
        }
        if (dmpeek(d) == 'I') {
            if (!past) {
                dmremember(d, r);
            }
            d->at++;
            r.l  = dmtemplate(d, r.l);
            args = 1;
        }
    }
    if (istemplate) {
        *istemplate = args;
    }
    d->depth--;
    return r;
}

static Str dmbuiltin(Demangler *d)
{
    static struct { Str code; Str name; } const types[] = {
        {"v", "void"},               {"w", "wchar_t"},        {"b", "bool"},
        {"c", "char"},               {"a", "signed char"},    {"h", "unsigned char"},
        {"s", "short"},              {"t", "unsigned short"}, {"i", "int"},
        {"j", "unsigned int"},       {"l", "long"},           {"m", "unsigned long"},
        {"x", "long long"},          {"y", "unsigned long long"},
        {"n", "__int128"},           {"o", "unsigned __int128"},
        {"f", "float"},              {"d", "double"},         {"e", "long double"},
        {"g", "__float128"},         {"z", "..."},            {"Di", "char32_t"},
        {"Ds", "char16_t"},          {"Du", "char8_t"},       {"Dn", "std::nullptr_t"},
        {"Da", "auto"},              {"Dh", "__fp16"},        {"DF16_", "_Float16"},
    };
    for (iz i = 0; i < countof(types); i++) {
        if (dmeat(d, types[i].code)) {
            return types[i].name;
        }
    }
    return dmeat(d, "u") ? dmsource(d) : Str{};
}

static Str dmspaced(Demangler *d, Str l)  // for a * after it
{
    u8  c     = l.len ? l[l.len-1] : (u8)' ';
    b32 tight = c=='*' || c=='&' || c=='(' || c==' ';
    return tight ? l : dmcat(d, l, " ");
}

// A pointer to a type, or a reference, which goes around a function's or an
// array's.
static Dm dmpointer(Demangler *d, Dm to, Str mark)
{
    b32 wrap = to.kind==DM_FUNCTION || to.kind==DM_ARRAY;
    Dm  r    = {};
    r.l    = dmcat(d, dmspaced(d, to.l), wrap ? Str("(") : Str(""), mark);
    r.r    = wrap ? dmcat(d, ")", to.r) : to.r;
    r.kind = DM_POINTER;
    return r;
}

static Dm dmqualified(Demangler *d)
{
    b32 t = dmeat(d, "r");
    b32 v = dmeat(d, "V");
    b32 k = dmeat(d, "K");
    Dm  r = dmtype(d);
    Str q = k&&v ? Str("const volatile") : k ? Str("const") : v ? Str("volatile") : Str("");
    q   = !t ? q : q.len ? dmcat(d, q, " restrict") : Str("restrict");
    r.l = r.kind==DM_POINTER ? dmcat(d, r.l, q) : dmcat(d, q, " ", r.l);
    return r;
}

// Whether a function's type is next, with what its this points to first.
static b32 dmisfunction(Demangler *d)
{
    i32 i = 0;
    for (; dmpeek(d, i)=='r' || dmpeek(d, i)=='V' || dmpeek(d, i)=='K'; i++) {}
    return dmpeek(d, i)=='F' || (dmpeek(d, i)=='D' && dmpeek(d, i+1)=='o');
}

static Dm dmfunction(Demangler *d)
{
    dmeat(d, "r");
    b32 isvolatile = dmeat(d, "V");
    b32 isconst    = dmeat(d, "K");
    b32 quiet = dmeat(d, "Do");
    d->bad |= !dmeat(d, "F");
    dmeat(d, "Y");
    Dm  gives = dmtype(d);
    Str args  = {};
    Str ref   = {};
    for (i32 n = 0; !d->bad && !ref.len && !dmeat(d, "E"); n++) {
        if (dmeat(d, "RE")) {
            ref = " &";
        } else if (dmeat(d, "OE")) {
            ref = " &&";
        } else {
            Str t = dmwhole(d, dmtype(d));
            args = !n && t=="void" ? args : dmcat(d, args, n ? Str(", ") : Str(""), t);
        }
    }
    ref = dmcat(d, isconst ? Str(" const") : Str(""), isvolatile ? Str(" volatile") : Str(""), ref);
    ref = quiet ? dmcat(d, ref, " noexcept") : ref;
    Dm r = {};
    r.l    = dmspaced(d, gives.l);
    r.r    = dmcat(d, dmcat(d, "(", args, ")"), ref, gives.r);
    r.kind = DM_FUNCTION;
    return r;
}

static Dm dmtype(Demangler *d)
{
    Dm r = {};
    if (d->bad || d->depth>DM_DEEP) {
        d->bad = 1;
        return r;
    }
    d->depth++;
    u8  c    = dmpeek(d);
    r.l = dmbuiltin(d);
    if (r.l.data) {
        d->depth--;
        return r;
    }
    b32 past = 0;  // a type from before isn't remembered again
    if (dmisfunction(d)) {
        r = dmfunction(d);
    } else if (c=='K' || c=='V' || c=='r') {
        r = dmqualified(d);
    } else if (dmeat(d, "P")) {
        r = dmpointer(d, dmtype(d), "*");
    } else if (dmeat(d, "R")) {
        r = dmpointer(d, dmtype(d), "&");
    } else if (dmeat(d, "O")) {
        r = dmpointer(d, dmtype(d), "&&");
    } else if (c=='F' || (c=='D' && dmpeek(d, 1)=='o')) {
        r = dmfunction(d);
    } else if (dmeat(d, "A")) {
        Str n = dmdigits(d);
        d->bad |= !dmeat(d, "_");
        Dm of = dmtype(d);
        r.l    = dmspaced(d, of.l);
        r.r    = dmcat(d, dmcat(d, "[", n, "]"), of.r);
        r.kind = DM_ARRAY;
    } else if (dmeat(d, "M")) {
        Str of = dmwhole(d, dmtype(d));
        Dm  to = dmtype(d);
        r = dmpointer(d, to, dmcat(d, of, "::*"));
    } else if (dmeat(d, "T")) {
        r = dmpast(d, d->args, 10);
    } else if (dmeat(d, "Dp")) {
        r    = dmtype(d);
        past = 1;
    } else if (c=='S' && dmpeek(d, 1)!='t') {
        iz  back = d->at++;
        Str s    = dmabbreviated(d);
        r.l  = s;
        r    = s.data ? r : dmpast(d, d->subs, 36);
        past = dmpeek(d) != 'I';
        if (!past) {
            d->at = back;
            r     = dmname(d, 0);
        }
    } else {
        r = dmname(d, 0);
    }
    if (!past) {
        dmremember(d, r);
    }
    d->depth--;
    return r;
}

// The type that a type_info's name spells, else that as it is.
static Str demangled(Arena *a, Str s)
{
    Demangler d = {};
    d.a    = a;
    d.s    = s;
    d.at   = s.len && s[0]=='*';  // GCC's mark of a local type
    d.room = fits(a, 2*DM_ROOM) ? (i64)DM_ROOM : 0;
    Str r = dmwhole(&d, dmtype(&d));
    return d.bad || d.at!=s.len ? s : r;
}
