// Variables of a WebAssembly module's functions
//
// What a stopped call's variables are and hold, by the module's DWARF
// (.debug_info, versions 2 to 5). A compiler keeps a variable on the
// shadow stack, in the module's memory, or in Wasm's own locals, or when
// it optimizes in pieces, for a part of the code alone, or nowhere. It
// also says which calls it put inline, within the functions that made
// them.
//
// dwindex reads a module once: its functions and the calls inlined in
// them, by their code, and its global variables. What a call holds is then
// read as it is asked for (DwView). A variable, or what is in one, has a
// path, as the user's watches do: s.len, p->next, a[3], *p. A listing of
// all (dwlistvars), of a source's globals (dwlistglobals), or of a path's
// (dwlistpath), opens those it is told to.
//
// Free of os_*, as lineinfo.cpp is, whose readers it uses, and as wary:
// what it reads came with a module, and may lie. So entries are read by
// offset, with a count of what may be read in all (DwInfo.work), and
// whatever makes no sense is none.
//
// This is free and unencumbered software released into the public domain.

typedef __int128          i128;
typedef unsigned __int128 u128;

enum : i64 {
    DW_WORK = (i64)1 << 25,  // attributes read for the index, at most,
    DW_LOOK = (i64)1 << 20,  // and for a listing
};

enum : iz {
    DW_DEEP   = 64,           // entries within one another, inlined calls,
    DW_UNITS  = (iz)1 << 16,
    DW_CALLS  = (iz)1 << 20,
    DW_NAME   = 256,          // bytes of a name that a path may have
    DW_VALUE  = 200,          // bytes of a value's text, more or less,
    DW_STRING = 160,          // and of a string's
    DW_LEVEL  = 50,           // rows shown of a level, unless more are asked for,
    DW_ROWS   = 2000,         // and in all,
    DW_BYTES  = (iz)1 << 18,  // of so many bytes
    DW_VARS   = 1000,         // variables in scope
    DW_PIECES = 4096,         // bytes of a variable put together from pieces
    DW_ENUMS  = 256,          // enumerators kept that were found (a power of two)
};

enum : u32 {
    DW_TAG_array     = 0x01, DW_TAG_class     = 0x02, DW_TAG_enum      = 0x04,
    DW_TAG_param     = 0x05, DW_TAG_block     = 0x0b, DW_TAG_member    = 0x0d,
    DW_TAG_pointer   = 0x0f, DW_TAG_reference = 0x10, DW_TAG_struct    = 0x13,
    DW_TAG_functype  = 0x15, DW_TAG_typedef   = 0x16, DW_TAG_union     = 0x17,
    DW_TAG_varargs   = 0x18, DW_TAG_variant   = 0x19, DW_TAG_inherit   = 0x1c, DW_TAG_inlined   = 0x1d,
    DW_TAG_memberptr = 0x1f, DW_TAG_subrange  = 0x21, DW_TAG_base      = 0x24,
    DW_TAG_const     = 0x26, DW_TAG_enumerator = 0x28, DW_TAG_function = 0x2e,
    DW_TAG_variants  = 0x33, DW_TAG_variable  = 0x34, DW_TAG_volatile  = 0x35,
    DW_TAG_restrict  = 0x37, DW_TAG_namespace = 0x39, DW_TAG_unknown   = 0x3b,
    DW_TAG_unit      = 0x11,
    DW_TAG_typearg   = 0x2f, DW_TAG_valuearg  = 0x30, DW_TAG_argpack   = 0x4107,
    DW_TAG_tmplarg   = 0x4106,
    DW_TAG_rvalue    = 0x42,
    DW_TAG_atomic    = 0x47,
};

enum : u64 {
    DW_AT_location   = 0x02, DW_AT_name       = 0x03, DW_AT_size       = 0x0b,
    DW_AT_bitoffset  = 0x0c, DW_AT_bitsize    = 0x0d, DW_AT_lines      = 0x10,
    DW_AT_low        = 0x11, DW_AT_high       = 0x12, DW_AT_discr      = 0x15,
    DW_AT_discrvalue = 0x16, DW_AT_value      = 0x1c, DW_AT_lower      = 0x22,
    DW_AT_upper      = 0x2f, DW_AT_origin     = 0x31, DW_AT_artificial = 0x34,
    DW_AT_count      = 0x37, DW_AT_member     = 0x38, DW_AT_declfile   = 0x3a,
    DW_AT_declline   = 0x3b, DW_AT_declared   = 0x3c,
    DW_AT_encoding   = 0x3e, DW_AT_external   = 0x3f, DW_AT_frame      = 0x40,
    DW_AT_spec       = 0x47, DW_AT_type       = 0x49, DW_AT_ranges     = 0x55,
    DW_AT_callcolumn = 0x57, DW_AT_callfile   = 0x58, DW_AT_callline   = 0x59,
    DW_AT_databit    = 0x6b,
    DW_AT_strbase    = 0x72, DW_AT_addrbase   = 0x73, DW_AT_rangebase  = 0x74,
    DW_AT_containing = 0x1d, DW_AT_dflt       = 0x1e, DW_AT_exports    = 0x89,
    DW_AT_locbase    = 0x8c, DW_AT_alignment  = 0x88, DW_AT_language   = 0x13,
    DW_AT_virtual    = 0x4c, DW_AT_enumclass  = 0x6d, DW_AT_tmplname   = 0x2110,
};

enum : u64 {  // DW_AT_encoding's
    DW_ATE_address  = 1, DW_ATE_boolean = 2, DW_ATE_complex   = 3, DW_ATE_float = 4,
    DW_ATE_signed   = 5, DW_ATE_char    = 6, DW_ATE_unsigned  = 7, DW_ATE_uchar = 8,
    DW_ATE_utf      = 0x10,
    DW_ATE_csigned  = 0x80, DW_ATE_cunsigned = 0x81,  // clang's, for a _Complex int
};

struct DwAbbrev {     // an entry's layout
    u64 code;
    u32 tag;
    b32 kids;
    iz  attrs;        // its attributes and their forms, in .debug_abbrev
};

struct DwUnit {
    iz  beg;          // its header, which its references count from
    iz  die;          // its first entry
    iz  end;
    i32 version;
    i32 asz;          // bytes of an address
    iz  abbrevs;      // its layouts, in DwInfo.abbrevs
    iz  nabbrevs;
    iz  table;        // its line table, in LineInfo.tables, or -1
    u64 base;         // where its lists of ranges count from
    u64 strbase, addrbase, rangebase, locbase;
};

// A function, or an inlined call of one.
struct DwCall {
    i32 off;          // its entry
    i32 unit;
    i32 up;           // the call that it is in, in DwInfo.calls; -1 for a function
    i32 file;         // where that calls it: in LineInfo.files, or -1,
    i32 line;         // and the line, 0 if it isn't known,
    i32 col;          // and the column, likewise
    i32 origin;       // the entry of what is inlined, 0 for none
};

// From a byte of the module's file up to the next span, the code is that
// of a call, the innermost, or of none known (-1).
struct DwSpan {
    u32 at;
    i32 call;
};

struct DwGlobal {
    i32 off;
    i32 unit;
    u32 name;         // its name's hash
    b32 own;          // declared in a source of the plugin's own
};

// A namespace, a class, or an enumeration, which has names of its own.
struct DwNest {
    i32 off;          // its entry,
    i32 end;          // and where what is in that ends
    i32 up;           // the one that it is in, in DwInfo.nests, or -1
    i32 size;         // a class's that is defined, else -1
    u32 name;         // its name's hash, 0 for none
    b32 some;         // other classes of its whole name have another size
    b32 clear;        // an inline namespace, or an enum that is no enum class: what
                      // is in it is in the one around it too
    b32 more;         // a class with names that are no member's: static ones, enumerators
    i32 wide;         // of an enum's greatest: 1 if it is more than an int's, 2 than an
                      // unsigned's, 3 than one of 8 bytes that has a sign can be
    i32 func;         // the function that it is in, by its entry, or 0
    i32 field;        // its first in DwInfo.fields,
    i32 fields;       // and how many: members and bases, but for static ones
    u64 full;         // the hash of its whole name; one's own, if it has none
};

struct DwField {
    i32 nest;         // whose it is
    i32 off;          // its entry
};

// A type's name, or an enumerator's. A template's is there twice, the second
// time by dwbasehash.
struct DwName {
    u32 name;         // its hash
    i32 off;          // its entry
    i32 func;         // the function that it is in, by its entry, or 0
};

// Types that the debug info needn't have, in a unit after the module's: what
// an expression may come to, or be cast to, and pointers and arrays that are
// made as they are needed.
enum : i32 {
    OWN_LONG, OWN_ULONG, OWN_BOOL, OWN_DOUBLE, OWN_CHAR, OWN_UCHAR, OWN_SHORT, OWN_USHORT,
    OWN_INT, OWN_UINT, OWN_FLOAT, OWN_IPTR, OWN_UPTR, OWN_QUAD, OWN_WIDE, OWN_UWIDE,
    OWN_TRUTH,  // C's int, for what C++ has a bool for
    OWN_CONST,  // void const
    OWN_VOIDPTR, OWN_COUNT, OWN_PLAIN,  // void, and the program's char: no entries of these
    OWN_ROOM = 1<<16,  // bytes for those made,
    OWN_UNIT = OWN_ROOM + 1024,  // and for their unit, the last of the module's
};

struct DwInfo {
    LineInput       in;       // its sections
    Slice<DwUnit>   units;    // by offset
    Slice<DwAbbrev> abbrevs;
    Slice<DwCall>   calls;    // each after the one that it is in
    Slice<DwSpan>   spans;    // by offset
    Slice<DwGlobal> globals;
    Slice<DwNest>   nests;    // by offset
    Slice<i32>      types;    // a table of the classes that are defined, by
                              // their whole names: in nests, and one, or 0
    Slice<DwName>   names;    // by hash
    Slice<DwField>  fields;   // by class
    i32             own[OWN_COUNT];  // the entries of its own types
    iz              made;     // where what was made begins,
    iz              next;     // and ends
    Str             err;      // why there are none
    i64             work;     // attributes that may still be read
};

static i32 dwasz(DwInfo *d)  // bytes of an address in the module
{
    return d->units.len ? d->units[0].asz : 4;
}


// Entries

struct DwDie {
    DwUnit *u     = {};
    iz      off   = {};
    iz      at    = {};  // its attributes' values
    iz      attrs = {};  // and their layout
    u32     tag   = {};  // 0 for none, as at the end of another's
    b32     kids  = {};
    b32     bad   = {};  // there is no more to read
};

static DwDie dwdie(DwInfo *d, DwUnit *u, iz off)
{
    DwDie r    = {u, off};
    DwCur c    = {takehead(d->in.info, u->end), off};
    u64   code = dwuleb(&c);
    r.at  = c.at;
    r.bad = c.bad || off<u->die || d->work<0;
    if (!code || r.bad) {
        return r;
    }
    DwAbbrev *all = d->abbrevs.data + u->abbrevs;
    DwAbbrev *ab  = code<=(u64)u->nabbrevs ? all + (code - 1) : 0;
    for (iz i = 0; (!ab || ab->code!=code) && i<u->nabbrevs; i++) {
        ab = &all[i];  // not numbered from 1 up, as compilers do
        d->work--;
    }
    r.bad = !ab || ab->code!=code;
    if (!r.bad) {
        r.tag   = ab->tag;
        r.kids  = ab->kids;
        r.attrs = ab->attrs;
    }
    return r;
}

// Read an entry's attributes: those in want, n of them, into got. Returns
// where it ends, for an entry that is damaged where its unit does. One that
// isn't there, or that there was no work left to read, has none.
static iz dwattrs(DwInfo *d, DwDie *e, u64 const *want, DwVal *got, i32 n)
{
    DwUnit *u = e->u;
    if (!u) {
        return 0;
    }
    DwCur t = {d->in.abbrev, e->attrs};
    DwCur c = {takehead(d->in.info, u->end), e->at};
    for (; e->tag && d->work>=0; d->work--) {
        u64 at       = dwuleb(&t);
        u64 form     = dwuleb(&t);
        i64 implicit = form==DW_FORM_implicit ? dwsleb(&t) : 0;
        if (t.bad || c.bad) {
            break;
        } else if (!at && !form) {
            return c.at;
        }
        DwVal v = dwform(&c, form, implicit, u->asz, u->version);
        d->work -= form==DW_FORM_string ? v.s.len/16 : 0;  // to find its end
        for (i32 i = 0; i < n; i++) {
            got[i] = want[i]==at && !c.bad ? v : got[i];
        }
    }
    return u->end;
}

static DwVal dwattr(DwInfo *d, DwDie *e, u64 at)
{
    DwVal v = {};
    dwattrs(d, e, &at, &v, 1);
    return v;
}

// The entry that an attribute's value names.
static DwDie dwref(DwInfo *d, DwUnit *u, DwVal v)
{
    switch (v.form) {
    case DW_FORM_ref1:
    case DW_FORM_ref2:
    case DW_FORM_ref4:
    case DW_FORM_ref8:
    case DW_FORM_refudata:
        return v.u<(u64)(u->end-u->beg) ? dwdie(d, u, u->beg+(iz)v.u) : DwDie{};
    case DW_FORM_refaddr:
        iz lo = 0;
        for (iz hi = d->units.len; lo < hi;) {
            iz mid = lo + (hi - lo)/2;
            if ((u64)d->units[mid].end <= v.u) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return lo<d->units.len && v.u<=(u64)d->in.info.len ?
               dwdie(d, &d->units[lo], (iz)v.u) : DwDie{};
    }
    return {};
}

static DwDie dwfollow(DwInfo *d, DwDie *e, u64 at)
{
    return e->tag ? dwref(d, e->u, dwattr(d, e, at)) : DwDie{};
}

// A number that is there as such, or dflt: what an expression would have
// to compute is not.
static i64 dwnum(DwVal v, i64 dflt)
{
    switch (v.form) {
    case DW_FORM_data1:
    case DW_FORM_data2:
    case DW_FORM_data4:
    case DW_FORM_data8:
    case DW_FORM_sdata:
    case DW_FORM_udata:
    case DW_FORM_implicit: return (i64)v.u;
    }
    return dflt;
}

static u64 dwaddrx(DwInfo *d, DwUnit *u, u64 i)  // -1 if there is none
{
    u64   most = (u64)d->in.addr.len;
    DwCur c    = {d->in.addr, u->addrbase<=most && i<=most ? (iz)(u->addrbase) : -1};
    dwbytes(&c, i*(u64)u->asz);
    u64 r = dwint(&c, u->asz);
    return c.bad ? (u64)-1 : r;
}

static u64 dwaddr(DwInfo *d, DwUnit *u, DwVal v)
{
    return v.form==DW_FORM_addr ? v.u : v.form ? dwaddrx(d, u, v.u) : (u64)-1;
}

// An entry's name: its own, or that of the one it is an instance of, or
// that it completes.
static Str dwname(DwInfo *d, DwDie e)
{
    static u64 const want[] = {DW_AT_name, DW_AT_origin, DW_AT_spec};
    for (i32 i = 0; i<4 && e.tag; i++) {
        DwVal v[3] = {};
        dwattrs(d, &e, want, v, 3);
        if (v[0].form) {
            Str r = dwtext(&d->in, e.u->strbase, v[0]);
            d->work -= r.len/16;
            return r;
        }
        e = dwref(d, e.u, v[1].form ? v[1] : v[2]);
    }
    return {};
}

// The entries within another, not those within them.
struct DwKids {
    DwUnit *u;
    iz      at;     // the next to read
    i32     depth;  // of those read, the entries it is in
    b32     over;
};

static DwKids dwkids(DwInfo *d, DwDie *e)
{
    DwKids r = {};
    r.u    = e->u;
    r.over = !e->tag || !e->kids;
    r.at   = r.over ? 0 : dwattrs(d, e, 0, 0, 0);
    return r;
}

static DwDie dwkid(DwInfo *d, DwKids *k)  // the next, none past the last
{
    while (!k->over) {
        DwDie e = dwdie(d, k->u, k->at);
        if (e.bad || (!e.tag && !k->depth)) {
            k->over = 1;
        } else if (!e.tag) {
            k->at = e.at;
            k->depth--;
        } else {
            b32 own = !k->depth;
            k->at     = dwattrs(d, &e, 0, 0, 0);
            k->depth += e.kids;
            if (own) {
                return e;
            }
        }
        d->work--;
    }
    return {};
}


// Ranges of code
//
// .debug_ranges and .debug_loc before version 5, .debug_rnglists and
// .debug_loclists from it on. A location's range has its expression.

struct DwList {
    DwUnit *u;
    DwCur   c;
    u64     base;
    b32     locs;
};

struct DwRange {
    b32 ok;
    u64 lo;   // from the code section's payload
    u64 hi;
    Str expr;
};

static DwList dwlist(DwInfo *d, DwUnit *u, DwVal v, b32 locs)
{
    DwList r = {};
    Str old  = locs ? d->in.loc : d->in.ranges;
    Str now  = locs ? d->in.loclists : d->in.rnglists;
    u64 from = locs ? u->locbase : u->rangebase;
    r.u    = u;
    r.c.b  = u->version<5 ? old : now;
    r.base = u->base;
    r.locs = locs;
    u64 most = (u64)r.c.b.len;
    u64 off  = v.u;
    if (v.form==DW_FORM_loclistx || v.form==DW_FORM_rnglistx) {
        DwCur t = {r.c.b, from<=most ? (iz)from : -1};
        dwbytes(&t, v.u<=most ? 4*v.u : most+1);
        off = from + dwint(&t, 4);
        off = t.bad ? most+1 : off;
    }
    r.c.at = off<=most ? (iz)off : -1;
    return r;
}

static DwRange dwrange(DwInfo *d, DwList *l)  // the next, not ok past the last
{
    DwUnit *u   = l->u;
    DwCur  *c   = &l->c;
    i32     asz = u->asz;
    while (!c->bad && d->work>=0) {
        DwRange r = {};
        d->work--;
        if (u->version < 5) {
            r.lo = dwint(c, asz);
            r.hi = dwint(c, asz);
            if (!r.lo && !r.hi) {
                return {};
            } else if (r.lo == (u64)-1>>(64-8*asz)) {
                l->base = r.hi;
                continue;
            }
            r.lo  += l->base;
            r.hi  += l->base;
            r.expr = l->locs ? dwbytes(c, dwint(c, 2)) : Str{};
            r.ok   = !c->bad;
            return r;
        }
        i32 op = (i32)dwint(c, 1);
        if (l->locs && op==5) {
            r.hi = (u64)-1;  // for the code that no other covers
            op   = -1;
        }
        op -= l->locs && op>5;  // from there on, those of ranges
        switch (op) {
        case 1: l->base = dwaddrx(d, u, dwuleb(c)); continue;
        case 5: l->base = dwint(c, asz); continue;
        case 2: r.lo = dwaddrx(d, u, dwuleb(c)); r.hi = dwaddrx(d, u, dwuleb(c)); break;
        case 3: r.lo = dwaddrx(d, u, dwuleb(c)); r.hi = r.lo + dwuleb(c); break;
        case 4: r.lo = l->base + dwuleb(c); r.hi = l->base + dwuleb(c); break;
        case 6: r.lo = dwint(c, asz); r.hi = dwint(c, asz); break;
        case 7: r.lo = dwint(c, asz); r.hi = r.lo + dwuleb(c); break;
        case -1: break;
        default: return {};
        }
        r.expr = l->locs ? dwbytes(c, dwuleb(c)) : Str{};
        r.ok   = !c->bad;
        return r;
    }
    return {};
}

// The code of a function, a call or a block: the range from low to high,
// or a list of them.
struct DwCode {
    b32     one;
    DwRange range;
    DwList  list;
};

static DwCode dwcode(DwInfo *d, DwUnit *u, DwVal low, DwVal high, DwVal ranges)
{
    DwCode r = {};
    if (low.form && high.form) {
        r.one      = 1;
        r.range.lo = dwaddr(d, u, low);
        r.range.hi = dwnum(high, -1)<0 ? dwaddr(d, u, high) : r.range.lo + high.u;
        r.range.ok = 1;
    } else if (ranges.form) {
        r.list = dwlist(d, u, ranges, 0);
    }
    return r;
}

static DwRange dwnext(DwInfo *d, DwCode *c)
{
    DwRange r = c->one ? c->range : c->list.u ? dwrange(d, &c->list) : DwRange{};
    c->range = {};
    return r;
}

static b32 dwcovers(DwInfo *d, DwDie *e, u64 pc)
{
    static u64 const want[] = {DW_AT_low, DW_AT_high, DW_AT_ranges};
    DwVal v[3] = {};
    dwattrs(d, e, want, v, 3);
    DwCode c = dwcode(d, e->u, v[0], v[1], v[2]);
    for (DwRange r; (r = dwnext(d, &c)).ok;) {
        if (r.lo<=pc && pc<r.hi) {
            return 1;
        }
    }
    return 0;
}


// The index

static Str dwtoobig = "its debug info is too large";

struct DwRaw {     // a range of a call's code
    u32 lo;
    u32 hi;
    i32 call;
    i32 deep;      // the calls that it is in
};

static b32 dwrawless(DwRaw *a, DwRaw *b)
{
    return a->lo!=b->lo ? a->lo<b->lo : a->deep<b->deep;
}

static b32 dwnameless(DwName *a, DwName *b)
{
    return a->name!=b->name ? a->name<b->name : a->off<b->off;
}

static b32 dwfieldless(DwField *a, DwField *b)
{
    return a->nest!=b->nest ? a->nest<b->nest : a->off<b->off;
}

struct DwBuild {
    LineCtx         x;         // for its checks of room
    LineInfo       *li;
    DwInfo          d;
    Slice<DwRaw>    raws;
    iz              ntypes;    // nests that go into DwInfo.types
};

// Of a name, 0 for none. That of a template's is the same without the spaces
// and the library's inline namespaces: vector<int, std::__2::allocator<int> >.
static u32 dwhash(Str s)
{
    iz n = 0;
    for (; n<s.len && s[n]!='<'; n++) {}
    u64 h = hash(takehead(s, n));
    while (n < s.len) {
        iz k = n;
        if (n && s[n-1]==':' && startswith(cuthead(s, n), "__")) {
            for (k += 2; k<s.len && digit(s[k]); k++) {}
            k = k>n+2 && startswith(cuthead(s, k), "::") ? k+2 : n;
        }
        h  = k==n && s[n]!=' ' ? (h ^ s[n])*1111111111111111111u : h;
        n  = k==n ? n+1 : k;
    }
    return s.len ? (u32)h | 1 : 0;
}

static u32 dwbasehash(Str s)  // of a name up to its <, and never dwhash's of one
{
    iz n = find(s, "<");
    return n>0 ? ~dwhash(takehead(s, n)) : 0;
}

static u64 dwfullname(Slice<DwNest> all, i32 up, u64 name)  // of one in another
{
    u64 h = ((up<0 ? 0 : all[up].full) ^ name) * 1111111111111111111u;
    return h ^ h>>32;
}

static b32 dwisstruct(u32 tag)
{
    return tag==DW_TAG_struct || tag==DW_TAG_class || tag==DW_TAG_union;
}

static void dwreadunits(DwBuild *x, Arena *a)
{
    static u64 const want[] = {
        DW_AT_low, DW_AT_lines, DW_AT_strbase, DW_AT_addrbase, DW_AT_rangebase, DW_AT_locbase,
    };
    DwInfo *d    = &x->d;
    u64     same = 0;  // the last one's layouts, and one: units may share them
    iz      own  = d->in.info.len - OWN_UNIT;
    for (DwCur c = {d->in.info}; c.at<c.b.len && !x->x.err.len;) {
        DwUnit u = {};
        u.beg = c.at;
        Str   s  = dwbytes(&c, dwint(&c, 4));
        DwCur h  = {s};
        u.end     = c.at;
        u.version = (i32)dwint(&h, 2);
        i32 type  = u.version<5 ? 1 : (i32)dwint(&h, 1);
        u.asz     = u.version<5 ? 0 : (i32)dwint(&h, 1);
        u64 table = dwint(&h, 4);
        u.asz     = u.version<5 ? (i32)dwint(&h, 1) : u.asz;
        u.die     = u.beg + 4 + h.at;
        if (c.bad || (u.beg<own && c.at>own)) {
            c = {d->in.info, own};  // cut short, or DWARF's 64-bit format
            continue;
        } else if (h.bad || u.version<2 || u.version>5 || type!=1 || (u.asz!=4 && u.asz!=8)) {
            continue;
        }

        DwUnit *last = d->units.len ? &d->units[d->units.len-1] : 0;
        if (last && same==table+1) {
            u.abbrevs  = last->abbrevs;
            u.nabbrevs = last->nabbrevs;
        } else {
            u.abbrevs = d->abbrevs.len;
            DwCur t = {d->in.abbrev, table<(u64)d->in.abbrev.len ? (iz)table : -1};
            while (!t.bad && !x->x.err.len && d->work>=0) {
                DwAbbrev ab = {};
                ab.code = dwuleb(&t);
                if (!ab.code) {
                    break;
                }
                ab.tag   = (u32)dwuleb(&t);
                ab.kids  = !!dwint(&t, 1);
                ab.attrs = t.at;
                for (b32 more = 1; more && d->work>=0; d->work--) {
                    u64 at   = dwuleb(&t);
                    u64 form = dwuleb(&t);
                    if (form == DW_FORM_implicit) {
                        dwsleb(&t);
                    }
                    more = !t.bad && (at || form);
                }
                d->abbrevs = linepush(&x->x, a, d->abbrevs, ab);
            }
            u.nabbrevs = d->abbrevs.len - u.abbrevs;
        }
        same = table + 1;
        d->units = linepush(&x->x, a, d->units, u);
        if (x->x.err.len || d->units.len>DW_UNITS) {
            x->x.err = dwtoobig;
            break;
        }

        // Its bases come after what counts from them, so they are read twice
        DwUnit *k    = &d->units[d->units.len-1];
        DwDie   e    = dwdie(d, k, k->die);
        DwVal   v[6] = {};
        dwattrs(d, &e, want, v, countof(v));
        k->strbase   = v[2].u;
        k->addrbase  = v[3].u;
        k->rangebase = v[4].u;
        k->locbase   = v[5].u;
        k->base      = v[0].form ? dwaddr(d, k, v[0]) : 0;
        k->table     = -1;
        for (iz lo = 0, hi = x->li->tables.len; v[1].form && lo<hi;) {
            iz mid = lo + (hi - lo)/2;
            u64 at = x->li->tables[mid].off;
            k->table = at==v[1].u ? mid : k->table;
            lo = at<v[1].u ? mid+1 : lo;
            hi = at<v[1].u ? hi : mid;
        }
    }
}

// A unit's file, by its line table's number for it: in LineInfo.files, or
// -1.
static i32 dwfile(LineInfo *li, DwUnit *u, i64 i)
{
    LineTable *t = u->table<0 ? 0 : &li->tables[u->table];
    return t && i>=0 && i<t->count ? li->names[t->first+(iz)i] : -1;
}

// A unit's functions, the calls inlined in them, its variables that are
// no function's, and its scopes.
static void dwreadcalls(DwBuild *x, Arena *a, iz unit)
{
    static u64 const wantcall[] = {
        DW_AT_low, DW_AT_high, DW_AT_ranges, DW_AT_callfile, DW_AT_callline,
        DW_AT_callcolumn, DW_AT_origin,
    };
    static u64 const wantvar[] = {
        DW_AT_name, DW_AT_spec, DW_AT_declared, DW_AT_size, DW_AT_declfile, DW_AT_exports,
    };
    DwInfo *d           = &x->d;
    DwUnit *u           = &d->units[unit];
    u64     most        = (u64)d->in.codelen;
    i32     in[DW_DEEP] = {};  // the call that each entry at hand is in, and one;
                               // -1 in a function without code
    i32     deep[DW_DEEP] = {};
    i32     nest[DW_DEEP] = {};  // the one that each entry at hand is in, and one
    i32     mine[DW_DEEP] = {};  // and that which its parent is, likewise
    i32     func[DW_DEEP] = {};  // the function that each is in, by its entry
    iz      depth       = 0;
    for (iz off = u->die; !x->x.err.len;) {
        DwDie e = dwdie(d, u, off);
        if (e.bad) {
            break;
        } else if (!e.tag) {
            off = e.at;
            if (depth<DW_DEEP && mine[depth]) {
                d->nests[mine[depth]-1].end = (i32)off;
            }
            if (--depth <= 0) {
                break;
            }
            continue;
        }
        iz  at   = depth<DW_DEEP ? depth : DW_DEEP-1;
        i32 call = in[at];
        i32 many = deep[at];
        b32 code = e.tag==DW_TAG_function || e.tag==DW_TAG_inlined;
        b32 var  = e.tag==DW_TAG_variable && !call;
        b32 type = dwisstruct(e.tag);
        b32 scope  = type || e.tag==DW_TAG_namespace || e.tag==DW_TAG_enum;
        b32 item   = e.tag == DW_TAG_enumerator;
        b32 named  = item || e.tag==DW_TAG_typedef || e.tag==DW_TAG_base || e.tag==DW_TAG_enum;
        b32 field  = mine[at] && (e.tag==DW_TAG_member || e.tag==DW_TAG_inherit ||
                                  e.tag==DW_TAG_variants);
        i32 self = 0;
        DwVal v[countof(wantcall)] = {};
        i32   want = code ? (i32)countof(wantcall) : var || scope ? (i32)countof(wantvar) : named;
        static u64 const wantfield[] = {DW_AT_external, DW_AT_declared};
        static u64 const wantitem[]  = {DW_AT_name, DW_AT_value};
        off = dwattrs(d, &e, field ? wantfield : item ? wantitem : code ? wantcall : wantvar, v,
                      field || item ? 2 : want);
        if (mine[at]) {
            b32 none = field ? v[0].u || v[1].u : var ? v[2].u!=0 :
                       e.tag==DW_TAG_enum && !dwattr(d, &e, DW_AT_enumclass).u;
            b32 neg  = v[1].form==DW_FORM_sdata && (i64)v[1].u<0;
            u64 u    = item && !neg ? v[1].u : 0;
            i32 wide = u>>63 ? 3 : u>>32 ? 2 : u>>31 ? 1 : 0;
            DwNest *in = &d->nests[mine[at]-1];
            in->more |= none;
            in->wide  = wide>in->wide ? wide : in->wide;
        }
        if (code) {
            DwCall k = {};
            k.off  = (i32)e.off;
            k.unit = (i32)unit;
            k.up   = e.tag==DW_TAG_inlined ? call-1 : -1;
            k.file = k.up<0 ? -1 : dwfile(x->li, u, dwnum(v[3], -1));
            i64 line = dwnum(v[4], 0);
            k.line = k.up<0 || line<0 || line>0x7fffffff ? 0 : (i32)line;
            i64 col = dwnum(v[5], 0);
            k.col    = k.up<0 || col<0 || col>0xffffff ? 0 : (i32)col;
            k.origin = k.up<0 ? 0 : (i32)dwref(d, u, v[6]).off;
            many   = k.up<0 ? 0 : many+1;
            iz     had = x->raws.len;
            DwCode c   = dwcode(d, u, v[0], v[1], v[2]);
            for (DwRange r; many<DW_DEEP && (r = dwnext(d, &c)).ok;) {
                if (r.lo && r.lo<r.hi && r.hi<=most) {
                    DwRaw s = {};
                    s.lo   = (u32)(d->in.code + (iz)r.lo);
                    s.hi   = (u32)(d->in.code + (iz)r.hi);
                    s.call = (i32)d->calls.len;
                    s.deep = many;
                    x->raws = linepush(&x->x, a, x->raws, s);
                }
            }
            call = -1;
            if (x->raws.len>had && (k.up>=0 || e.tag==DW_TAG_function)) {
                d->calls = linepush(&x->x, a, d->calls, k);
                call     = (i32)d->calls.len;
            }
            x->raws.len = call>0 ? x->raws.len : had;
            if (d->calls.len>DW_CALLS || x->raws.len>2*DW_CALLS) {
                x->x.err = dwtoobig;
            }
        } else if (var && (v[0].form || v[1].form) && !v[2].form) {
            DwDie    of  = v[4].form ? DwDie{} : dwref(d, u, v[1]);
            DwVal    at  = of.tag ? dwattr(d, &of, DW_AT_declfile) : v[4];
            i32      f   = dwfile(x->li, u, dwnum(at, -1));
            b32      own = f>=0 && x->li->files[f].own;
            DwGlobal g   = {(i32)e.off, (i32)unit, dwhash(dwname(d, e)), own};
            d->globals = linepush(&x->x, a, d->globals, g);
        } else if (field) {
            DwField k = {mine[at]-1, (i32)e.off};
            d->fields = v[0].u || v[1].u ? d->fields : linepush(&x->x, a, d->fields, k);
        } else if (named) {
            Str    is = dwtext(&d->in, u->strbase, v[0]);
            DwName n  = {dwhash(is), (i32)e.off, func[at]};
            d->names = is.len ? linepush(&x->x, a, d->names, n) : d->names;
        }
        if (scope) {
            i64    size = v[2].u ? -1 : dwnum(v[3], -1);
            DwNest k    = {};
            k.off  = (i32)e.off;
            k.end  = (i32)off;
            k.up   = nest[at] - 1;
            k.size = type && size>=0 && size<=0x7fffffff ? (i32)size : -1;
            Str is = dwname(d, e);
            k.name = dwhash(is);
            k.func = func[at];
            k.full = dwfullname(d->nests, k.up, k.name ? k.name : (u64)e.off<<32);
            k.size = k.name ? k.size : -1;
            k.clear = e.tag==DW_TAG_enum ? !dwattr(d, &e, DW_AT_enumclass).u : v[5].u!=0;
            for (i32 i = 0; i<2 && k.size>=0; i++) {
                DwName n = {i ? dwbasehash(is) : k.name, (i32)e.off, k.func};
                d->names = n.name ? linepush(&x->x, a, d->names, n) : d->names;
            }
            if (e.kids || k.size>=0) {
                x->ntypes += k.size >= 0;
                d->nests   = linepush(&x->x, a, d->nests, k);
                self       = (i32)d->nests.len;
            }
        }
        if (e.kids) {
            depth++;
            if (depth < DW_DEEP) {
                in[depth]   = call;
                deep[depth] = many;
                nest[depth] = self ? self : nest[at];
                mine[depth] = self;
                func[depth] = e.tag==DW_TAG_function ? (i32)e.off : func[at];
            }
        } else if (!depth) {
            break;
        }
    }
}

template<typename T>
static Slice<T> dwkeep(DwBuild *x, Arena *perm, Slice<T> s)
{
    Slice<T> r = {};
    if (lineroom(&x->x, perm, s.len*(iz)sizeof(T)+16)) {
        r.data = alloc<T>(perm, s.len);
        r.len  = r.cap = s.len;
        if (s.len) {
            copybytes(r.data, s.data, s.len*(iz)sizeof(T));
        }
    }
    return r;
}

static void dwspanpush(Slice<DwSpan> *s, u32 at, i32 call)
{
    if (s->len && s->data[s->len-1].at==at) {
        s->data[s->len-1].call = call;
    } else if (!s->len || s->data[s->len-1].call!=call) {
        s->data[s->len++] = {at, call};
    }
}

// The innermost call at each byte. A call's code lies within the code of
// the call it is in, but where the module lies.
static Slice<DwSpan> dwspans(DwBuild *x, Arena *perm, Arena scratch)
{
    Slice<DwSpan> r = {};
    Slice<DwRaw>  s = x->raws;
    if (!lineroom(&x->x, &scratch, s.len*(iz)sizeof(DwRaw)+16) ||
            !lineroom(&x->x, perm, 2*s.len*(iz)sizeof(DwSpan)+16)) {
        return r;
    }
    sort(s.data, s.len, dwrawless, scratch);
    r.data = alloc<DwSpan>(perm, 2*s.len);
    r.cap  = 2*s.len;
    DwRaw in[DW_DEEP+1];
    i32   n = 0;
    for (iz i = 0; i < s.len; i++) {
        for (; n && in[n-1].hi<=s[i].lo; n--) {
            dwspanpush(&r, in[n-1].hi, n>1 ? in[n-2].call : -1);
        }
        if (n < countof(in)) {
            dwspanpush(&r, s[i].lo, s[i].call);
            in[n] = s[i];
            in[n].hi = n && in[n-1].hi<s[i].hi ? in[n-1].hi : s[i].hi;
            n++;
        }
    }
    for (; n; n--) {
        dwspanpush(&r, in[n-1].hi, n>1 ? in[n-2].call : -1);
    }
    return r;
}

// The table of the classes by their whole names, the first of each: they
// are defined in each file that needs them.
static Slice<i32> dwtypes(DwBuild *x, Arena *perm, Slice<DwNest> nests)
{
    Slice<i32> r   = {};
    iz         cap = 16;
    for (; cap < 2*x->ntypes; cap *= 2) {}
    if (x->x.err.len || !lineroom(&x->x, perm, cap*(iz)sizeof(i32)+16)) {
        return r;
    }
    r = {alloc<i32>(perm, cap), cap, cap};
    for (iz i = 0; i<nests.len && x->d.work>=0; i++) {
        DwNest *n = &nests[i];
        iz      k = (iz)(n->full & (u64)(cap-1));
        for (; n->size>=0 && r[k] && nests[r[k]-1].full!=n->full; x->d.work--) {
            k = (k+1) & (cap-1);
        }
        if (n->size>=0 && r[k]) {
            nests[r[k]-1].some |= nests[r[k]-1].size != n->size;
        } else if (n->size >= 0) {
            r[k] = (i32)i + 1;
        }
    }
    return r;
}

// The module's sections with a unit more: numbers of the sizes that C has
// them, by the names that a cast may give them.
static LineInput dwownunit(Arena *perm, LineInput in)
{
    static struct { char const name[20]; u8 enc; u8 size; } const all[] = {
        {"long long", DW_ATE_signed, 8}, {"unsigned long long", DW_ATE_unsigned, 8},
        {"bool", DW_ATE_boolean, 1},     {"double", DW_ATE_float, 8},
        {"char", DW_ATE_char, 1},        {"unsigned char", DW_ATE_uchar, 1},
        {"short", DW_ATE_signed, 2},     {"unsigned short", DW_ATE_unsigned, 2},
        {"int", DW_ATE_signed, 4},       {"unsigned int", DW_ATE_unsigned, 4},
        {"float", DW_ATE_float, 4},      {"long", DW_ATE_signed, 0},
        {"unsigned long", DW_ATE_unsigned, 0}, {"long double", DW_ATE_float, 16},
        {"__int128", DW_ATE_signed, 16}, {"unsigned __int128", DW_ATE_unsigned, 16},
        {"int", DW_ATE_boolean, 4},
    };
    static u8 const abbrev[] = {
        1, DW_TAG_unit, 1, 0, 0,
        2, DW_TAG_base, 0, DW_AT_name, DW_FORM_string, DW_AT_encoding, DW_FORM_data1,
           DW_AT_size, DW_FORM_data1, 0, 0,
        3, DW_TAG_pointer, 0, DW_AT_type, DW_FORM_refaddr, 0, 0,
        4, DW_TAG_pointer, 0, 0, 0,
        5, DW_TAG_array, 1, DW_AT_type, DW_FORM_refaddr, 0, 0,
        6, DW_TAG_subrange, 0, DW_AT_count, DW_FORM_data8, 0, 0,
        7, DW_TAG_const, 0, 0, 0,
        8, DW_TAG_const, 0, DW_AT_type, DW_FORM_refaddr, 0, 0,
        9, DW_TAG_volatile, 0, DW_AT_type, DW_FORM_refaddr, 0, 0,
        0,
    };
    DwCur h   = {in.info, 4};
    b32   now = dwint(&h, 2) >= 5;
    h.at = now ? 7 : 10;
    u8  asz = dwint(&h, 1)==8 ? 8 : 4;
    Buf b(perm, in.info.len + OWN_UNIT);
    print(&b, in.info);
    iz  beg = b.len;
    u32 len = OWN_UNIT - 4;
    u8  head[] = {
        (u8)len, (u8)(len>>8), (u8)(len>>16), (u8)(len>>24), 4, 0, (u8)in.abbrev.len,
        (u8)(in.abbrev.len>>8), (u8)(in.abbrev.len>>16), (u8)(in.abbrev.len>>24), asz, 1,
    };
    print(&b, Str{head, countof(head)});
    for (i32 i = 0; i < countof(all); i++) {
        putbyte(&b, 2);
        for (iz k = 0; all[i].name[k]; k++) putbyte(&b, (u8)all[i].name[k]);
        putbyte(&b, 0);
        putbyte(&b, all[i].enc);
        putbyte(&b, all[i].size ? all[i].size : asz);
    }
    putbyte(&b, 7);
    putbyte(&b, 4);
    __builtin_memset(b.data+b.len, 0, (uz)(beg + 4 + len - b.len));
    in.info = {b.data, beg + 4 + len};
    Str more = {(u8 *)abbrev, countof(abbrev)};
    in.abbrev = concat(perm, in.abbrev, more);
    return in;
}

struct DwSize {
    iz perm;
    iz scratch;
};

static DwSize dwsize(LineInput *in)  // what to reserve for dwindex
{
    DwSize r = {};
    r.perm    = 8*in->info.len + 5*in->abbrev.len + ((iz)1 << 20);
    r.scratch = 3*r.perm;
    return r;
}

// Where the entries of its own types are: the last unit's.
static void dwownfind(DwInfo *d)
{
    if (!d->units.len || d->err.len) {
        return;
    }
    d->work = DW_WORK;
    DwUnit *u = &d->units[d->units.len-1];
    assert(u->beg == d->in.info.len-OWN_UNIT);
    DwDie  e = dwdie(d, u, u->die);
    DwKids k = dwkids(d, &e);
    for (i32 i = 0; i < OWN_COUNT; i++) {
        d->own[i] = (i32)dwkid(d, &k).off;
    }
    d->made = d->next = d->own[OWN_VOIDPTR] + 2;
}

// Read a module's functions, inlined calls and globals into perm, by its
// sections and its lines. The arenas have dwsize's room.
static DwInfo dwindex(Arena *perm, Arena scratch, LineInput *in, LineInfo *li)
{
    DwInfo r = {};
    r.in = *in;
    if (!in->info.len || !in->abbrev.len) {
        r.err = "it has no debug info";
        return r;
    }
    DwBuild x = {};
    x.x.in   = in;
    x.li     = li;
    x.d.work = DW_WORK;
    byte *save = perm->beg;
    x.d.in = r.in = dwownunit(perm, *in);
    dwreadunits(&x, &scratch);
    for (iz i = 0; i<x.d.units.len && !x.x.err.len; i++) {
        dwreadcalls(&x, &scratch, i);
    }
    r.units   = dwkeep(&x, perm, x.d.units);
    r.abbrevs = dwkeep(&x, perm, x.d.abbrevs);
    r.calls   = dwkeep(&x, perm, x.d.calls);
    r.globals = dwkeep(&x, perm, x.d.globals);
    r.nests   = dwkeep(&x, perm, x.d.nests);
    r.types   = dwtypes(&x, perm, r.nests);
    r.names   = dwkeep(&x, perm, x.d.names);
    r.fields  = dwkeep(&x, perm, x.d.fields);
    if (lineroom(&x.x, &scratch, (r.names.len + r.fields.len)*(iz)sizeof(DwName)+16)) {
        sort(r.names.data, r.names.len, dwnameless, scratch);
        sort(r.fields.data, r.fields.len, dwfieldless, scratch);
    }
    for (iz i = r.fields.len-1; i>=0 && !x.x.err.len; i--) {
        DwNest *n = &r.nests[r.fields[i].nest];
        n->field = (i32)i;
        n->fields++;
    }
    r.spans   = dwspans(&x, perm, scratch);
    if (x.x.err.len || x.d.work<0) {
        perm->beg = save;
        r = {};
        r.in  = *in;
        r.err = dwtoobig;
    } else if (!r.calls.len) {
        r.err = "its debug info has no functions";
    }
    dwownfind(&r);
    return r;
}

// The first span that begins past an offset, by place.
static iz dwspanfrom(DwInfo *d, iz off)
{
    iz lo = 0;
    for (iz hi = d->spans.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if ((iz)d->spans[mid].at <= off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// The innermost call whose code a byte of the module's file is, by place
// in calls, or -1.
static i32 dwcallat(DwInfo *d, iz off)
{
    iz s = dwspanfrom(d, off);
    return s ? d->spans[s-1].call : -1;
}

static DwDie dwcalldie(DwInfo *d, i32 call)
{
    DwCall *c = &d->calls[call];
    return dwdie(d, &d->units[c->unit], c->off);
}

static DwDie dwentry(DwInfo *d, i32 off)  // by its offset alone
{
    DwVal at = {};
    at.form = DW_FORM_refaddr;
    at.u    = (u64)off;
    return dwref(d, 0, at);
}

// The innermost of the scopes that an entry is in, or -1.
static i32 dwnestof(DwInfo *d, i32 off)
{
    iz lo = 0;
    for (iz hi = d->nests.len; lo < hi;) {
        iz mid = lo + (hi - lo)/2;
        if (d->nests[mid].off < off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    i32 r = (i32)lo - 1;
    for (; r>=0 && d->nests[r].end<=off; r = d->nests[r].up) {}
    return r;
}

// The scope that an entry itself is, if it is in DwInfo.nests, or -1.
static i32 dwnestat(DwInfo *d, iz off)
{
    i32 r = dwnestof(d, (i32)off+1);
    return r>=0 && d->nests[r].off==off ? r : -1;
}

// A class's members and bases.
static Slice<DwField> dwfields(DwInfo *d, DwDie t)
{
    i32            k = t.tag ? dwnestat(d, t.off) : -1;
    Slice<DwField> r = {};
    if (k >= 0) {
        r.data = d->fields.data + d->nests[k].field;
        r.len  = r.cap = d->nests[k].fields;
    }
    return r;
}

// An entry of such bytes in its own unit, made if there is none yet.
static DwDie dwmake(DwInfo *d, Str s)
{
    Str all = takehead(d->in.info, d->next);
    for (iz at = d->made; at < d->next;) {
        iz len = all[at]==5 ? 15 : 5;
        if (len==s.len && takehead(cuthead(all, at), len)==s) {
            return dwentry(d, (i32)at);
        }
        at += len;
    }
    iz at = d->next;
    if (d->in.info.len-at < s.len+16) {
        return {};
    }
    copybytes(d->in.info.data+at, s.data, s.len);
    d->next += s.len;
    return dwentry(d, (i32)at);
}

static DwDie dwpointerto(DwInfo *d, DwDie t)  // to void for none
{
    u32 off = (u32)t.off;
    u8  s[] = {3, (u8)off, (u8)(off>>8), (u8)(off>>16), (u8)(off>>24)};
    return t.tag ? dwmake(d, {s, countof(s)}) : dwentry(d, d->own[OWN_VOIDPTR]);
}

static DwDie dwconstof(DwInfo *d, DwDie t, b32 more = 0)  // or volatile, with more
{
    u32 off = (u32)t.off;
    u8  s[] = {(u8)(more ? 9 : 8), (u8)off, (u8)(off>>8), (u8)(off>>16), (u8)(off>>24)};
    b32 is  = t.tag==(more ? DW_TAG_volatile : DW_TAG_const) || (more && !t.tag);
    return is ? t : t.tag ? dwmake(d, {s, countof(s)}) : dwentry(d, d->own[OWN_CONST]);
}

static DwDie dwarrayof(DwInfo *d, DwDie t, i64 n)
{
    u32 off   = (u32)t.off;
    u8  s[15] = {5, (u8)off, (u8)(off>>8), (u8)(off>>16), (u8)(off>>24), 6};
    for (i32 i = 0; i < 8; i++) s[6+i] = (u8)((u64)n >> 8*i);
    return t.tag ? dwmake(d, {s, countof(s)}) : DwDie{};
}

// Where a function is declared, by its entry: the file in LineInfo.files,
// or -1, and the line.
struct DwDecl {
    i32 file;
    i32 line;
};

static DwDecl dwdecl(DwInfo *d, LineInfo *li, i32 off)
{
    static u64 const want[] = {
        DW_AT_declfile, DW_AT_declline, DW_AT_origin, DW_AT_spec,
    };
    DwDecl r = {-1, 0};
    DwDie  e = dwentry(d, off);
    for (i32 i = 0; i<4 && e.tag; i++) {
        DwVal v[4] = {};
        dwattrs(d, &e, want, v, 4);
        i64 line = dwnum(v[1], 0);
        if (line>0 && line<=0x7fffffff) {
            r.file = dwfile(li, e.u, dwnum(v[0], -1));
            r.line = (i32)line;
            return r;
        }
        e = dwref(d, e.u, v[2].form ? v[2] : v[3]);
    }
    return r;
}

static b32 dwinlined(DwInfo *d, i32 call)
{
    return call>=0 && d->calls[call].up>=0;
}

// Whether a call is another, or one in it. One not known is a function's.
static b32 dwwithin(DwInfo *d, i32 call, i32 of)
{
    if (!dwinlined(d, of)) {
        return 1;  // they are of one function
    }
    for (; call>of; call = d->calls[call].up) {}
    return call == of;
}


// A stopped call

// A value of Wasm's own: a local's, a global's, or an operand's.
struct DwWord {
    b32 ok;
    i32 size;  // in bytes; of a local that isn't set yet too, which isn't ok
    u64 u;
    u64 hi;    // of 16 bytes
};

enum : i32 {   // where one is (DW_OP_WASM_location)
    DW_LOCAL,
    DW_GLOBAL,
    DW_OPERAND,
};

// What a function's frame holds, which the debugger reads for this.
typedef DwWord DwReader(void *ctx, i32 kind, u64 i);
// The name of the function that a function pointer is to, or null.
typedef Str    DwNamer(void *ctx, u64 i);

struct DwVar {
    DwDie e;
    Str   name;
    iz    from;  // the entry that it is a copy of (DW_AT_abstract_origin), or -1
};

struct DwEnum {  // an enumerator that was found
    i32 type;    // its enum's entry,
    i32 off;     // and its own
    u64 value;
};

// A scope: a function's body, by its entry, or a class, an enum or a
// namespace, in DwInfo.nests. The file's is neither: 0 and -1.
struct DwScope {
    i32 func;
    i32 nest;
};

typedef iz DwPlacer(void *ctx, u64 i);  // where in the file a table's function is, or -1

struct ViewRules;  // dwviews.cpp
struct ViewHit;

struct DwView {
    DwInfo    *d;
    ViewRules *rules;   // null for none
    b32        hex;     // whole numbers are in hexadecimal, unless a format
    i32        radix;   // what is printed now is to have: 2, 10 or 16, or 0 for that
    i32        deep;    // expressions within one another
    b32        via;     // what is printed next is what the row's pointer is to
    b32        local;   // the last path names something of the call's own
    Str       mem;    // the module's memory
    DwReader *read;
    DwNamer  *namer;
    DwPlacer *placer;
    void     *ctx;
    u64       pc;     // where it is, from the code section's payload
    i32       call;   // which of its calls to look at, in DwInfo.calls
    b32       early;  // before the end of its function's prologue
    iz        most;   // bytes of a value's text, 0 for DW_VALUE

    i32       line;   // which that is, 0 if it isn't known

    // By dwview
    Arena          tmp;    // for what is done with at once
    Slice<DwVar>   vars;   // in scope, the outermost first
    DwUnit        *unit;
    Str            frame;  // its function's DW_AT_frame_base
    Slice<DwScope> scopes; // whose names it sees, from its function's body out
    b32            c;      // it's in C
    b32            args;   // its function is a template's
    b32            apart;  // its function has blocks that it isn't in
    b32            part;   // there may be more in scope than was looked through
    Str          unfit;  // why its function's locals can't be trusted, if so
    b32          count;  // an array's is being read from a variable
    DwEnum      *enums;  // DW_ENUMS
    ViewHit     *hits;   // the rules of types that were looked for
};

// Something with a type, in memory or as its bytes are here, as those of
// a value in one of Wasm's locals are.
struct DwObj {
    DwDie type  = {};  // as it was declared, none for void
    i32   dim   = {};  // of an array, the dimensions its path went by
    b32   mem   = {};
    u64   at    = {};
    Str   bytes = {};
    Str   known = {};  // a 0 for each of the bytes that isn't; null for all
    i32   bit   = {};  // a bit field's first, and how many: 0 for no such
    i32   bits  = {};
    Str   why   = {};  // why it has no value, null if it has
    b32   raw   = {};  // as it is, whatever the rules say
    i32   radix = {};  // of its numbers, as DwView's, by a format
};

static Str dwgone  = "optimized away";
static Str dwsome  = "partly optimized away";
static Str dwlost  = "its address is outside of memory";
static Str dwodd   = "its place can't be made out";
static Str dwmoved = "its debug info doesn't fit its code";
static Str dwunused = "the linker left it out, as nothing uses it";
static Str dwpast   = "it is past the array's end";
static Str dwnull   = "it is a null pointer";
static Str dwspent = "there is too much debug info to look through";
static b32 dwaway(Str why)  // it isn't kept, as far as the debug info knows
{
    return endswith(why, "optimized away") || endswith(why, "optimized away here");
}

static Str dwforeign = "its type isn't defined in the debug info";
static Str dwwide  = "it is too wide to show";

static DwObj dwnone(DwDie type, Str why)
{
    DwObj r = {type};
    r.why = why;
    return r;
}


// Types

static b32 dwnamesonly(u32 tag)  // it only names or qualifies another
{
    switch (tag) {
    case DW_TAG_typedef:
    case DW_TAG_const:
    case DW_TAG_volatile:
    case DW_TAG_restrict:
    case DW_TAG_atomic: return 1;
    }
    return 0;
}

static DwDie dworigin(DwInfo *d, DwDie e);

// The inner one of a function, or none (0), and a nest, or none (-1), that
// something is in.
static DwScope dwinner(DwInfo *d, i32 func, i32 nest)
{
    b32 body = func && (nest<0 || d->nests[nest].func!=func);
    return {body ? func : 0, body ? -1 : nest};
}

static b32 dwisfile(DwScope s)
{
    return !s.func && s.nest<0;
}

static DwScope dwaround(DwInfo *d, DwScope s)  // the one that it is in
{
    if (s.func) {
        return {0, dwnestof(d, (i32)dworigin(d, dwentry(d, s.func)).off)};
    }
    return s.nest<0 ? s : dwinner(d, d->nests[s.nest].func, d->nests[s.nest].up);
}

static b32 dwclear(DwInfo *d, DwScope s)  // what is in it is seen as if it were outside
{
    return s.nest>=0 && (!d->nests[s.nest].name || d->nests[s.nest].clear);
}

static DwDie dwscopedie(DwInfo *d, DwScope s)
{
    return dwisfile(s) ? DwDie{} : dwentry(d, s.func ? s.func : d->nests[s.nest].off);
}

static iz dwscopelen(Str whole)  // up to the name itself: of a::b<c::d>::e, 11
{
    iz  cut = whole.len;
    i32 in  = 0;  // <> that it is in
    for (; cut && (in || whole[cut-1]!=':'); cut--) {
        in += whole[cut-1]=='>' ? 1 : whole[cut-1]=='<' ? -1 : 0;
    }
    return cut;
}

// Whether what precedes a name (a::b::) is what a scope that has it is, or
// ends so, and then the scope that a is in; from the outermost on if that
// begins with ::. What is in a function has its name before it.
static b32 dwisin(DwInfo *d, DwScope *s, Str in)
{
    b32 whole = startswith(in, "::");
    in = cuthead(in, 2*whole);
    while (in.len) {
        if (!endswith(in, "::")) {
            return 0;  // a ':' alone
        }
        in = cuttail(in, 2);
        iz  beg = dwscopelen(in);
        u32 is  = dwhash(cuthead(in, beg));
        for (; dwclear(d, *s) && d->nests[s->nest].name!=is; *s = dwaround(d, *s)) {}
        u32 name = s->func ? dwhash(dwname(d, dwscopedie(d, *s))) : s->nest<0 ? 0 : d->nests[s->nest].name;
        if (!is || name!=is) {
            return 0;
        }
        *s = dwaround(d, *s);
        in = takehead(in, beg);
    }
    for (; dwclear(d, *s); *s = dwaround(d, *s)) {}
    return !whole || dwisfile(*s);
}

static b32 dwdeclared(DwInfo *d, DwDie *t)  // a class, defined elsewhere
{
    return dwisstruct(t->tag) && dwattr(d, t, DW_AT_declared).u;
}

// A class that is only declared, as its definition, if the module has just
// the one, or some that are of a size: C++ has its classes described with
// their constructors alone, or their first virtual function.
static DwDie dwdefined(DwInfo *d, DwDie t)
{
    u32 name = dwhash(dwname(d, t));
    iz  cap  = d->types.len;
    if (!name || !cap) {
        return t;
    }
    u64 full = dwfullname(d->nests, dwnestof(d, (i32)t.off), name);
    iz  k    = (iz)(full & (u64)(cap-1));
    for (; d->types[k] && d->work>=0; k = (k+1) & (cap-1)) {
        DwNest *n = &d->nests[d->types[k]-1];
        if (n->full == full) {
            return n->some ? t : dwentry(d, n->off);
        }
        d->work--;
    }
    return t;
}

// A type past its names and qualifiers, none for void.
static DwDie dwbare(DwInfo *d, DwDie t)
{
    for (i32 i = 0; i<DW_DEEP && dwnamesonly(t.tag); i++) {
        t = dwfollow(d, &t, DW_AT_type);
    }
    return dwnamesonly(t.tag) ? DwDie{} : dwdeclared(d, &t) ? dwdefined(d, t) : t;
}

// Whether it is a pointer to a member function, which is two words: the
// function's pointer, or for a virtual one its place in the class's table,
// and twice what to add to the object's address, and one if it is virtual.
static b32 dwismethod(DwInfo *d, DwDie *t)
{
    return t->tag==DW_TAG_memberptr &&
           dwbare(d, dwfollow(d, t, DW_AT_type)).tag==DW_TAG_functype;
}

static b32 dwispointer(u32 tag)
{
    return tag==DW_TAG_pointer || tag==DW_TAG_reference || tag==DW_TAG_rvalue;
}

static DwObj dwvariable(DwView *v, Arena *a, DwDie e);
static u64   dwinteger(DwView *v, DwObj *o, Str *why);
static ViewHit *viewhits(Arena *a);
static b32   viewruled(DwView *v, DwObj *o);

// How many an array has in its dimension after dim others, -1 if it isn't
// known, and whether there is another after it.
struct DwDim {
    b32 ok;
    b32 more;
    i64 count;
};

static DwDim dwdim(DwView *v, DwDie t, i32 dim)
{
    static u64 const want[] = {DW_AT_count, DW_AT_upper, DW_AT_lower};
    DwDim  r = {};
    DwKids k = dwkids(v->d, &t);
    for (DwDie e; (e = dwkid(v->d, &k)).tag;) {
        if (e.tag != DW_TAG_subrange) {
            continue;
        } else if (dim--) {
            if (dim < 0) {
                r.more = 1;
                break;
            }
            continue;
        }
        DwVal n[3] = {};
        dwattrs(v->d, &e, want, n, 3);
        r.ok    = 1;
        r.count = n[0].form ? dwnum(n[0], -1) : n[1].form ? dwnum(n[1], -2) + 1 : -1;
        r.count = r.count>0 ? r.count - (n[0].form ? 0 : dwnum(n[2], 0)) : r.count;
        DwDie at = dwref(v->d, e.u, n[0]);
        if (at.tag==DW_TAG_variable && v->count) {
            r.count = -1;  // of the type of such a count: it may be its own
        } else if (at.tag == DW_TAG_variable) {  // a VLA's, in a variable
            Arena a   = v->tmp;
            Str   why = {};
            v->count = 1;
            DwObj o   = dwvariable(v, &a, at);
            u64   len = dwinteger(v, &o, &why);
            v->count = 0;
            r.count  = why.len || len>>40 ? -1 : (i64)len;
        }
    }
    return r;
}

// A type's size in bytes, past dim of its dimensions: -1 if it isn't
// known.
static i64 dwbytesof(DwView *v, DwDie type, i32 dim = 0, i32 deep = 0)
{
    enum : i64 { MOST = (i64)1 << 40 };
    DwDie t = dwbare(v->d, type);
    i64   n = t.tag ? dwnum(dwattr(v->d, &t, DW_AT_size), -1) : -1;
    if (n>MOST || deep>8) {
        return -1;
    } else if (n>=0 && !dim) {
        return n;
    } else if (dwispointer(t.tag) || t.tag==DW_TAG_memberptr) {
        return t.u->asz * (dwismethod(v->d, &t) ? 2 : 1);
    } else if (t.tag == DW_TAG_enum) {
        return dwbytesof(v, dwfollow(v->d, &t, DW_AT_type), 0, deep+1);
    } else if (t.tag != DW_TAG_array) {
        return -1;
    }
    n = dwbytesof(v, dwfollow(v->d, &t, DW_AT_type), 0, deep+1);
    for (b32 more = 1; more && n>=0; dim++) {
        DwDim k = dwdim(v, t, dim);
        n    = !k.ok || k.count<0 || (n && k.count>MOST/n) ? -1 : n*k.count;
        more = k.more;
    }
    return n;
}

// A type as C writes it, or by the name it has: an array's past dim of
// its dimensions.
static b32  viewtypename(DwView *v, Buf *b, DwDie t, i32 deep);
static iz dwtypename(DwView *v, Buf *b, DwDie t, i32 dim = 0, i32 deep = 0);

static void dwparamnames(DwView *v, Buf *b, DwDie func, i32 deep)  // a function's
{
    putbyte(b, '(');
    DwKids k     = dwkids(v->d, &func);
    Str    sep   = {};
    b32    fixed = 0;  // it's a const method's
    for (DwDie e; b->len<=DW_VALUE && (e = dwkid(v->d, &k)).tag;) {
        DwDie of = dwfollow(v->d, &e, DW_AT_type);
        if (e.tag==DW_TAG_param && dwattr(v->d, &e, DW_AT_artificial).u) {  // this
            of    = dwbare(v->d, of);
            fixed = dwfollow(v->d, &of, DW_AT_type).tag == DW_TAG_const;
            continue;
        }
        print(b, sep);
        sep = ", ";
        if (e.tag == DW_TAG_param) {
            dwtypename(v, b, of, 0, deep+1);
        } else {
            print(b, "...");
        }
    }
    print(b, fixed ? Str(") const") : Str(")"));
}

// What a class of C++'s library has a name of its own for, as value_type:
// that says less than the type's, if this isn't of the library's making.
static DwDie dwaliased(DwInfo *d, DwDie t)
{
    DwDie r = t;
    for (i32 i = 0; i<DW_DEEP && r.tag==DW_TAG_typedef; i++) {
        DwScope s = {0, dwnestof(d, (i32)r.off)};
        b32     is = s.nest>=0 && d->nests[s.nest].size>=0;
        s = dwaround(d, s);
        if (!is || !dwisin(d, &s, "std::")) {
            break;
        }
        r = dwfollow(d, &r, DW_AT_type);
    }
    return startswith(dwname(d, r), "__") ? t : r;
}

// Have what was printed from a place on go to one before it.
static void dwinsert(Buf *b, iz at, iz from)
{
    iz turns[][2] = {{at, from}, {from, b->len}, {at, b->len}};
    for (iz i = 0; i < countof(turns); i++) {
        for (iz l = turns[i][0], r = turns[i][1]-1; l < r; l++, r--) {
            u8 c = b->data[l];
            b->data[l] = b->data[r];
            b->data[r] = c;
        }
    }
}

static Str dwgap(Buf *b, iz at)  // to come before a name or a * at that place
{
    return at && !cpin(" *&(", b->data[at-1]) ? Str(" ") : Str{};
}

static iz dwtypename(DwView *v, Buf *b, DwDie t, i32 dim, i32 deep)
{
    t = dim ? dwbare(v->d, t) : dwaliased(v->d, t);
    Str name = t.tag ? dwname(v->d, t) : Str("void");
    if (viewtypename(v, b, t, deep)) {
        return b->len;  // a template's
    } else if (name.len && !(t.tag==DW_TAG_typedef && find(name, "<")>0)) {
        print(b, utf8head(name, DW_VALUE));
        return b->len;
    } else if (deep>8 || b->len>DW_VALUE) {
        print(b, "...");
        return b->len;
    }
    DwDie of = dwfollow(v->d, &t, DW_AT_type);
    switch (t.tag) {
    case DW_TAG_const:
    case DW_TAG_volatile:
    case DW_TAG_restrict:
    case DW_TAG_atomic: {
        Str is = t.tag==DW_TAG_const    ? Str("const")    :
                 t.tag==DW_TAG_volatile ? Str("volatile") :
                 t.tag==DW_TAG_restrict ? Str("restrict") : Str("_Atomic");
        b32 last = dwispointer(of.tag);  // char *const
        print(b, last ? Str{} : is);
        print(b, last ? Str{} : Str(" "));
        iz at   = dwtypename(v, b, of, 0, deep+1);
        iz from = b->len;
        print(b, last ? is : Str{});
        dwinsert(b, at, from);
        return at + b->len - from;
    }
    case DW_TAG_typedef: return dwtypename(v, b, of, 0, deep+1);
    case DW_TAG_pointer:
    case DW_TAG_reference:
    case DW_TAG_rvalue:
    case DW_TAG_memberptr: {
        iz  at   = dwtypename(v, b, of, 0, deep+1);
        iz  from = b->len;
        b32 in   = at<from && cpin("[(", b->data[at]);
        print(b, dwgap(b, at));
        print(b, in ? Str("(") : Str{});
        if (t.tag == DW_TAG_memberptr) {
            dwtypename(v, b, dwfollow(v->d, &t, DW_AT_containing), 0, deep+1);
        }
        print(b, t.tag==DW_TAG_pointer   ? Str("*") :
                 t.tag==DW_TAG_reference ? Str("&") :
                 t.tag==DW_TAG_rvalue    ? Str("&&") : Str("::*"));
        print(b, in ? Str(")") : Str{});
        dwinsert(b, at, from);
        return at + b->len - from - in;
    }
    case DW_TAG_array: {
        iz at   = dwtypename(v, b, of, 0, deep+1);
        iz from = b->len;
        for (b32 more = 1; more && b->len<=DW_VALUE; dim++) {
            DwDim k = dwdim(v, t, dim);
            more = k.more;
            if (k.ok) {
                putbyte(b, '[');
                if (k.count >= 0) {
                    print(b, k.count);
                }
                putbyte(b, ']');
            }
        }
        dwinsert(b, at, from);
        return at;
    }
    case DW_TAG_functype: {
        iz at = dwtypename(v, b, of, 0, deep+1);
        if (at == b->len) {
            putbyte(b, ' ');
            at++;
        }
        iz from = b->len;
        dwparamnames(v, b, t, deep);
        dwinsert(b, at, from);
        return at;
    }
    case DW_TAG_struct: print(b, "struct {...}"); break;
    case DW_TAG_class:  print(b, "class {...}");  break;
    case DW_TAG_union:  print(b, "union {...}");  break;
    case DW_TAG_enum:   print(b, "enum {...}");   break;
    default:            print(b, "?");
    }
    return b->len;
}


// Where things are

// The bytes of memory at an address, null if they aren't all in it.
static Str dwmem(DwView *v, u64 at, i64 n)
{
    u64 most = (u64)v->mem.len;
    if (n<0 || at>most || (u64)n>most-at) {
        return {};
    }
    return {v->mem.data+(iz)at, (iz)n};
}

struct DwStack {   // an operand of an expression's
    u64 u;
    u64 hi;
    i32 size;
    b32 any;       // a constant, of any size: LLVM's may be of a 64-bit value
                   // for 32-bit addresses too, -1 as DW_OP_lit0, DW_OP_not
    b32 sign;      // as it was converted (DW_OP_convert)
    b32 word;      // one of Wasm's values, as it is
};

static u64 dwmask(u64 u, i32 size)
{
    return size>=8 ? u : u & (((u64)1 << 8*size) - 1);
}

static i64 dwsigned(u64 u, i32 size)
{
    if (size < 1) {
        return 0;
    }
    i32 s = size<8 ? 64 - 8*size : 0;
    return (i64)(u << s) >> s;
}

static b32 dwcompute(i32 op, DwStack *x, DwStack y)  // x op= y
{
    i32 size = x->any ? y.size : y.any || x->size>y.size ? x->size : y.size;
    if (op==0x24 && size<8 && y.u>=(u64)(8*size)) {
        size = 8;  // as LLVM extends a sign to 64 bits, or takes 32 for zeros
    } else if (op==0x1a && size<8 && ((x->any && !(x->u>>8*size)) || (y.any && !(y.u>>8*size)))) {
        x->u = dwmask(x->u, size) & dwmask(y.u, size);
        y.u  = x->u;
        size = x->size = y.size = 8;
    }
    x->size = x->any ? size : x->size;
    y.size  = y.any  ? size : y.size;
    x->u    = dwmask(x->u, x->size);
    y.u     = dwmask(y.u, y.size);
    x->any &= y.any;
    i64 a    = dwsigned(x->u, x->size);
    i64 b    = dwsigned(y.u, y.size);
    u64 u    = x->u;
    switch (op) {
    case 0x1a: u &= y.u; break;
    case 0x1b:
        if (!b || (b==-1 && a==I64MIN)) {
            return 0;
        }
        u = (u64)(a / b);
        break;
    case 0x1c: u -= y.u; break;
    case 0x1d:
        if (!y.u) {
            return 0;
        }
        u %= y.u;
        break;
    case 0x1e: u *= y.u; break;
    case 0x21: u |= y.u; break;
    case 0x22: u += y.u; break;
    case 0x24: u = y.u<64 ? u<<y.u : 0; break;
    case 0x25: u = y.u<64 ? u>>y.u : 0; break;
    case 0x26: u = (u64)(a >> (y.u<63 ? y.u : 63)); break;
    case 0x27: u ^= y.u; break;
    case 0x29: u = a == b; break;
    case 0x2a: u = a >= b; break;
    case 0x2b: u = a >  b; break;
    case 0x2c: u = a <= b; break;
    case 0x2d: u = a <  b; break;
    case 0x2e: u = a != b; break;
    default:   return 0;
    }
    x->size = size;
    x->u    = dwmask(u, size);
    x->hi   = 0;
    x->word = 0;
    return 1;
}

// What a location expression of a unit's comes to, for something of a
// type. Put together from pieces, its bytes are in the arena, with none
// where there isn't the room. A member's begins with the address of what
// has it (of).
static DwObj dwlocate(DwView *v, Arena *a, DwUnit *u, Str expr, DwDie type, i32 deep = 0,
                      DwObj *of = 0)
{
    DwObj   r     = {type};
    DwStack st[8] = {};
    i32     n     = of != 0;
    st[0].u    = of ? of->at : 0;
    st[0].size = u->asz;
    b32     value = 0;
    Str     here  = {};  // the value itself (DW_OP_implicit_value)
    iz      size  = 0;   // of the pieces so far
    b32     some  = 0;
    for (DwCur c = {expr}; c.at < expr.len;) {
        i32     op  = (i32)dwint(&c, 1);
        DwStack x   = {};
        b32     add = 1;     // x, to the operands
        x.size = u->asz;
        if (n==countof(st) || v->d->work-- < 0) {
            return dwnone(type, dwodd);
        }
        if (op>=0x30 && op<=0x4f) {
            x.u    = (u64)op - 0x30;  // lit
            x.size = 8;
            x.any  = 1;
        } else if (n>1 && op>=0x1a && op<=0x2e && op!=0x1f && op!=0x20 && op!=0x23) {
            n--;
            add = 0;
            if (!dwcompute(op, &st[n-1], st[n])) {
                return dwnone(type, dwodd);
            }
        } else switch (op) {
        case 0x03:                                                    // addr,
        case 0xa1:                                                    // addrx
            x.u = op==0x03 ? dwint(&c, u->asz) : dwaddrx(v->d, u, dwuleb(&c));
            if (x.u == dwmask(~(u64)0, u->asz)) {  // no address, for wasm-ld
                return dwnone(type, dwunused);
            }
            break;
        case 0xa2: x.u = dwaddrx(v->d, u, dwuleb(&c)); break;         // constx
        case 0x08:                                                    // const1u,
        case 0x09:                                                    // const1s, 2, 4, 8
        case 0x0a:
        case 0x0b:
        case 0x0c:
        case 0x0d:
        case 0x0e:
        case 0x0f:
        case 0x10:                                                    // constu,
        case 0x11: {                                                  // consts
            i32 k = 1 << (op-0x08)/2;
            x.u    = op==0x10 ? dwuleb(&c) : op==0x11 ? (u64)dwsleb(&c) : dwint(&c, k);
            x.u    = op<0x10 && op&1 ? (u64)dwsigned(x.u, k) : x.u;
            x.size = 8;
            x.any  = 1;
        } break;
        case 0x12:                                                    // dup
        case 0x14: {                                                  // over
            i32 k = op==0x12 ? 1 : 2;
            c.bad |= n < k;
            x = c.bad ? x : st[n-k];
        } break;
        case 0x13:                                                    // drop
            add    = 0;
            c.bad |= !n;
            n     -= !!n;
            break;
        case 0x16:                                                    // swap
            add    = 0;
            c.bad |= n < 2;
            if (!c.bad) {
                x       = st[n-1];
                st[n-1] = st[n-2];
                st[n-2] = x;
            }
            break;
        case 0x1f:                                                    // neg
        case 0x20:                                                    // not
        case 0x23: {                                                  // plus_uconst
            u64 k = op==0x23 ? dwuleb(&c) : 0;
            add    = 0;
            c.bad |= !n;
            if (!c.bad) {
                DwStack *t = &st[n-1];
                t->word = 0;
                t->u = dwmask(op==0x1f ? 0-t->u : op==0x20 ? ~t->u : t->u+k, t->size);
            }
        } break;
        case 0x06:                                                    // deref
        case 0x94: {                                                  // deref_size
            i32 k = op==0x06 ? u->asz : (i32)dwint(&c, 1);
            Str s = n && k>0 && k<=8 ? dwmem(v, st[n-1].u, k) : Str{};
            DwCur m = {s};
            add = 0;
            if (!s.len) {
                return dwnone(type, n ? dwlost : dwodd);
            }
            st[n-1] = {};
            st[n-1].u    = dwint(&m, k);
            st[n-1].size = k<u->asz ? u->asz : k;
        } break;
        case 0x91: {                                                  // fbreg
            i64 off = dwsleb(&c);
            if (v->early) {
                return dwnone(type, "its function has yet to set up its frame");
            }
            DwObj f = deep ? dwnone(type, dwodd) :
                      dwlocate(v, a, v->unit ? v->unit : u, v->frame, {}, 1);
            if (f.why.len || f.mem || f.bytes.len<u->asz) {
                return dwnone(type, f.why.len && f.why==v->unfit ? f.why : dwodd);
            }
            DwCur m = {f.bytes};
            x.u = dwint(&m, u->asz) + (u64)off;
        } break;
        case 0xed: {                                                  // WASM_location
            u64    kind = dwuleb(&c);
            u64    i    = kind==3 ? dwint(&c, 4) : dwuleb(&c);
            i32    of   = kind==1 || kind==3 ? DW_GLOBAL : kind==2 ? DW_OPERAND : DW_LOCAL;
            DwWord w    = kind>3 || c.bad ? DwWord{} : v->read(v->ctx, of, i);
            if (of==DW_LOCAL && v->unfit.len) {
                return dwnone(type, v->unfit);
            } else if (!w.ok || (deep && w.size!=u->asz)) {
                return dwnone(type, dwodd);
            }
            x.u    = w.u;
            x.hi   = w.hi;
            x.size = w.size;
            x.word = 1;
        } break;
        case 0xa8: {                                                  // convert
            u64 to = dwuleb(&c);
            add    = 0;
            c.bad |= !n;
            if (!c.bad) {
                DwVal    at = {DW_FORM_refudata, to};
                DwDie    t  = to ? dwref(v->d, u, at) : DwDie{};
                i64      k  = t.tag ? dwnum(dwattr(v->d, &t, DW_AT_size), 0) : u->asz;
                i64      as = t.tag ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
                DwStack *s  = &st[n-1];
                if (k<1 || k>8 || as==DW_ATE_float) {
                    return dwnone(type, dwodd);
                }
                s->u    = dwmask(s->sign ? (u64)dwsigned(s->u, s->size) : s->u, (i32)k);
                s->size = (i32)k;
                s->any  = 0;
                s->word = 0;
                s->sign = as==DW_ATE_signed || as==DW_ATE_char;
            }
        } break;
        case 0x96: add = 0; break;                                    // nop
        case 0x9f: add = 0; value = 1; break;                         // stack_value
        case 0x9e:                                                    // implicit_value
            add   = 0;
            value = 1;
            here  = dwbytes(&c, dwuleb(&c));
            break;
        case 0x93: {                                                  // piece
            u64 k = dwuleb(&c);
            add = 0;
            if (k > (u64)(DW_PIECES-size) || c.bad) {
                return dwnone(type, dwodd);
            } else if (!r.bytes.data) {
                if (!fits(a, 2*DW_PIECES)) {
                    return dwnone(type, dwodd);
                }
                r.bytes = {alloc<u8>(a, DW_PIECES), DW_PIECES};
                r.known = {alloc<u8>(a, DW_PIECES), DW_PIECES};
            }
            u8  raw[16];
            Str s = here;
            b32 lost = 0;
            u64 all  = n ? st[n-1].u : 0;
            if (!here.data && n && value && st[n-1].any && k<8 && all>>(8*k) && (i64)all>0) {
                u64 best = all >> (8*(size%(all>>32 ? 8 : 4)));  // where it was, aligned
                lost     = all<0x10000 && best!=all>>(8*(size%2)) && k<2;
                st[n-1].u = best;
            }
            if (lost) {
                // it may have been of 2 bytes, or 4
            } else if (!here.data && n && value) {
                for (i32 i = 0; i < 16; i++) {
                    raw[i] = (u8)((i<8 ? st[n-1].u : st[n-1].hi) >> (i%8 * 8));
                }
                s = {raw, k<16 ? (iz)k : 16};
                s = !st[n-1].any && (u64)st[n-1].size<k ? Str{} : s;  // it can't be all there
            } else if (!here.data && n) {
                s = dwmem(v, st[n-1].u, (i64)k);
            }
            for (iz i = 0; i<s.len && i<(iz)k; i++) {
                r.bytes[size+i] = s[i];
                r.known[size+i] = 1;
                some = 1;
            }
            size += (iz)k;
            n     = 0;
            value = 0;
            here  = {};
        } break;
        default: return dwnone(type, dwodd);
        }
        if (c.bad) {
            return dwnone(type, dwodd);
        } else if (add) {
            x.u = x.size==16 ? x.u : dwmask(x.u, x.size);
            st[n++] = x;
        }
    }
    if (u->version<4 && n==1 && st[0].word && !deep && !value) {
        // It's in one of Wasm's own, which has no address. The operation that
        // says so came with DWARF 4: before it, only the type tells a value
        // from a pointer to one
        DwDie t = dwbare(v->d, type);
        value = t.tag==DW_TAG_base || t.tag==DW_TAG_enum || dwispointer(t.tag);
    }
    if (r.bytes.data) {
        r.bytes.len = r.known.len = size;
        r.why = some ? Str{} : dwgone;
    } else if (here.data) {
        r.bytes = here;
    } else if (!n) {
        r.why = dwgone;
    } else if (value) {
        b32 cut = !st[n-1].any && dwbytesof(v, type)>st[n-1].size;
        if (cut || !fits(a, 32)) {
            return dwnone(type, dwodd);
        }
        r.bytes = {alloc<u8>(a, 16), 16};
        for (i32 i = 0; i < 16; i++) {
            r.bytes[i] = (u8)((i<8 ? st[n-1].u : st[n-1].hi) >> (i%8 * 8));
        }
    } else {
        r.mem = 1;
        r.at  = dwmask(st[n-1].u, u->asz);
    }
    return r;
}

// A variable or a parameter, by its entry.
static DwObj dwvariable(DwView *v, Arena *a, DwDie e)
{
    static u64 const want[] = {
        DW_AT_type, DW_AT_location, DW_AT_value, DW_AT_origin, DW_AT_spec,
    };
    DwInfo *d    = v->d;
    DwDie   type = {};
    DwVal   loc  = {};
    DwVal   val  = {};
    DwUnit *u    = e.u;
    for (i32 i = 0; i<4 && e.tag; i++) {
        DwVal t[5] = {};
        dwattrs(d, &e, want, t, 5);
        type = type.tag ? type : dwref(d, e.u, t[0]);
        if (!loc.form && !val.form) {
            loc = t[1];
            val = t[2];
            u   = e.u;
        }
        e = dwref(d, e.u, t[3].form ? t[3] : t[4]);
    }
    if (val.form && !val.s.data) {
        // A number has no more than 8 bytes of one. And for an array, a
        // struct or a union that begins as zeros and is written to later,
        // clang gives a 0 for all of its life.
        u32 tag = dwbare(d, type).tag;
        if (dwbytesof(v, type)>8 || (!val.u && (tag==DW_TAG_array || dwisstruct(tag)))) {
            return dwnone(type, dwgone);
        }
    }
    if (val.form) {
        DwObj r = {type};
        r.bytes = val.s;
        if (!r.bytes.data && fits(a, 16)) {
            r.bytes = {alloc<u8>(a, 8), 8};
            for (i32 i = 0; i < 8; i++) {
                r.bytes[i] = (u8)(val.u >> 8*i);
            }
        }
        return r;
    } else if (!loc.form) {
        return dwnone(type, dwgone);
    } else if (loc.s.data) {
        return dwlocate(v, a, u, loc.s, type);
    }
    DwList l = dwlist(d, u, loc, 1);
    DwObj  r = dwnone(type, "optimized away here");
    b32    any = 0;
    for (DwRange k; !any && (k = dwrange(d, &l)).ok;) {
        if (k.lo<=v->pc && v->pc<k.hi && k.expr.len) {
            r   = dwlocate(v, a, u, k.expr, type);
            any = 1;
        }
    }
    return r;
}

// What is at an offset of another.
static DwObj dwwithin(DwObj *o, i64 off, DwDie type)
{
    DwObj r = *o;
    r.type = type;
    r.dim  = 0;
    r.raw  = 0;
    r.bit  = r.bits = 0;
    if (o->mem) {
        r.at += (u64)off;
    } else if (o->why.len) {
        // as it is
    } else if (off<0 || off>o->bytes.len) {
        r.why = off<0 ? dwodd : dwgone;
    } else {
        r.bytes = cuthead(o->bytes, (iz)off);
        r.known = o->known.data ? cuthead(o->known, (iz)off) : Str{};
    }
    return r;
}

// An object's first bytes, or why they can't be had. A place that is but
// the beginning's (dwlocate) says nothing of the rest.
static Str dwload(DwView *v, DwObj *o, i64 n, Str *why)
{
    Str r = {};
    *why = o->why;
    if (o->why.len) {
        return r;
    } else if (o->mem) {
        r    = dwmem(v, o->at, n);
        *why = r.data ? Str{} : n<0 ? Str("its size isn't known") : dwlost;
        return r;
    } else if (n < 0) {
        *why = "its size isn't known";
        return r;
    }
    iz here = n<o->bytes.len ? (iz)n : o->bytes.len;
    iz some = o->known.data ? 0 : here;
    for (iz i = 0; i<here && o->known.data; i++) {
        some += o->known[i];
    }
    if (some == n) {
        return takehead(o->bytes, here);
    }
    *why = some ? dwsome : dwgone;
    return r;
}

// Why nothing of something can be read, null if there is no such reason.
static Str dwunread(DwView *v, DwObj *o)
{
    Str   why = o->why;
    i64   n   = o->bits ? (o->bit + o->bits + 7)/8 : dwbytesof(v, o->type, o->dim);
    DwDie t   = dwbare(v->d, o->type);
    if (!why.len && n>0) {
        dwload(v, o, n, &why);
        why = why==dwsome && (t.tag==DW_TAG_array || dwisstruct(t.tag)) ? Str{} : why;
    } else if (!why.len && dwdeclared(v->d, &t) && !viewruled(v, o)) {
        why = dwforeign;
    }
    return why;
}

// A bit-field's bits, of 128 at most.
static u128 dwfield(DwView *v, DwObj *o, Str *why)
{
    Str  s = dwload(v, o, (o->bit + o->bits + 7)/8, why);
    u128 r = 0;
    for (i32 i = 0; i<o->bits && s.len; i++) {
        i32 k = o->bit + i;
        r |= (u128)(s[k/8]>>(k%8) & 1) << i;
    }
    return r;
}

// A number's bits, or a pointer's, an enumerator's: at most 8 bytes,
// zero-extended. A bit field's are its own alone.
static u64 dwbits(DwView *v, DwObj *o, Str *why)
{
    i64 n = o->bits ? 0 : dwbytesof(v, o->type, o->dim);
    if (n>8 || o->bits>64) {
        *why = "it isn't a number";
        return 0;
    } else if (o->bits) {
        return (u64)dwfield(v, o, why);
    }
    DwCur c = {dwload(v, o, n, why)};
    return dwint(&c, (i32)c.b.len);
}

static b32 dwissigned(DwView *v, DwDie type)
{
    DwDie t = dwbare(v->d, type);
    for (i32 i = 0; i<4 && t.tag==DW_TAG_enum; i++) {
        t = dwbare(v->d, dwfollow(v->d, &t, DW_AT_type));
    }
    i64 as = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    return as==DW_ATE_signed || as==DW_ATE_char;
}

// An integer's value, sign-extended if its type has a sign.
static u64 dwinteger(DwView *v, DwObj *o, Str *why)
{
    DwDie t  = dwbare(v->d, o->type);
    i64   as = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    if ((t.tag!=DW_TAG_base && t.tag!=DW_TAG_enum) || as==DW_ATE_float || as==DW_ATE_complex ||
            as==DW_ATE_csigned || as==DW_ATE_cunsigned) {
        *why = o->why.len ? o->why : Str("it isn't an integer");
        return 0;
    }
    u64 r = dwbits(v, o, why);
    if (!why->len && dwissigned(v, o->type)) {
        i32 bits = o->bits ? o->bits : 8*(i32)dwbytesof(v, o->type);
        r = bits>0 && bits<64 ? (u64)((i64)(r<<(64-bits)) >> (64-bits)) : r;
    }
    return r;
}

// What a pointer, or a reference, is to.
static DwObj dwderef(DwView *v, DwObj *o)
{
    DwDie t = dwbare(v->d, o->type);
    if (o->why.len) {
        return *o;
    } else if (!dwispointer(t.tag)) {
        return dwnone({}, "it isn't a pointer");
    }
    DwObj r  = {dwfollow(v->d, &t, DW_AT_type)};
    r.mem   = 1;
    r.raw   = o->raw;
    r.radix = o->radix;
    r.at    = dwbits(v, o, &r.why);
    r.why   = r.why.len ? r.why : !r.at ? dwnull : Str{};
    return r;
}

// What a reference is to, and anything else as it is.
static DwObj dwreferred(DwView *v, DwObj o)
{
    for (i32 i = 0; i<4 && !o.why.len; i++) {
        u32 tag = dwbare(v->d, o.type).tag;
        if (tag!=DW_TAG_reference && tag!=DW_TAG_rvalue) {
            break;
        }
        o = dwderef(v, &o);
    }
    return o;
}

// An array's element, past those of its dimensions that it went by, or
// what is there past a pointer.
static DwObj dwelement(DwView *v, DwObj *o, i64 i)
{
    DwDie t = dwbare(v->d, o->type);
    if (dwispointer(t.tag)) {
        DwObj at = dwderef(v, o);
        i64   n  = dwbytesof(v, at.type);
        if (n<=0 && !at.why.len) {
            return dwnone(at.type, "the size of what it points to isn't known");
        }
        u64 off = (u64)i * (u64)(n>0 ? n : 0);
        return dwwithin(&at, (i64)off, at.type);
    } else if (t.tag != DW_TAG_array) {
        return dwnone({}, "it has no elements");
    }
    DwDim dim = dwdim(v, t, o->dim);
    i64   n   = dim.more ? dwbytesof(v, o->type, o->dim+1)
                         : dwbytesof(v, dwfollow(v->d, &t, DW_AT_type));
    if (n < 0) {
        return dwnone({}, "the size of its elements isn't known");
    }
    u64   off = (u64)i * (u64)n;
    DwObj r   = dwwithin(o, (i64)off, dim.more ? o->type : dwfollow(v->d, &t, DW_AT_type));
    r.dim = dim.more ? o->dim + 1 : 0;
    if (i<0 || (dim.count>=0 && i>=dim.count)) {
        r.why = dwpast;
    }
    return r;
}


// What is in a struct

struct DwPart {
    Str   name;
    DwObj o;
    i32   base;     // how many bases away it is, 0 for the class's own
    b32   variant;  // the one that an enum of Rust's is
    b32   part;     // a base class as a whole, as it has a view
    i32   of;       // the class that has it, by its entry
    u64   shared;   // where the virtual base is that it's in, or 0
};

// A member, at its place in what has it.
static DwObj dwmember(DwView *v, DwObj *o, DwDie *e)
{
    static u64 const want[] = {
        DW_AT_type, DW_AT_member, DW_AT_bitsize, DW_AT_databit, DW_AT_bitoffset, DW_AT_size,
    };
    DwVal at[6] = {};
    dwattrs(v->d, e, want, at, 6);
    DwDie type = dwref(v->d, e->u, at[0]);
    i64   off  = dwnum(at[1], 0);
    if (at[1].s.len) {  // an expression, as for all in version 2
        DwCur c = {at[1].s};
        off = dwint(&c, 1)==0x23 ? (i64)dwuleb(&c) : 0;
        if (at[1].s[0]!=0x23 || c.bad || c.at<c.b.len) {  // a virtual base
            Arena t = v->tmp;
            DwObj r = o->why.len ? dwnone(type, o->why) :
                      !o->mem    ? dwnone(type, dwodd)  :
                                   dwlocate(v, &t, e->u, at[1].s, type, 1, o);
            return r.why.len || r.mem ? r : dwnone(type, dwodd);
        }
    }
    i64 bits = dwnum(at[2], 0);
    if (bits <= 0) {
        return dwwithin(o, off, type);
    } else if (bits > 128) {
        return dwnone(type, o->why.len ? o->why : dwwide);
    }
    i64 bit = dwnum(at[3], 0);
    if (!at[3].form) {  // from the top of what it is stored in
        i64 size = at[5].form ? dwnum(at[5], 0) : dwbytesof(v, type);
        bit = 8*(size>0 && size<=16 ? size : 0) - dwnum(at[4], 0) - bits;
    }
    bit = bit>=0 && bit<(i64)1<<40 ? bit : 0;
    DwObj r = dwwithin(o, off + bit/8, type);
    r.bit  = (i32)(bit % 8);
    r.bits = (i32)bits;
    return r;
}

// A class's name without its arguments.
static Str dwbasename(DwInfo *d, DwDie t)
{
    Str r = dwname(d, t);
    iz  n = find(r, "<");
    return n>0 ? takehead(r, n) : r;
}

// Add what is in a struct, a class or a union, up to most in all: what is
// in a member without a name, or in a base, as if it were its own, and of
// Rust's enums the variant that it is.
static Slice<DwPart> dwparts(DwView *v, Arena *a, DwObj *o, Slice<DwPart> r, iz most,
                             i32 deep = 0, i32 base = 0, u64 shared = 0);

static b32 dwroom(Arena *a, Slice<DwPart> r, iz most)  // for another
{
    return r.len<most && fits(a, (2*r.len+8)*(iz)sizeof(DwPart));
}

static Slice<DwPart> dwparts(DwView *v, Arena *a, DwObj *o, Slice<DwPart> r, iz most, i32 deep,
                             i32 base, u64 shared)
{
    DwInfo        *d = v->d;
    DwDie          t = dwbare(d, o->type);
    Slice<DwField> f = dwfields(d, t);
    for (iz i = 0; i<f.len && deep<16 && dwroom(a, r, most) && d->work>=0; i++) {
        DwDie e = dwdie(d, t.u, f[i].off);
        if (e.tag==DW_TAG_member || e.tag==DW_TAG_inherit) {
            DwPart p = {};
            p.o    = dwmember(v, o, &e);
            p.name = e.tag==DW_TAG_member ? dwname(d, e) : viewruled(v, &p.o) ?
                     dwbasename(d, dwbare(d, p.o.type)) : Str{};
            p.part = e.tag==DW_TAG_inherit;
            p.base = base + p.part;
            p.of   = (i32)t.off;
            b32 again = 0;
            p.shared = p.part && p.o.mem && dwattr(d, &e, DW_AT_virtual).u ? p.o.at : shared;
            for (iz k = 0; k<r.len && p.shared!=shared && !again; k++) {
                again = r[k].shared == p.shared;
            }
            if (again) {
                // it's the same as another base's
            } else if (p.name.len) {
                r = push(a, r, p);
            } else if (dwisstruct(dwbare(d, p.o.type).tag)) {
                r = dwparts(v, a, &p.o, r, most, deep+1, p.base, p.shared);
            }
        } else if (e.tag == DW_TAG_variants) {
            DwDie by   = dwfollow(d, &e, DW_AT_discr);
            Str   why  = {};
            DwObj what = by.tag ? dwmember(v, o, &by) : dwnone({}, dwodd);
            u64   is   = dwbits(v, &what, &why);
            DwDie best = {};
            DwKids ks  = dwkids(d, &e);
            for (DwDie w; (w = dwkid(d, &ks)).tag;) {
                if (w.tag == DW_TAG_variant) {
                    DwVal n    = dwattr(d, &w, DW_AT_discrvalue);
                    i64   size = by.tag ? dwbytesof(v, what.type) : -1;
                    b32   it   = n.form && !why.len && size>0 && size<=8 &&
                                 dwmask(n.u, (i32)size)==is;
                    best = it || (!n.form && !best.tag) ? w : best;
                    if (it) {
                        break;
                    }
                }
            }
            ks = dwkids(d, &best);
            for (DwDie w; dwroom(a, r, most) && (w = dwkid(d, &ks)).tag;) {
                if (w.tag == DW_TAG_member) {
                    DwPart p = {};
                    p.name    = dwname(d, w);
                    p.o       = dwmember(v, o, &w);
                    p.variant = 1;
                    r = p.name.len ? push(a, r, p) : r;
                }
            }
        }
    }
    return r;
}

// The member that a name is of, or -1: a class's own hides its bases'.
static iz dwpart(DwView *v, Slice<DwPart> p, Str name)
{
    iz r = -1;
    for (iz i = 0; i<p.len && (r<0 || p[r].base); i++) {
        r = p[i].name==name && (r<0 || p[i].base<p[r].base) ? i : r;
    }
    v->d->work -= p.len/4;
    return r;
}

// Whether a member's name says that it is how many there are, or for how
// many there is room.
static b32 dwcounts(Str name, b32 room)
{
    static Str const names[] = {"len", "length", "size", "count", "num", "n"};
    for (; startswith(name, "_"); name = cuthead(name, 1)) {}
    for (; endswith(name, "_"); name = cuttail(name, 1)) {}
    b32 r = room ? equalfold(takehead(name, name.len<3 ? name.len : 3), "cap")
                 : name.len>3 && equalfold(taketail(name, 3), "len");
    for (i32 i = 0; i<countof(names) && !room; i++) {
        r |= equalfold(name, names[i]);
    }
    return r;
}

// Something that is no more than a pointer and how many it points to, and
// for how many there is room: C's strings that have their length, Rust's
// and Zig's slices, Go's. All of them have to be in memory. None that is to
// show as it is (DwObj.raw).
struct DwSlice {
    b32   ok;
    DwObj data;  // the pointer
    DwDie type;  // of what it is to
    i64   len;
    Str   all;   // the bytes of all
};

static DwSlice dwslice(DwView *v, Arena scratch, DwObj *o)
{
    DwSlice r = {};
    DwDie   t = dwbare(v->d, o->type);
    b32     is = t.tag==DW_TAG_struct || t.tag==DW_TAG_class;
    if (!is || o->raw || o->why.len || !fits(&scratch, 4096)) {
        return r;
    }
    Slice<DwPart> p    = dwparts(v, &scratch, o, {}, 5);
    b32           ptr  = 0;
    b32           len  = 0;
    b32           room = 0;
    iz            same = 0;  // that pointer again, as a union has it to another type
    for (iz i = 0; i<p.len && p.len<5; i++) {
        DwDie of  = dwbare(v->d, p[i].o.type);
        Str   why = {};
        if (of.tag==DW_TAG_pointer && ptr && p[i].o.mem==r.data.mem && p[i].o.at==r.data.at &&
                p[i].o.bytes.data==r.data.bytes.data &&
                dwbytesof(v, dwfollow(v->d, &of, DW_AT_type))==dwbytesof(v, r.type)) {
            same++;
        } else if (of.tag==DW_TAG_pointer && !ptr) {
            ptr    = 1;
            r.data = p[i].o;
            r.type = dwfollow(v->d, &of, DW_AT_type);
        } else if (dwcounts(p[i].name, 0) && !len) {
            r.len = (i64)dwinteger(v, &p[i].o, &why);
            len   = !why.len && r.len>=0;
        } else {
            room = dwcounts(p[i].name, 1);
        }
    }
    i64 each = dwbytesof(v, r.type);
    if (ptr && len && p.len<5 && 2+room+same==p.len && each>0 && r.len<=v->mem.len/each) {
        Str why = {};
        u64 at  = dwbits(v, &r.data, &why);
        r.all = why.len ? Str{} : dwmem(v, at, r.len*each);
        r.ok  = r.all.data && (at || !r.len) && dwbare(v->d, r.type).off!=t.off;
    }
    return r;
}


// Values as text

// A string's, as C writes one, the rest left out past most bytes.
static void dwquote(Buf *b, Str s, iz most, b32 whole)
{
    putbyte(b, '"');
    iz beg = b->len;
    iz i   = 0;
    while (i<s.len && b->len-beg<most) {
        iz  at = i;
        i32 c  = utf8strict(s, &i);
        u8  k  = s[at];
        if (c<0 || (c>=0xd800 && c<=0xdfff) || c==0x7f || (c<0x20 && c!='\n' && c!='\r' &&
                c!='\t' && c)) {
            print(b, "\\x");
            printhex(b, k, 2);
            i = at + 1;
        } else if (c=='"' || c=='\\') {
            putbyte(b, '\\');
            putbyte(b, k);
        } else if (c < 0x20) {
            b32 more = i<s.len && digit(s[i]);  // which \0 would have for its own
            print(b, c=='\n' ? Str("\\n") : c=='\r' ? Str("\\r") : c=='\t' ? Str("\\t") :
                     more    ? Str("\\x00") : Str("\\0"));
        } else {
            print(b, takehead(cuthead(s, at), i-at));
        }
    }
    putbyte(b, '"');
    if (i<s.len || !whole) {
        print(b, "...");
    }
}

static void dwunsigned(Buf *b, u64 v)
{
    if (v > (u64)I64MAX) {
        print(b, (i64)(v/10));
        v %= 10;
    }
    print(b, (i64)v);
}

static void dwhex(Buf *b, u64 v)
{
    print(b, "0x");
    printhex(b, v, hexdigits(v));
}

static void dwradix(Buf *b, u64 v, i32 radix)
{
    if (radix == 16) {
        dwhex(b, v);
        return;
    }
    print(b, "0b");
    i32 n = 64;
    for (; n>1 && !(v>>(n-1)); n--) {}
    for (; n; n--) {
        putbyte(b, (u8)('0' + (v>>(n-1) & 1)));
    }
}

// A whole number, its lowest bits first: a float's take 1,082 at most, and
// those that a float is read by 1,227 (nearest, in command.cpp).
struct DwBig {
    u32 w[40];
};

static void bigscale(DwBig *x, u32 base, i32 n)  // by base^n, of 2 or 10
{
    i32 step = base==2 ? 30 : 9;
    u32 most = base==2 ? 1u<<30 : 1000000000;
    while (n > 0) {
        u32 k = most;
        if (n < step) {
            for (k = 1; n > 0; n--) k *= base;
        }
        n -= step;
        u64 carry = 0;
        for (i32 i = 0; i < countof(x->w); i++) {
            carry  += (u64)x->w[i] * k;
            x->w[i] = (u32)carry;
            carry >>= 32;
        }
        assert(!carry);
    }
}

static void bigadd(DwBig *x, DwBig *y, i32 sign)  // x += y, or less it
{
    i64 carry = 0;
    for (i32 i = 0; i < countof(x->w); i++) {
        carry  += (i64)x->w[i] + sign*(i64)y->w[i];
        x->w[i] = (u32)carry;
        carry >>= 32;
    }
}

static i32 bigcompare(DwBig *x, DwBig *y)
{
    i32 i = countof(x->w) - 1;
    for (; i && x->w[i]==y->w[i]; i--) {}
    return x->w[i]<y->w[i] ? -1 : x->w[i]>y->w[i];
}

// A float of 2, 4 or 8 bytes, by the fewest digits that no other of its
// kind is nearer to (Steele and White's way, with whole numbers).
static void dwfloat(Buf *b, f64 v, i32 size)
{
    i32 less = size==8 ? 0 : size==4 ? 29 : 42;           // bits that it has not
    i32 low  = size==8 ? -1074 : size==4 ? -149 : -24;    // its last bit's, at least
    if (v!=v || v-v!=0) {
        print(b, v!=v ? Str("nan") : v<0 ? Str("-inf") : Str("inf"));
        return;
    }
    // m * 2^e, in as many bits as its kind has
    u64 bits;
    copybytes(&bits, &v, 8);
    print(b, bits>>63 ? Str("-") : Str{});
    i32 e = (i32)(bits>>52 & 0x7ff);
    u64 m = bits & (((u64)1<<52) - 1);
    m |= e ? (u64)1<<52 : 0;
    e  = (e ? e : 1) - 1075 + less;
    m >>= less;
    for (; e < low; e++) m >>= 1;
    if (!m) {
        putbyte(b, '0');
        return;
    }

    // It is r/s, and up/s and down/s are half the way to those next to it
    b32   edge = !(m & (m-1)) && e>low;
    DwBig r = {}, s = {}, up = {}, down = {};
    r.w[0]  = (u32)m;
    r.w[1]  = (u32)(m >> 32);
    s.w[0]  = up.w[0] = down.w[0] = 1;
    bigscale(&r,    2, 1 + edge + (e>0 ? e : 0));
    bigscale(&s,    2, 1 + edge + (e<0 ? -e : 0));
    bigscale(&up,   2, edge + (e>0 ? e : 0));
    bigscale(&down, 2, e>0 ? e : 0);
    i32 top = e + 63 - __builtin_clzll(m);  // floor(log2)
    i32 e10 = (top*78913) >> 18;            // floor(log10), or one less
    bigscale(&s,    10,  e10);
    bigscale(&r,    10, -e10);
    bigscale(&up,   10, -e10);
    bigscale(&down, 10, -e10);
    b32   even = !(m & 1);
    DwBig t    = s;
    bigscale(&t, 10, 1);
    DwBig sum = r;
    bigadd(&sum, &up, 1);
    if (bigcompare(&sum, &t)+even > 0) {
        s = t;
        e10++;
    }
    u8  digits[20];
    i32 n = 0;
    for (b32 more = 1; more && n<countof(digits);) {
        u8 d = '0';
        for (; bigcompare(&r, &s) >= 0; d++) {
            bigadd(&r, &s, -1);
        }
        sum = r;
        bigadd(&sum, &up, 1);
        b32 low  = bigcompare(&r, &down) < even;
        b32 high = bigcompare(&sum, &s)+even > 0;
        if (low && high) {  // to the nearer, or the even one
            sum = r;
            bigadd(&sum, &r, 1);
            high = bigcompare(&sum, &s)+(d & 1) > 0;
        }
        digits[n++] = (u8)(d + (high ? 1 : 0));
        more = !low && !high;
        bigscale(&r,    10, 1);
        bigscale(&up,   10, 1);
        bigscale(&down, 10, 1);
    }
    printdigits(b, digits, n, e10);
}

// A half's, exactly.
static f64 dwhalf(u64 u)
{
    i32 e = (i32)(u>>10 & 31);
    f64 r = (f64)(i64)(e ? (u&1023) | 1024 : u&1023);
    if (e == 31) {
        r = 1e308 * 10;
        r = u&1023 ? r-r : r;
    }
    for (i32 i = e ? e : 1; e<31 && i<25; i++) r /= 2;
    for (i32 i = e; e<31 && i>25; i--) r *= 2;
    return u>>15 & 1 ? -r : r;
}

// The double nearest to a quadruple. It fits if it is in a double's range.
struct DwQuad {
    f64 f;
    b32 fits;
};

static DwQuad dwquadf(u64 lo, u64 hi)
{
    i32 e    = (i32)(hi>>48 & 0x7fff);
    u64 m    = (hi & (((u64)1 << 48) - 1))<<4 | lo>>60;  // of a double's size,
    u64 rest = lo << 4;                                  // and what is past it
    b32 big  = e!=0x7fff && e>=16383+1024;
    b32 tiny = e < 16383-1022;
    DwQuad q = {};
    q.fits = !big && !(tiny && (e || m || rest));
    u64 r = (u64)(e==0x7fff || big ? 2047 : tiny ? 0 : e-16383+1023)<<52 | (big || tiny ? 0 : m);
    b32 up = q.fits && e!=0x7fff && rest>>63 && (rest<<1 || r&1);
    r += up;
    r |= e==0x7fff && rest;
    r |= hi>>63 << 63;
    copybytes(&q.f, &r, 8);
    return q;
}

// A quadruple: as the double nearest to it, or as C's %La has it where it
// is out of a double's range.
static void dwquad(Buf *b, u64 lo, u64 hi)
{
    DwQuad q    = dwquadf(lo, hi);
    i32    e    = (i32)(hi>>48 & 0x7fff);
    u64    m    = (hi & (((u64)1 << 48) - 1))<<4 | lo>>60;
    u64    rest = lo << 4;
    if (!q.fits) {
        print(b, hi>>63 ? Str("-0x") : Str("0x"));
        putbyte(b, e ? '1' : '0');
        putbyte(b, '.');
        printhex(b, m, 13);
        printhex(b, rest>>4, 15);
        for (; b->data[b->len-1] == '0'; b->len--) {}
        b->len -= b->data[b->len-1] == '.';
        putbyte(b, 'p');
        print(b, (i64)(e ? e : 1) - 16383);
        return;
    }
    dwfloat(b, q.f, 8);
}

// An integer of more than 8 bytes, or a part of a complex one: in decimal
// if it would fit in 8, else all of it.
static void dwwhole(Buf *b, Str s, b32 sign)
{
    iz    n   = s.len;
    DwCur c   = {s};
    u64   u   = dwint(&c, n<8 ? (i32)n : 8);
    b32   neg = sign && n && s[n-1]>>7;
    b32   all = 1;  // what is past the 8 says no more
    for (iz i = 8; i < n; i++) {
        all &= s[i] == (neg ? 0xff : 0);
    }
    all &= n<=8 || !sign || (u>>63 != 0)==neg;
    if (all && sign) {
        print(b, dwsigned(u, n<8 ? (i32)n : 8));
    } else if (all) {
        dwunsigned(b, u);
    } else {
        for (; n>1 && !s[n-1]; n--) {}
        print(b, "0x");
        printhex(b, s[n-1], s[n-1]<16 ? 1 : 2);
        for (n--; n; n--) {
            printhex(b, s[n-1], 2);
        }
    }
}

// Print a whole number, as a format or else the user has them.
static void dwformatted(DwView *v, Buf *b, DwObj *o, u64 u, b32 sign)
{
    i32 radix = v->radix ? v->radix : v->hex ? 16 : 10;
    if (radix != 10) {
        i32 n = o->bits ? o->bits : (i32)(8*dwbytesof(v, o->type));
        dwradix(b, n>0 && n<64 ? u & (((u64)1<<n) - 1) : u, radix);
    } else if (sign) {
        print(b, (i64)u);
    } else {
        dwunsigned(b, u);
    }
}

static void dwbasevalue(DwView *v, Buf *b, DwObj *o, DwDie t)
{
    u64 as   = (u64)dwnum(dwattr(v->d, &t, DW_AT_encoding), 0);
    i64 size = o->bits>64 ? 16 : o->bits ? 8 : dwbytesof(v, o->type);
    Str why  = {};
    b32 pair = as==DW_ATE_csigned || as==DW_ATE_cunsigned;
    if (pair || (size>8 && as!=DW_ATE_float && as!=DW_ATE_complex)) {
        u128 all = o->bits ? dwfield(v, o, &why) : 0;
        i32  up  = o->bits ? 128 - o->bits : 0;
        all = as==DW_ATE_signed ? (u128)((i128)(all<<up)>>up) : all;
        Str s    = !o->bits ? dwload(v, o, size, &why) : Str{(u8 *)&all, why.len ? 0 : 16};
        iz  each = pair ? s.len/2 : s.len;
        b32 sign = as==DW_ATE_signed || as==DW_ATE_csigned;
        if (why.len || each>DW_STRING/2) {
            print(b, why.len ? why : dwwide);
            return;
        }
        dwwhole(b, takehead(s, each), sign);
        if (pair) {
            print(b, " + ");
            dwwhole(b, cuthead(s, each), sign);
            putbyte(b, 'i');
        }
        return;
    } else if (as==DW_ATE_float || as==DW_ATE_complex) {
        i32 parts = as==DW_ATE_complex ? 2 : 1;
        i64 each  = size/parts;
        i32 bits  = each>0 && each<8 ? 8*(i32)each : 64;  // of lo, with the sign
        Str s     = dwload(v, o, size, &why);
        if (why.len) {
            print(b, why);
            return;
        }
        for (i32 i = 0; i < parts; i++) {
            DwCur c  = {cuthead(s, (iz)(i*each))};
            u64   lo = dwint(&c, each<8 ? (i32)each : 8);
            u64   hi = each==16 ? dwint(&c, 8) : 0;
            f64   f  = 0;
            f32   g  = 0;
            u32   lo32 = (u32)lo;
            b32   neg  = (each==16 ? hi>>63 : lo>>(bits-1) & 1) != 0;
            if (i) {
                print(b, neg ? Str(" - ") : Str(" + "));
                hi &= ~((u64)neg << 63);
                lo &= ~(each<16 ? (u64)neg << (bits-1) : 0);
                lo32 = (u32)lo;
            }
            if (each == 16) {
                dwquad(b, lo, hi);
            } else if (each==8 || each==4 || each==2) {
                if (each == 8) {
                    copybytes(&f, &lo, 8);
                } else if (each == 4) {
                    copybytes(&g, &lo32, 4);
                    f = g;
                } else {
                    f = dwhalf(lo);
                }
                dwfloat(b, f, (i32)each);
            } else {
                dwhex(b, lo);
            }
            print(b, i ? Str("i") : Str{});
        }
        return;
    }
    u64 u = as==DW_ATE_address || as==DW_ATE_boolean ? dwbits(v, o, &why) : dwinteger(v, o, &why);
    if (why.len) {
        print(b, why);
    } else if (as==DW_ATE_boolean && u<=1) {
        print(b, u ? Str("true") : Str("false"));
    } else if (as == DW_ATE_address) {
        dwhex(b, u);
    } else {
        dwformatted(v, b, o, u, as==DW_ATE_signed || as==DW_ATE_char);
    }
    b32 ch = as==DW_ATE_char || as==DW_ATE_uchar || as==DW_ATE_utf;
    if (ch && !why.len && u>=0x20 && u!=0x7f && u<=(as==DW_ATE_utf && size>1 ? 0x10ffff : 0x7e)) {
        u8 raw[4];
        print(b, " '");
        print(b, Str{raw, utf8encode(raw, (i32)u)});
        putbyte(b, '\'');
    }
}

// An enumerator's name, or those of the flags that it has together: as a
// number only if a format asks for that.
static void dwenumvalue(DwView *v, Buf *b, DwObj *o, DwDie t)
{
    Str    why  = {};
    u64    u    = dwinteger(v, o, &why);
    if (why.len) {
        print(b, why);
        return;
    } else if (v->radix) {
        dwformatted(v, b, o, u, dwissigned(v, o->type));
        return;
    }
    i64    size = dwbytesof(v, o->type);
    i32    n    = size>0 && size<8 ? (i32)size : 8;
    u64    left = dwmask(u, n);
    iz     beg  = b->len;
    DwEnum *hit = v->enums ? &v->enums[((u64)t.off ^ left) & (DW_ENUMS-1)] : 0;
    if (hit && hit->type==(i32)t.off && hit->value==left) {
        print(b, utf8head(dwname(v->d, dwdie(v->d, t.u, hit->off)), DW_VALUE));
        return;
    }
    DwKids k    = dwkids(v->d, &t);
    for (DwDie e; (e = dwkid(v->d, &k)).tag;) {
        DwVal at = e.tag==DW_TAG_enumerator ? dwattr(v->d, &e, DW_AT_value) : DwVal{};
        u64   is = dwmask(at.u, n);
        if (at.form && is==dwmask(u, n)) {
            b->len = beg;
            print(b, utf8head(dwname(v->d, e), DW_VALUE));
            if (hit) {
                *hit = {(i32)t.off, (i32)e.off, is};
            }
            return;
        } else if (at.form && is && !(is & (is-1)) && left&is) {
            left &= ~is;
            print(b, b->len>beg ? Str("|") : Str{});
            print(b, utf8head(dwname(v->d, e), DW_VALUE));
        }
    }
    if (left || b->len==beg) {
        b->len = beg;
        dwformatted(v, b, o, u, dwissigned(v, o->type));
    }
}

static b32 dwreads(Str s)  // most of it looks like text
{
    iz odd = 0;
    s = takehead(s, s.len<DW_STRING ? s.len : (iz)DW_STRING);
    for (iz i = 0; i < s.len;) {
        iz  at = i;
        i32 c  = utf8strict(s, &i);
        i    = c<0 ? at+1 : i;
        odd += c<0 || c==0x7f || (c<0x20 && c!='\n' && c!='\r' && c!='\t');
    }
    return 4*odd <= s.len;
}

// Whether it is of a byte that may be of text, and then whether these are
// text: one of C's plain char always, others if most of them look so.
static b32 dwisbyte(DwView *v, DwDie type)
{
    DwDie t  = dwbare(v->d, type);
    i64   as = t.tag==DW_TAG_base ? dwnum(dwattr(v->d, &t, DW_AT_encoding), 0) : 0;
    return dwbytesof(v, t)==1 && (as==DW_ATE_char || as==DW_ATE_uchar || as==DW_ATE_unsigned ||
                                  as==DW_ATE_utf);
}

static b32 dwistext(DwView *v, DwDie type, Str s)
{
    DwDie t = dwbare(v->d, type);
    return dwnum(dwattr(v->d, &t, DW_AT_encoding), 0)==DW_ATE_char || dwreads(s);
}

// Print what something holds, in about DW_VALUE bytes, or as many as are
// asked for (DwView.most), as for all of a text.
static void dwvalue(DwView *v, Arena a, Buf *b, DwObj *of, i32 deep = 0);
static b32  viewvalue(DwView *v, Arena a, Buf *b, DwObj *o, i32 deep);
static i64  viewunits(DwView *v, DwDie type);
static DwObj dwdynamic(DwView *v, DwObj o);
static i64  viewlength(Str s, i64 each);
static Str  viewutf8(Arena *a, Str s, i64 each, iz most);

static iz dwlong(DwView *v, iz most)
{
    return v->most ? v->most : most;
}

static i64 dwmany(DwView *v)  // elements, or members
{
    return v->most ? 1000 : 16;
}

// An array's, or what a pointer is to: n of them, -1 for no one knows.
static void dwelements(DwView *v, Arena a, Buf *b, DwObj *o, i64 n, i32 deep)
{
    putbyte(b, '{');
    for (i64 i = 0; i < n; i++) {
        print(b, i ? Str(", ") : Str{});
        if (b->len>dwlong(v, DW_VALUE) || i==dwmany(v)) {
            print(b, "...");
            break;
        }
        DwObj e = dwelement(v, o, i);
        dwvalue(v, a, b, &e, deep+1);
    }
    print(b, n<0 ? Str("...}") : Str("}"));
}

static void dwplain(DwView *v, Arena a, Buf *b, DwObj *of, i32 deep);
static void dwvalue(DwView *v, Arena a, Buf *b, DwObj *of, i32 deep)
{
    i32 radix = v->radix;
    v->radix = of->radix ? of->radix : radix;
    dwplain(v, a, b, of, deep);
    v->radix = radix;
}

// What a reference is to, as what that really is (dwdynamic), and anything
// else as it is.
static DwObj dwreally(DwView *v, DwObj *o)
{
    DwObj r   = dwreferred(v, *o);
    u32   tag = dwbare(v->d, o->type).tag;
    b32   ref = (tag==DW_TAG_reference || tag==DW_TAG_rvalue) && !r.why.len;
    return ref && dwisstruct(dwbare(v->d, r.type).tag) ? dwdynamic(v, r) : r;
}

static void dwplain(DwView *v, Arena a, Buf *b, DwObj *of, i32 deep)
{
    DwInfo *d  = v->d;
    DwObj   at = dwreally(v, of);
    DwObj  *o  = &at;
    DwDie   t  = dwbare(d, o->type);
    if (o->why.len) {
        print(b, o->why);
        return;
    } else if (deep>(v->most ? 8 : 3) || b->len>dwlong(v, DW_VALUE) || !fits(&a, 8<<10)) {
        print(b, "...");
        return;
    }
    DwDie said = dwreferred(v, *of).type;
    if (said.off != o->type.off) {
        dwtypename(v, b, o->type);
        putbyte(b, ' ');
    }
    if (viewvalue(v, a, b, o, deep)) {
        return;
    }
    if (dwismethod(d, &t)) {
        Str   why = {};
        Str   s   = dwload(v, o, 2*t.u->asz, &why);
        DwCur c   = {s};
        u64   at  = dwint(&c, t.u->asz);
        i64   add = dwsigned(dwint(&c, t.u->asz), t.u->asz);
        Str   is  = at && !(add & 1) && v->namer ? v->namer(v->ctx, at) : Str{};
        if (why.len) {
            print(b, why);
            return;
        }
        print(b, add&1 ? Str("virtual, at ") : Str{});
        dwhex(b, at);
        print(b, is.len ? Str(" ") : Str{});
        print(b, utf8head(is, DW_VALUE));
        if (add>>1) {
            print(b, " of the base at ");
            print(b, add>>1);
        }
        return;
    } else if (dwdeclared(d, &t)) {
        print(b, dwforeign);
        return;
    }
    switch (t.tag) {
    case DW_TAG_base: dwbasevalue(v, b, o, t); return;
    case DW_TAG_enum: dwenumvalue(v, b, o, t); return;
    case DW_TAG_pointer:
    case DW_TAG_memberptr: {
        Str   why = {};
        u64   at  = dwbits(v, o, &why);
        DwDie of  = dwfollow(d, &t, DW_AT_type);
        if (why.len) {
            print(b, why);
            return;
        }
        dwhex(b, at);
        i64 units = viewunits(v, of);
        if (!at || t.tag==DW_TAG_memberptr) {
            return;
        } else if (dwbare(d, of).tag == DW_TAG_functype) {
            Str name = v->namer ? v->namer(v->ctx, at) : Str{};
            if (name.len) {
                print(b, " ");
                print(b, utf8head(name, DW_VALUE));
            }
            return;
        } else if (at > (u64)v->mem.len) {
            print(b, " (outside of memory)");
            return;
        } else if (dwisbyte(v, of)) {
            Str s    = cuthead(v->mem, (iz)at);
            iz  most = dwlong(v, DW_STRING);
            iz  n    = 0;
            for (; n<s.len && n<most && s[n]; n++) {}
            if (s.len && dwistext(v, of, takehead(s, n))) {
                print(b, " ");
                dwquote(b, takehead(s, n), most, n<most);
            }
            return;
        }
        DwDie to = dwbare(d, of);
        DwObj p  = dwderef(v, o);
        if (units > 1) {
            Str s = cuthead(v->mem, (iz)at);
            iz  n = (iz)viewlength(takehead(s, s.len<4096 ? s.len : 4096), units);
            print(b, " ");
            dwquote(b, viewutf8(&a, takehead(s, n*units), units, dwlong(v, DW_STRING)),
                    dwlong(v, DW_STRING), 1);
        } else if (!deep && (dwisstruct(to.tag) || to.tag==DW_TAG_array) && !dwunread(v, &p).len) {
            DwObj is = dwdynamic(v, p);
            print(b, " ");
            if (is.type.off != p.type.off) {
                dwtypename(v, b, is.type);
                putbyte(b, ' ');
            }
            v->via = 1;
            dwvalue(v, a, b, &is, deep+1);
            v->via = 0;
        } else if (!deep && to.tag && to.tag!=DW_TAG_functype && !dwunread(v, &p).len) {
            print(b, " {");
            dwvalue(v, a, b, &p, deep+1);
            putbyte(b, '}');
        }
        return;
    }
    case DW_TAG_array: {
        DwDim dim  = dwdim(v, t, o->dim);
        DwDie of   = dwfollow(d, &t, DW_AT_type);
        i64   most = dim.count<0 ? 0 : dim.count;
        if (!dim.more && dwisbyte(v, of) && most>1) {
            Str why = {};
            Str s   = dwload(v, o, most, &why);
            iz  n   = 0;
            for (; n<s.len && n<=dwlong(v, DW_STRING) && s[n]; n++) {}
            b32 is = s.len && dwistext(v, of, n ? takehead(s, n) : takehead(s, 1));
            if (why.len || is) {
                print(b, why);
                why.len ? (void)0 : dwquote(b, takehead(s, n), dwlong(v, DW_STRING), 1);
                return;
            }
        }
        i64 units = dim.more ? 0 : viewunits(v, of);
        if (units>1 && most>1) {
            Str why = {};
            Str s   = dwload(v, o, most*units, &why);
            iz  n   = (iz)viewlength(s, units);
            print(b, why);
            if (!why.len) {
                dwquote(b, viewutf8(&a, takehead(s, n*units), units, dwlong(v, DW_STRING)),
                        dwlong(v, DW_STRING), 1);
            }
            return;
        }
        dwelements(v, a, b, o, dim.count, deep);
        return;
    }
    case DW_TAG_struct:
    case DW_TAG_class:
    case DW_TAG_union: {
        DwSlice s = dwslice(v, a, o);
        if (s.ok && dwisbyte(v, s.type) && dwistext(v, s.type, s.all)) {
            dwquote(b, s.all, dwlong(v, DW_STRING), 1);
            return;
        } else if (s.ok) {
            if (!deep && s.len) {
                putbyte(b, '[');
                print(b, s.len);
                print(b, "] ");
            }
            dwelements(v, a, b, &s.data, s.len, deep);
            return;
        }
        Slice<DwPart> p = dwparts(v, &a, o, {}, (iz)dwmany(v)+1);
        if (p.len==1 && p[0].variant) {  // Some(42), as Rust has it
            print(b, utf8head(p[0].name, DW_VALUE));
            if (dwparts(v, &a, &p[0].o, {}, 1).len) {
                dwvalue(v, a, b, &p[0].o, deep);
            }
            return;
        }
        b32 tuple = p.len && p[0].name=="__0";
        b32 more  = p.len > dwmany(v);
        iz  n     = 0;
        for (iz i = 0; i < p.len; i++) {  // without what only the compiler uses
            p[n] = p[i];
            n   += !startswith(p[i].name, "_vptr");
        }
        p.len = n;
        if (n==1 && p[0].part && !more) {  // it adds nothing to its base
            dwvalue(v, a, b, &p[0].o, deep);
            return;
        }
        putbyte(b, tuple ? '(' : '{');
        for (iz i = 0; i<n || more; i++) {
            print(b, i ? Str(", ") : Str{});
            if (b->len>dwlong(v, DW_VALUE) || i==dwmany(v) || i==n) {
                print(b, "...");
                break;
            }
            print(b, tuple ? Str{} : utf8head(p[i].name, DW_VALUE));
            print(b, tuple ? Str{} : Str("="));
            dwvalue(v, a, b, &p[i].o, deep+1);
        }
        putbyte(b, tuple ? ')' : '}');
        return;
    }
    }
    print(b, t.tag==DW_TAG_unknown ? Str("nullptr") : t.tag ? Str("?") : Str("it has no type"));
}


// Paths

static b32 dwnamebyte(u8 c)
{
    return alnum(c) || c=='_' || c=='$' || c>=0x80;
}

static b32 dwisname(Str s)
{
    b32 r = s.len && s.len<=DW_NAME && !digit(s[0]);
    for (iz i = 0; i<s.len && r;) {
        r = dwnamebyte(s[i]) && utf8strict(s, &i)>=0;
    }
    return r;
}

// A variable or a parameter with a name of the program's own.
static DwVar dwvar(DwInfo *d, DwDie e)
{
    static u64 const want[] = {DW_AT_artificial, DW_AT_origin};
    DwVar r = {};
    if (e.tag==DW_TAG_variable || e.tag==DW_TAG_param) {
        DwVal at[2] = {};
        dwattrs(d, &e, want, at, 2);
        r.e    = e;
        r.name = e.tag==DW_TAG_variable && at[0].u ? Str{} : dwname(d, e);
        r.from = at[1].form ? dwref(d, e.u, at[1]).off : -1;
    }
    return r;
}

static b32 dwistmplarg(u32 tag)
{
    return tag==DW_TAG_typearg || tag==DW_TAG_valuearg || tag==DW_TAG_argpack;
}

static DwDie dworigin(DwInfo *d, DwDie e);

// The line that declares a variable, less than 0 if that is yet to come.
static i64 dwdeclline(DwView *v, DwDie e)
{
    DwDie is = dworigin(v->d, e);
    i64   r  = dwnum(dwattr(v->d, &is, DW_AT_declline), 0);
    return v->line && r>v->line ? -r : r;
}

// Add what a call, or a block of its, declares, and then what the blocks
// in it do that the place is in. A call inlined, or a function that was
// inlined elsewhere, is a copy: what it lacks of the original was
// optimized away.
static void dwscope(DwView *v, Arena *a, DwDie of, i32 deep)
{
    DwInfo      *d   = v->d;
    iz           had = v->vars.len;
    Arena        t   = v->tmp;  // the blocks', once these are in vars
    Slice<DwVar> mine = {};
    DwDie        blocks[4];
    i32          n = 0;
    DwKids       k = dwkids(d, &of);
    for (DwDie e; v->vars.len+mine.len<DW_VARS && (e = dwkid(d, &k)).tag;) {
        DwVar x  = dwvar(d, e);
        b32   in = e.tag==DW_TAG_block && n<countof(blocks) && dwcovers(d, &e, v->pc);
        if (x.name.len) {
            mine = push(&t, mine, x);
        } else if (in) {
            blocks[n++] = e;
        }
        v->apart |= e.tag==DW_TAG_block && !in;
        v->args  |= dwistmplarg(e.tag);
    }
    DwDie from = dwfollow(d, &of, DW_AT_origin);
    k = dwkids(d, &from);
    for (DwDie e; v->vars.len<DW_VARS && (e = dwkid(d, &k)).tag;) {
        DwVar x = dwvar(d, e);
        v->args |= dwistmplarg(e.tag);
        for (iz i = 0; i<mine.len && x.name.len; i++) {
            if (mine[i].from == e.off) {
                x = mine[i];
                mine[i].name = {};
                break;
            }
        }
        v->vars = x.name.len ? push(a, v->vars, x) : v->vars;
    }
    for (iz i = 0; i<mine.len && v->vars.len<DW_VARS; i++) {
        v->vars = mine[i].name.len ? push(a, v->vars, mine[i]) : v->vars;
    }

    // Clang has the static variables of all blocks here. Of those of one name
    // the last is to be what that means.
    for (iz i = had; i < v->vars.len; i++) {
        for (iz j = i+1; j < v->vars.len; j++) {
            DwVar *x = &v->vars[i];
            DwVar *y = &v->vars[j];
            if (x->name==y->name && dwdeclline(v, x->e)>dwdeclline(v, y->e)) {
                DwVar was = *x;
                *x = *y;
                *y = was;
            }
        }
    }
    for (i32 i = 0; i<n && deep<DW_DEEP; i++) {
        dwscope(v, a, blocks[i], deep+1);
    }
}

// The entry that says what one is, and where: that of the function that a
// call was inlined from, or the declaration in its class of one that is
// defined out of it.
static DwDie dworigin(DwInfo *d, DwDie e)
{
    static u64 const want[] = {DW_AT_origin, DW_AT_spec};
    for (i32 i = 0; i < 4; i++) {
        DwVal at[2] = {};
        dwattrs(d, &e, want, at, 2);
        DwDie next = dwref(d, e.u, at[0].form ? at[0] : at[1]);
        if (!next.tag) {
            break;
        }
        e = next;
    }
    return e;
}

// What the function that an offset is in takes and returns, as its source
// has it: (char *s, int n) -> int. How many it takes, ... aside, or -1 if
// that isn't known.
static i32 dwsignature(DwView *v, Buf *b, iz at)
{
    DwInfo *d = v->d;
    i32     c = dwcallat(d, at);
    for (; dwinlined(d, c); c = d->calls[c].up) {}
    if (c < 0) {
        return -1;
    }
    DwDie  e   = dwcalldie(d, c);
    DwKids k   = dwkids(d, &e);
    Str    sep = {};
    i32    n   = 0;
    putbyte(b, '(');
    for (DwDie p; b->len<=DW_VALUE && (p = dwkid(d, &k)).tag;) {
        if (p.tag!=DW_TAG_param && p.tag!=DW_TAG_varargs) {
            continue;
        }
        Str   name = dwname(d, p);
        DwDie of   = dworigin(d, p);
        print(b, sep);
        sep = ", ";
        if (p.tag == DW_TAG_varargs) {
            print(b, "...");
            continue;
        }
        n++;
        iz at   = dwtypename(v, b, dwfollow(d, &of, DW_AT_type));
        iz from = b->len;
        print(b, name.len ? dwgap(b, at) : Str{});
        print(b, utf8head(name, DW_NAME));
        dwinsert(b, at, from);
    }
    putbyte(b, ')');
    DwDie of = dworigin(d, e);
    DwDie r  = dwfollow(d, &of, DW_AT_type);
    if (r.tag) {
        print(b, " -> ");
        dwtypename(v, b, r);
    }
    return n;
}

// Whether a variable is said to be in a local of 32 bits, and is a number
// or a pointer of more. (An aggregate may be, as TinyGo has only the first
// part of a slice.)
static b32 dwmisfit(DwView *v, DwDie e, DwVal loc)
{
    DwInfo *d     = v->d;
    b32     small = 0;
    DwList  l     = loc.s.data ? DwList{} : dwlist(d, e.u, loc, 1);
    DwRange k     = {1, 0, 1, loc.s};
    k = loc.s.data ? k : dwrange(d, &l);
    while (k.ok && !small) {
        DwCur c  = {k.expr.len<=16 ? k.expr : Str{}};  // no more is needed
        b32   is = dwint(&c, 1)==0xed && !dwuleb(&c);
        u64   i  = dwuleb(&c);
        is    = is && dwint(&c, 1)==0x9f && !c.bad && c.at==c.b.len && k.lo<k.hi;
        small = is && v->read(v->ctx, DW_LOCAL, i).size==4;
        k     = l.u ? dwrange(d, &l) : DwRange{};
    }
    for (i32 i = 0; i<4 && small && e.tag; i++) {
        static u64 const want[] = {DW_AT_type, DW_AT_origin, DW_AT_spec};
        DwVal at[3] = {};
        dwattrs(d, &e, want, at, 3);
        if (at[0].form) {
            DwDie t  = dwbare(d, dwref(d, e.u, at[0]));
            i64   as = t.tag==DW_TAG_base ? dwnum(dwattr(d, &t, DW_AT_encoding), 0) : 0;
            b32   is = as==DW_ATE_signed || as==DW_ATE_unsigned || as==DW_ATE_float ||
                       dwispointer(t.tag);
            return is && dwbytesof(v, t)==8;
        }
        e = dwref(d, e.u, at[1].form ? at[1] : at[2]);
    }
    return 0;
}

// Why a function's locals can't be trusted, or null: it has such a
// variable, its inlined calls' included, or too many to look through. No
// compiler writes that. Its locals were changed since, as wasm-opt does
// from -O1 on without telling the debug info, so that others may be named
// there too whose size doesn't show it.
static Str dwmisfits(DwView *v, DwDie func)
{
    static u64 const want[] = {DW_AT_location};
    DwInfo *d     = v->d;
    i32     depth = 0;
    i32     skip  = 0;  // the depth of a function within it, and one
    for (iz off = func.off; func.tag && d->work>0; d->work--) {
        DwDie e = dwdie(d, func.u, off);
        if (e.bad) {
            break;
        } else if (!e.tag) {
            off  = e.at;
            skip = --depth<skip ? 0 : skip;
            if (depth <= 0) {
                break;
            }
            continue;
        }
        b32   var = !skip && (e.tag==DW_TAG_variable || e.tag==DW_TAG_param);
        DwVal at  = {};
        off = dwattrs(d, &e, want, &at, var);
        if (at.form && dwmisfit(v, e, at)) {
            return dwmoved;
        }
        depth += e.kids;
        skip   = !skip && e.kids && depth>1 && e.tag==DW_TAG_function ? depth : skip;
        if (!depth) {
            break;
        }
    }
    return d->work>0 ? Str{} : dwspent;
}

// Whether a unit is in C, where enumerators are ints and comparisons too, and
// an unsigned enum's stay so: C++ has those be an int, if that has all of them.
static b32 dwisc(DwInfo *d, DwUnit *u)
{
    DwDie e = u ? dwdie(d, u, u->die) : DwDie{};
    i64   k = e.tag ? dwnum(dwattr(d, &e, DW_AT_language), 0) : 0;
    return k==1 || k==2 || k==0x0c || k==0x1d || k==0x2c || k==0x3e;
}

// A scope and those around it, but for the file's.
static Slice<DwScope> dwscopes(DwInfo *d, Arena *a, DwScope s)
{
    Slice<DwScope> r = {};
    for (; !dwisfile(s) && r.len<DW_DEEP; s = dwaround(d, s)) {
        r = push(a, r, s);
    }
    return r;
}

// Begin to look at a call. The arena is to have 512 KiB. A listing, or a
// path, may then read as much again (DwInfo.work), unless it is told less.
static void dwview(DwView *v, Arena *a)
{
    DwInfo *d   = v->d;
    Arena   tmp = carve(a, 256<<10);
    d->work  = DW_LOOK;
    v->tmp   = tmp;
    v->enums = alloc<DwEnum>(a, DW_ENUMS);
    v->hits  = viewhits(a);
    d->next  = d->made;
    v->vars   = {};
    v->scopes = {};
    v->c      = 0;
    v->args   = 0;
    v->apart  = 0;
    v->part   = 0;
    v->unfit  = {};
    if (v->call < 0) {
        return;
    }
    DwDie at   = dwcalldie(d, v->call);
    DwDie from = dwfollow(d, &at, DW_AT_origin);  // which has the types of its own
    v->scopes = dwscopes(d, a, {(i32)(from.tag ? from : at).off, -1});
    i32 f = v->call;
    for (; d->calls[f].up >= 0; f = d->calls[f].up) {}
    DwDie func = dwcalldie(d, f);
    v->unit  = func.u;
    v->c     = dwisc(d, v->unit);
    v->frame = dwattr(d, &func, DW_AT_frame).s;
    dwscope(v, a, at, 0);
    v->tmp  = tmp;
    v->part = d->work<0 || v->vars.len>=DW_VARS;
    d->work = DW_LOOK;
    v->unfit = dwmisfits(v, func);
    d->work  = DW_LOOK;
}

// Which of the variables in scope that have its name one is, counted from
// the innermost: the first is what the name alone means.
static i32 dwnth(DwView *v, iz i)
{
    i32 r = 1;
    for (iz k = i+1; k < v->vars.len; k++) {
        r += v->vars[k].name == v->vars[i].name;
    }
    return r;
}

struct ViewRule;
struct ViewClause;

struct DwPath {
    Str       s     = {};
    iz        i     = {};
    i32       deep  = {};  // wasmpath's
    DwObj    *self  = {};  // names are its members', null for the call's variables
    DwObj    *of    = {};  // what a rule is for: $0 and on are its type's
    ViewRule *rule  = {};
    i64       index = {};  // $i
    b32       bad   = {};  // it isn't written right, or has a name of nothing
};

static u8 dwpeek(DwPath *p)  // past spaces, 0 at its end
{
    for (; p->i<p->s.len && whitespace(p->s[p->i]); p->i++) {}
    return p->i<p->s.len ? p->s[p->i] : 0;
}

static Str dwword(DwPath *p)
{
    dwpeek(p);
    iz beg = p->i;
    for (; p->i<p->s.len && dwnamebyte(p->s[p->i]); p->i++) {}
    return takehead(cuthead(p->s, beg), p->i-beg);
}

static DwObj dwwrong(DwPath *p, Str why)
{
    p->bad = 1;
    return dwnone({}, why);
}

static DwObj dwbad(Arena *a, Str head, Str name, Str tail)
{
    Str s = concat(a, head, utf8head(name, 80));
    return dwnone({}, concat(a, s, tail));
}

enum : i32 { DW_NEAR = 16 };  // how much nearer one scope is than the next, and its bases

// How far up a class has one of a whole name (DwNest.full) among its bases:
// 1 for its own, 2 for one of these, and so on, or 0 if it hasn't.
static i32 dwinherits(DwInfo *d, DwDie t, u64 full, i32 deep = 1)
{
    i32            r = 0;
    Slice<DwField> f = dwfields(d, t);
    for (iz i = 0; i<f.len && deep<DW_NEAR-1 && r!=deep && d->work-->0; i++) {
        DwDie e = dwdie(d, t.u, f[i].off);
        DwDie b = e.tag==DW_TAG_inherit ? dwbare(d, dwfollow(d, &e, DW_AT_type)) : DwDie{};
        i32   n = b.tag ? dwnestat(d, b.off) : -1;
        i32   k = n>=0 && d->nests[n].full==full ? deep : b.tag ? dwinherits(d, b, full, deep+1) : 0;
        r = k && (!r || k<r) ? k : r;
    }
    return r;
}

// How the names of a scope that the call is in are seen from it, the more
// the nearer that is: C++ looks for one from the inside out.
static i32 dwnear(DwView *v, iz scope)
{
    return DW_NEAR*(i32)(v->scopes.len - scope) + 1;
}

// The same of any scope: 1 for the file's, and 0 for one that it isn't in.
// The names of a class's bases come after its own, those of the nearest first.
static i32 dwseen(DwView *v, DwScope s)
{
    DwInfo *d = v->d;
    for (;; s = dwaround(d, s)) {
        u64 full = s.nest<0 ? 0 : d->nests[s.nest].full;
        b32 cls  = s.nest>=0 && d->nests[s.nest].size>=0;
        for (iz i = 0; i < v->scopes.len; i++) {
            DwScope at = v->scopes[i];
            b32     is = s.func ? at.func==s.func : full && at.nest>=0 && d->nests[at.nest].full==full;
            i32     up = !is && cls && at.nest>=0 ? dwinherits(d, dwscopedie(d, at), full) : 0;
            if (is || up) {
                return dwnear(v, i) - up;
            }
        }
        if (dwisfile(s) || !dwclear(d, s)) {
            return dwisfile(s);
        }
    }
}

// What a name is of, as the function would have it: of those in scopes that
// it is in too, the innermost's, else one that is alone. Those of its own
// source file come first. None if several are as good.
struct DwFound {
    b32   ok;
    b32   many;
    i32   seen;   // how its scope is (dwseen)
    DwDie e;      // none if it is void
    b32   arg;    // it is a template's argument, and a value
};

// A global so. Of other source files' it is one that could be linked with.
static DwFound dwglobalof(DwView *v, Str whole)
{
    DwInfo *d    = v->d;
    iz      cut  = dwscopelen(whole);
    Str     in   = takehead(whole, cut);
    u32     name = dwhash(cuthead(whole, cut));
    DwFound r    = {};
    i32     most = -1;
    for (iz i = 0; i<d->globals.len && d->work>=0; i++) {
        DwGlobal *g = &d->globals[i];
        d->work -= !(i & 63);
        if (g->name != name) {
            continue;
        }
        d->work -= DW_DEEP;
        DwUnit *u    = &d->units[g->unit];
        DwDie   e    = dwdie(d, u, g->off);
        DwDie   is   = dworigin(d, e);
        DwScope s    = {0, dwnestof(d, (i32)is.off)};
        if (!dwisin(d, &s, in)) {
            continue;
        }
        b32     own  = u == v->unit;
        b32     link = dwattr(d, &is, DW_AT_external).u != 0;
        i32     seen = own || link ? dwseen(v, s) : 0;
        i32     k    = 4*seen + 2*own + link;
        r.ok   = 1;
        r.many = k>most ? 0 : r.many | (k==most && !seen);
        r.e    = k>most ? e : r.e;
        r.seen = k>most ? seen : r.seen;
        most   = k>most ? k : most;
    }
    return r;
}

static DwObj dwglobal(DwView *v, Arena *a, Str whole)
{
    DwFound f = dwglobalof(v, whole);
    if (v->d->work<0 || (!f.e.tag && v->part)) {
        return dwnone({}, dwspent);
    } else if (f.many) {
        Str name = cuthead(whole, dwscopelen(whole));
        return dwbad(a, "there are several: name its scope too, as in a::", name, {});
    }
    return f.e.tag ? dwvariable(v, a, f.e) : dwbad(a, "there is no ", whole, " here");
}

// Past what begins with a bracket, up to the one that ends it: the place
// itself, if none does.
static iz dwpastargs(Str s, iz at)
{
    i32 in = 0;
    for (iz i = at; i < s.len; i++) {
        u8 c = s[i];
        in += c=='<' || c=='(' || c=='[' ? 1 : c=='>' || c==')' || c==']' ? -1 : 0;
        if (!in) {
            return i + 1;
        }
    }
    return at;
}

// Past a name in a path, and what it is in: a::b::name, a<int>::name, ::name.
static Str dwscoped(DwPath *p)
{
    dwpeek(p);
    iz beg = p->i;
    for (;;) {
        dwword(p);
        iz end = p->i>beg && p->i<p->s.len && p->s[p->i]=='<' ? dwpastargs(p->s, p->i) : p->i;
        if (!startswith(cuthead(p->s, end), "::")) {
            return takehead(cuthead(p->s, beg), p->i-beg);
        }
        p->i = end + 2;
    }
}

#include "dwexpr.cpp"
#include "dwviews.cpp"


// Listings

struct DwOpen {     // a path that is open, and how many rows of it to show
    Str path;
    iz  most;
};

struct DwRow {
    i32 depth;
    Str name;
    Str path;       // null if it can have none
    Str type;
    Str value;
    Str why;        // instead of a value
    b32 kids;       // it can be opened,
    b32 open;       // and is, what is in it next
    b32 more;       // no more than that its path has more than were shown,
                    // or that there is no room for more, with none
    i32 entry;      // that of the variable that it belongs to, or 0
    b32 shared;     // of a watch: it's of nothing that is a call's own
};

struct DwListing {
    DwView       *v;
    i64          *work;   // what is left of it
    Arena        *perm;
    Slice<DwRow>  rows;
    Slice<DwOpen> open;
    iz            bytes;  // of their text
    i32           entry;  // the variable's
};

static b32 dwfull(DwListing *l)
{
    return l->rows.len>=DW_ROWS || l->bytes>=DW_BYTES || !fits(l->perm, 64<<10) || *l->work<0;
}

static void dwlistmore(DwListing *l, Str path, i32 depth)
{
    DwRow r = {};
    r.depth = depth;
    r.path  = path;
    r.more  = 1;
    l->rows = push(l->perm, l->rows, r);
}

// Whether there is anything to open.
static b32 dwopens(DwView *v, Arena scratch, DwObj *of)
{
    DwObj o = dwreally(v, of);
    DwDie t = dwbare(v->d, o.type);
    if (o.why.len) {
        return 0;
    }
    ViewShown w = viewof(v, &scratch, &o);
    if (w.c && (w.c->kind==VIEW_SHOW || w.c->kind==VIEW_NTHOF)) {
        v->deep++;
        b32 r = v->deep<DW_DEEP && dwopens(v, scratch, &w.o);
        v->deep--;
        return r;
    } else if (w.c) {
        ViewWalk k = viewwalk(v, &scratch, &w, &o);
        return viewmove(&k, scratch) || k.why.len;
    } else if (t.tag == DW_TAG_pointer) {
        DwObj p = dwderef(v, &o);
        i64   n = p.why.len ? -1 : dwbytesof(v, p.type);
        return n>=0 && dwmem(v, p.at, n?n:1).data && dwbare(v->d, p.type).tag!=DW_TAG_functype;
    } else if (t.tag == DW_TAG_array) {
        return dwdim(v, t, o.dim).count > 0;
    }
    return dwisstruct(t.tag) && fits(&scratch, 4096) &&
           dwparts(v, &scratch, &o, {}, 1).len;
}

static void dwlistat(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth);

static b32 dwsameplace(DwObj *x, DwObj *y)
{
    b32 at = x->mem ? x->at==y->at : x->bytes==y->bytes && x->why==y->why;
    return x->type.tag && x->type.off==y->type.off && x->mem==y->mem && at && x->bit==y->bit;
}

// Whether a path can have more after it as it is: a name, members, elements.
// One such as *p, (T *)p, p + 1 or p,3 needs ( ) for that.
static b32 dwsimple(Str path)
{
    i32 in   = 0;
    u8  q    = 0;
    u8  last = 0;  // of those that are in no brackets
    for (iz i = 0; i < path.len; i++) {
        u8  c     = path[i];
        b32 arrow = c=='-' && startswith(cuthead(path, i), "->");
        if (q) {
            i += c == '\\';
            q  = c==q ? 0 : q;
            continue;
        } else if (c=='"' || c=='\'') {
            q = c;
        }
        b32 name = dwnamebyte(c);
        b32 open = c=='(' || c=='[';
        if (!in && ((last==')' && (name || c=='(')) || (last==']' && name) ||
                !(name || open || arrow || c=='.' || c==':' || c=='#'))) {
            return 0;
        }
        in  += open ? 1 : c==')' || c==']' ? -1 : 0;
        i   += arrow;
        last = in ? last : c;
    }
    return 1;
}

// What a path is to, by it, for one more: "p->" or "s.", "(*p)" or "a".
static Str dwstem(DwListing *l, Str path, Str tail)
{
    if (dwsimple(path)) {
        return concat(l->perm, path, tail);
    }
    Str s = concat(l->perm, "(", path);
    s = concat(l->perm, s, ")");
    return concat(l->perm, s, tail);
}

static Str dwstarred(DwListing *l, Str path)  // what a pointer is to
{
    iz n = 0;
    for (; n<path.len && path[n]=='*'; n++) {}
    return concat(l->perm, "*", dwsimple(cuthead(path, n)) ? path : dwstem(l, path, {}));
}

// An array's first n elements, or a slice's.
static void dwlistall(DwListing *l, Arena scratch, Str path, DwObj *o, i32 depth, i64 n)
{
    Str stem = dwstem(l, path, "[");
    for (i64 i = 0; i<n && !dwfull(l); i++) {
        Buf b(l->perm, stem.len+24);
        print(&b, stem);
        print(&b, i);
        putbyte(&b, ']');
        Str   is = finish(&b);
        DwObj e  = dwelement(l->v, o, i);
        dwlistat(l, scratch, cuthead(is, stem.len-1), is, &e, depth);
    }
}

enum : i32 {     // what is listed is
    IN_NONE,
    IN_VIEW,     // what a view shows in place of something,
    IN_FURTHER,  // or that, by a pointer
};

static void dwlistin(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth,
                     iz most, DwObj *outer = 0, i32 inner = IN_NONE);

// A key as a path can have it: a number, or a text.
static Str viewkey(DwView *v, Arena *a, DwObj *key)
{
    DwObj o   = viewplain(v, a, *key);
    Str   why = {};
    Str   s   = {};
    Buf   b(a, 24);
    u32   tag = dwbare(v->d, o.type).tag;
    if (viewtext(v, a, &o, &s)) {
        dwquote(&b, s, 1000, 1);
        return s.len<=60 && s.data ? finish(&b) : Str{};
    } else if (tag==DW_TAG_base || tag==DW_TAG_enum) {
        i64 k = (i64)dwinteger(v, &o, &why);
        print(&b, k);
        return why.len ? Str{} : finish(&b);
    }
    return {};
}

// What is in something by its view, and a row for it without.
static b32 viewlistin(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth,
                      iz most, i32 inner)
{
    DwView   *v = l->v;
    ViewShown w = viewof(v, &scratch, o);
    if (!w.c) {
        if (w.why.len && !dwaway(w.why)) {  // for who wrote it
            Buf b(l->perm, 64);
            if (w.line) {
                print(&b, "line ");
                print(&b, w.line);
                print(&b, ": ");
            }
            print(&b, w.why);
            DwRow r = {};
            r.depth = depth;
            r.name  = "[view]";
            r.why   = finish(&b);
            l->rows = push(l->perm, l->rows, r);
        }
        return 0;
    } else if (w.c->kind==VIEW_SHOW || w.c->kind==VIEW_NTHOF) {
        if (inner == IN_VIEW) {  // *o is what an optional has, **o what a pointer in that is to
            name = concat(l->perm, "*", name);
            path = dwstarred(l, path);
        }
        b32 to = dwbare(v->d, dwreferred(v, w.o).type).tag == DW_TAG_pointer;
        to = to && viewmay(v, &scratch, o)>=0;  // that itself is *o then
        Str is = to ? concat(l->perm, "*", name) : name;
        Str at = to ? dwstarred(l, path) : path;
        v->deep++;
        if (v->deep < DW_DEEP) {
            dwlistin(l, scratch, is, at, &w.o, depth, most, o, IN_VIEW);
        }
        v->deep--;
    } else {
        Str      stem  = dwstem(l, path, "[");
        iz       first = l->rows.len;
        ViewWalk k    = viewwalk(v, &scratch, &w, o);
        for (i64 i = 0; !dwfull(l) && viewmove(&k, scratch); i++) {
            Arena    t = scratch;
            ViewItem e = i<most ? viewget(&k, &t) : ViewItem{};
            if (i >= most) {
                dwlistmore(l, path, depth);
                break;
            }
            Str by = e.keyed ? viewkey(v, &t, &e.key) : Str{};
            by = by.len ? concat(l->perm, stem, concat(&t, by, "]")) : by;
            for (iz k = first; k<l->rows.len && by.len; k++) {
                b32 same = l->rows[k].depth==depth && l->rows[k].path==by;
                by = same ? Str{} : by;  // the key means the first that has it
            }
            Buf n(l->perm, 64);  // not in t, which dwvalue has a copy of
            putbyte(&n, '[');
            if (e.keyed) {
                dwvalue(v, t, &n, &e.key, 1);
            } else {
                print(&n, i);
            }
            putbyte(&n, ']');
            Str called = finish(&n);
            Buf p(l->perm, stem.len+32);
            print(&p, by.len ? Str{} : stem);
            if (!by.len) {
                print(&p, e.keyed ? Str("#") : Str{});
                print(&p, i);
                putbyte(&p, ']');
            }
            Str at = finish(&p);
            dwlistat(l, t, called, by.len ? by : at, &e.value, depth);
        }
        if (k.why.len) {
            DwRow r = {};
            r.depth = depth;
            r.why   = clone(l->perm, k.why);
            l->rows = push(l->perm, l->rows, r);
        }
    }
    DwObj raw = *o;
    raw.raw = 1;
    if (!inner && !dwfull(l)) {
        dwlistat(l, scratch, "[raw]", concat(l->perm, path, ",!"), &raw, depth);
    }
    return 1;
}

// What is in something: up to most of it, and a row for more.
static void dwlistin(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth,
                     iz most, DwObj *outer, i32 inner)
{
    DwView *v    = l->v;
    DwObj   at   = dwreally(v, o);
    Str     link = ".";
    i64     n    = 0;
    if (viewlistin(l, scratch, name, path, &at, depth, most, inner)) {
        return;
    } else if (dwbare(v->d, at.type).tag == DW_TAG_pointer) {
        at    = dwderef(v, &at);
        link  = "->";
        outer = 0;
        at    = dwdynamic(v, at);
        inner = inner ? IN_FURTHER : IN_NONE;
        if (viewlistin(l, scratch, name, dwstarred(l, path), &at, depth, most, inner)) {
            return;
        }
        if (!dwisstruct(dwbare(v->d, at.type).tag)) {
            Str star = concat(l->perm, "*", name);
            Str is   = dwstarred(l, path);
            dwlistat(l, scratch, star, is, &at, depth);
            return;
        }
    }
    DwDie t = dwbare(v->d, at.type);
    if (t.tag == DW_TAG_array) {
        n = dwdim(v, t, at.dim).count;
        dwlistall(l, scratch, path, &at, depth, n<most ? n : most);
    } else {
        Slice<DwPart> p    = dwparts(v, &scratch, &at, {}, most<DW_VARS ? (iz)DW_VARS : most+1);
        Str           stem = dwstem(l, path, link);
        b32           base = 0;  // some may be hidden by a class's own
        for (iz i = 0; i < p.len; i++) {
            base |= p[i].base;
        }
        for (iz i = 0; i<p.len && i<most && !dwfull(l); i++) {
            b32 is = dwisname(p[i].name);
            Str in = {};  // of one that is hidden: x.Base::y
            if (base && is && !p[i].variant) {
                DwObj m = dwmemberof(v, &at, p[i].name);
                if (!dwsameplace(&m, &p[i].o)) {
                    in = dwbasename(v->d, dwentry(v->d, p[i].of));
                    m  = dwasbase(v, &at, in);
                    m  = m.type.tag ? dwmemberof(v, &m, p[i].name) : m;
                    is = dwisname(in) && dwsameplace(&m, &p[i].o);
                    in = is ? concat(&scratch, in, "::") : in;
                }
            }
            is = is && !(outer && !in.len && dwmemberof(v, outer, p[i].name).type.tag);
            Str by = is ? concat(l->perm, concat(l->perm, stem, in), p[i].name) : Str{};
            dwlistat(l, scratch, p[i].name, by, &p[i].o, depth);
        }
        n = p.len;
        DwSlice s = dwslice(v, scratch, &at);
        if (s.ok && link=="." && !(dwisbyte(v, s.type) && dwistext(v, s.type, s.all))) {
            n += s.len<DW_ROWS ? s.len : (iz)DW_ROWS;
            dwlistall(l, scratch, path, &s.data, depth, n<most ? n-p.len : most-p.len);
        }
    }
    if (n>most && !dwfull(l)) {
        dwlistmore(l, path, depth);
    }
}

// Add a row, and those in it if it is open.
static void dwlistat(DwListing *l, Arena scratch, Str name, Str path, DwObj *o, i32 depth)
{
    DwView *v = l->v;
    if ((dwfull(l) && l->rows.len) || depth>DW_DEEP || !fits(&scratch, 64<<10)) {
        return;  // the first is there to say so
    }
    DwRow r = {};
    r.entry = l->entry;
    r.depth = depth;
    r.name  = clone(l->perm, utf8head(name, DW_VALUE));
    r.path  = path;
    if (o->type.tag) {
        Buf b(l->perm, 64);
        dwtypename(v, &b, o->type, o->dim);
        r.type = finish(&b);
    }
    i64 rest = v->rules ? *l->work/2 : 0;  // for what comes next: a rule may go through a lot
    *l->work -= rest;
    r.why = dwunread(v, o);
    if (r.why.len) {
        r.why = clone(l->perm, r.why);
    } else {
        Buf b(l->perm, 64);
        dwvalue(v, scratch, &b, o);
        r.value = finish(&b);
        r.kids  = path.data && dwopens(v, scratch, o);
    }
    if (*l->work < 0) {  // what was read of it may be wrong
        r.type = r.value = {};
        r.why  = o->why.data==dwfar.data ? dwfar : dwspent;
        r.kids = 0;
    }
    *l->work += rest;
    iz most = 0;
    for (iz i = 0; i<l->open.len && r.kids; i++) {
        most = l->open[i].path==path ? (l->open[i].most>0 ? l->open[i].most : DW_LEVEL) : most;
    }
    r.open    = most > 0;
    l->rows   = push(l->perm, l->rows, r);
    l->bytes += r.name.len + r.path.len + r.type.len + r.value.len + r.why.len;
    if (r.open) {
        i32 radix = v->radix;
        v->radix = o->radix ? o->radix : radix;
        dwlistin(l, scratch, r.name, path, o, depth+1, most);
        v->radix = radix;
    }
}

// The variables in scope of the call looked at (dwview), each with what
// is open of it.
static Slice<DwRow> dwlistvars(DwView *v, Arena *perm, Arena scratch, Slice<DwOpen> open)
{
    DwListing l = {};
    l.v    = v;
    l.work = &v->d->work;
    l.perm = perm;
    l.open = open;
    for (iz i = 0; i<v->vars.len && !dwfull(&l); i++) {
        Arena t    = scratch;
        DwObj o    = dwvariable(v, &t, v->vars[i].e);
        Str   name = v->vars[i].name;
        Str   path = dwisname(name) ? clone(perm, name) : Str{};
        i32   nth  = path.len ? dwnth(v, i) : 1;
        if (name == "this") {  // a lambda's own, if that has its method's
            DwObj of[2] = {};
            nth += dwobjects(v, &t, of) > 1;
        }
        if (nth > 1) {
            Buf b(perm, name.len+16);
            print(&b, name);
            putbyte(&b, '#');
            print(&b, (i64)nth);
            path = finish(&b);
        }
        l.entry = (i32)v->vars[i].e.off;
        dwlistat(&l, t, name, path, &o, 0);
    }
    if (dwfull(&l) || v->part) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}

// A global's name after those of the scopes that it is in: a::b::name.
static Str dwwhole(DwInfo *d, Arena *a, DwDie e)
{
    i32 in[DW_DEEP];
    i32 n = 0;
    Buf b(a, 64);
    for (i32 k = dwnestof(d, (i32)dworigin(d, e).off); k>=0 && n<DW_DEEP; k = d->nests[k].up) {
        in[n] = k;
        n    += d->nests[k].name != 0;
    }
    while (n) {
        print(&b, utf8head(dwname(d, dwentry(d, d->nests[in[--n]].off)), DW_NAME));
        print(&b, "::");
    }
    print(&b, utf8head(dwname(d, e), DW_NAME));
    return finish(&b);
}

// The path that a global has in the function: its name, but where that is
// another's, a variable's in scope or a member's, from the outermost scope
// on. Null if neither is to it.
static Str dwglobalpath(DwView *v, Arena *a, DwObj *o, Str name)
{
    b32 is = name.len && !digit(name[0]);
    for (iz i = 0; i < name.len; i++) {
        is &= dwnamebyte(name[i]) || name[i]==':';
    }
    for (i32 i = 0; i<2 && is; i++) {
        Str   path = i ? concat(a, "::", name) : name;
        DwObj x    = dwfind(v, a, path);
        if (dwsameplace(&x, o)) {
            return path;
        }
    }
    return {};
}

struct DwDeclared {
    DwDie e;
    i64   file;
    i64   line;
};

static b32 dwdeclaredless(DwDeclared *a, DwDeclared *b)
{
    return a->file!=b->file ? a->file<b->file : a->line<b->line;
}

// The globals of the source that the call looked at is compiled from, and
// of what that includes, a toolchain's aside: in the order they are
// declared, each with what is open of it.
static Slice<DwRow> dwlistglobals(DwView *v, Arena *perm, Arena scratch, Slice<DwOpen> open)
{
    DwInfo           *d    = v->d;
    Slice<DwDeclared> all  = {};
    b32               part = 0;
    DwListing l = {};
    l.v    = v;
    l.work = &d->work;
    l.perm = perm;
    l.open = open;
    for (iz i = 0; i<d->globals.len && v->unit && d->work>=0; i++) {
        DwGlobal *g = &d->globals[i];
        d->work -= !(i & 63);
        if (!g->own || !g->name || &d->units[g->unit]!=v->unit) {
            continue;
        } else if (all.len == DW_VARS) {
            part = 1;
            break;
        }
        DwDie      e = dwdie(d, v->unit, g->off);
        DwDeclared x = {e, 0, 0};
        for (i32 k = 0; k<2 && e.tag && !x.line; k++) {  // its own word, or
            static u64 const want[] = {DW_AT_declfile, DW_AT_declline, DW_AT_spec};
            DwVal at[3] = {};                            // its class's
            dwattrs(d, &e, want, at, 3);
            x.file = dwnum(at[0], x.file);
            x.line = dwnum(at[1], 0);
            e      = dwref(d, e.u, at[2]);
        }
        all = push(&scratch, all, x);
    }
    sort(all.data, all.len, dwdeclaredless, scratch);
    for (iz i = 0; i<all.len && !dwfull(&l); i++) {
        Arena t    = scratch;
        Str   name = dwwhole(d, &t, all[i].e);
        DwObj o    = dwvariable(v, &t, all[i].e);
        Str   path = clone(perm, dwglobalpath(v, &t, &o, name));
        l.entry = (i32)all[i].e.off;
        dwlistat(&l, t, name, path.len ? path : Str{}, &o, 0);
    }
    if (dwfull(&l) || part) {
        dwlistmore(&l, {}, 0);
    }
    return l.rows;
}

static Slice<DwRow> dwshared(Slice<DwRow> r, b32 is)
{
    for (iz i = 0; i < r.len; i++) {
        r[i].shared = is;
    }
    return r;
}

// The same of a watch.
static Slice<DwRow> dwlistpath(DwView *v, Arena *perm, Arena scratch, Str path,
                               Slice<DwOpen> open)
{
    DwListing l = {};
    l.v    = v;
    l.work = &v->d->work;
    l.perm = perm;
    l.open = open;
    v->local = 0;
    DwObj o = dwfind(v, &scratch, path);
    dwlistat(&l, scratch, path, path, &o, 0);
    if (dwfull(&l) && l.rows.len>1) {
        dwlistmore(&l, {}, 0);
    }
    return dwshared(l.rows, !v->local);
}
