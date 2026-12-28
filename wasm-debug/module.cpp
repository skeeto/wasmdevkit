// module.cpp: a module as it was loaded, with its sources and its code
//
// All that is about one build of a module is here, and in memory of its
// own, so that another takes its place at once. moduleload makes one on any
// thread. From then on it's the window's thread's, but for what the guest's
// needs (Dbg).
//
// A source is read as it's first asked for. It stays as it was then, though
// it's edited, since it's what this build was made of.
//
// This is free and unencumbered software released into the public domain.

struct Source {          // one of LineInfo.files
    b32          tried;
    b32          missed; // the user was told that it isn't here
    b32          newer;  // it was changed after the module was made
    Str          path;   // on this machine, or null
    Str          text;   // null data if it can't be read
    Slice<i32>   start;  // each line's first byte, and one past the last
    Slice<HlTok> toks;
    Slice<i32>   tok0;   // each line's first token
    u8          *code;   // by line: a breakpoint there stops there
};

enum : u32 {      // CodeRow.kind
    CODE_INSN,    // an instruction
    CODE_FUNC,    // a function's first line
    CODE_QUOTE,   // the line of source that the next instructions are of
    CODE_OTHER,   // an import, or nothing
};

struct CodeRow {
    u32 at;         // the offset of the instruction, or of the next
    u32 ref  : 30;  // guestline's, or a CODE_QUOTE's in LineInfo.rows
    u32 kind : 2;
};

struct FuncExport {
    Str name;
    i32 func;
};

struct Module {
    Region            *mem;
    Arena              perm;
    Str                path;     // absolute
    Stamp              stamp;    // its file's as it was read
    u64                hash;     // of its bytes
    Str                err;      // why it isn't one, and then the rest is null
    Guest             *guest;
    Dbg                dbg;
    Run                run;
    Str                nolines;  // why it has no debug info, or null
    Slice<FuncExport>  exports;
    GuestListing       code;
    Slice<CodeRow>     rows;
    Source            *sources;  // as many as LineInfo.files
    i64                main;     // where its main begins, or else its _start, or 0
    Str                views;    // the user's rules for values, or null if there
    Stamp              viewstamp; //  are none, their file's as it was read,
    Str                viewerr;  //   and why they aren't in use, or null
};

struct CodeRange {  // [lo, hi)
    u32 lo;
    u32 hi;
};



// Rows of code

// The line in effect at an offset, or null.
static LineRow *codeline(Module *m, u32 at)
{
    LineRow *r = linerowat(&m->dbg.src, (iz)at);
    return r && r->line && r->file>=0 && !(r->flags&LINE_END) ? r : 0;
}

static CodeRow coderowof(u32 at, iz ref, u32 kind)
{
    CodeRow r = {};
    r.at   = at;
    r.ref  = (u32)ref & 0x3fffffff;
    r.kind = kind & 3;
    return r;
}

// The listing's lines, the title aside, with a line of source before the
// first of the instructions that it's for.
static void modulerows(Module *m)
{
    LineInfo    *li   = &m->dbg.src;
    GuestListing c    = m->code;
    iz           k    = 0;   // the next instruction,
    iz           n    = 0;   // and row of the line table
    i32          file = -1;  // the line quoted last
    i32          line = 0;
    for (iz i = 1; i < c.nlines; i++) {
        b32     insn = k<c.ninsts && c.lines[k]==i;
        Str     text = fromswashm(guestline(m->guest, i));
        u32     at   = k<c.ninsts ? (u32)c.offsets[k] : (u32)m->dbg.wasm.len;
        CodeRow r    = coderowof(at, i, CODE_OTHER);
        if (startswith(text, "(func")) {
            r.kind = CODE_FUNC;
            file   = -1;
            line   = 0;
        } else if (startswith(text, "(import")) {
            r.at = 0;
        } else if (insn) {
            r.kind = CODE_INSN;
            iz row = -1;
            for (; n<li->rows.len && li->rows[n].at<=at; n++) {
                LineRow *t = &li->rows[n];
                b32      is = t->at==at && t->flags&LINE_STMT && !(t->flags&LINE_END);
                row = is && t->line && t->file>=0 ? n : row;
            }
            if (row>=0 && (li->rows[row].line!=line || li->rows[row].file!=file)) {
                line    = li->rows[row].line;
                file    = li->rows[row].file;
                m->rows = push(&m->perm, m->rows, coderowof(at, row, CODE_QUOTE));
            }
            k++;
        }
        m->rows = push(&m->perm, m->rows, r);
    }
}

// The row of the instruction at or before an offset, or 0.
static i64 coderow(Module *m, i64 at)
{
    iz lo = 0;
    iz hi = m->rows.len;
    while (lo < hi) {
        iz mid = lo + (hi - lo)/2;
        if ((i64)m->rows[mid].at <= at) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (; lo>1 && m->rows[lo-1].kind!=CODE_INSN; lo--) {}
    return lo ? lo-1 : 0;
}

// The code of a line, in order.
static Slice<CodeRange> coderanges(Module *m, Arena *a, i32 file, i32 line)
{
    Slice<CodeRange> r    = {};
    Slice<LineRow>   rows = m->dbg.src.rows;
    for (iz i = 0; i+1 < rows.len; i++) {
        LineRow *t = &rows.data[i];
        if (t->line!=line || t->file!=file || t->flags&LINE_END) {
            continue;
        }
        u32 hi = rows.data[i+1].at;
        if (r.len && r[r.len-1].hi==t->at) {
            r[r.len-1].hi = hi;
        } else if (hi > t->at) {
            r = push(a, r, CodeRange{t->at, hi});
        }
    }
    return r;
}

// Where a line of a library's begins. That is no place (plugdebug.cpp), so
// it's for a breakpoint to be on the instructions: on the first statement of
// the line in each function, and in each call that is put inline there. One
// more than the guest can have, at most.
static Slice<u32> linestarts(Module *m, Arena *a, i32 file, i32 line)
{
    LineInfo  *li   = &m->dbg.src;
    Slice<u32> r    = {};
    Arena      t    = carve(a, 1<<16);
    Slice<i32> seen = {};  // the calls of the function at hand
    iz         func = -1;
    for (iz i = 0; i<li->rows.len && r.len<=RUN_POINTS; i++) {
        LineRow *k = &li->rows.data[i];
        if (k->line!=line || k->file!=file || !(k->flags&LINE_STMT) || k->flags&LINE_END) {
            continue;
        }
        iz f = linefunc(li, (iz)k->at);
        if (f < 0) {
            continue;
        }
        seen.len = f==func ? seen.len : 0;
        func     = f;
        iz       at   = dbgfrom(li, m->dbg.module, k->at);
        LineRow *is   = linerowat(li, at);
        i32      call = dwcallat(&m->dbg.vars, (iz)k->at);
        b32      had  = !is || is->line!=line || is->file!=file;
        for (iz n = 0; n<seen.len && !had; n++) {
            had = seen[n] == call;
        }
        if (!had) {
            seen = push(&t, seen, call);
            r    = push(a, r, (u32)at);
        }
    }
    return r;
}

static b32 incode(Slice<CodeRange> r, u32 at)
{
    iz lo = 0;
    iz hi = r.len;
    while (lo < hi) {  // to the first that begins after it
        iz mid = lo + (hi - lo)/2;
        if (r[mid].lo <= at) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo && at<r[lo-1].hi;
}


// Sources

static Str parentof(Str path)  // its folder, or null past the last
{
    iz i = path.len;
    for (; i>0 && path[i-1]!='/'; i--) {}
    return i>1 ? takehead(path, i-1) : Str{};
}

// The last line of a source that has code.
static i32 lastline(LineInfo *li, i32 file)
{
    i32 r = 0;
    for (iz i = 0; i < li->rows.len; i++) {
        LineRow *k = &li->rows.data[i];
        r = k->file==file && k->line>r ? k->line : r;
    }
    return r;
}

// Whether a file may be a source of the module: it's there, and has as many
// lines as that has at least.
static b32 maybesource(Os *os, Arena scratch, Str path, i32 lines)
{
    if (os_stamp(os, scratch, path).size < 0) {
        return 0;
    }
    Str s = os_readfile(os, &scratch, path);
    for (iz i = 0; i<s.len && lines>1; i++) {
        lines -= s.data[i] == '\n';
    }
    return lines <= 1;
}

// Whether a path is on another computer, where asking for it may send the
// user's name and more, though the module isn't from there.
static b32 foreign(Str path, Str module)
{
    iz  root = pathroot(path, WINPATHS);
    b32 its  = module.len>=root && equalfold(takehead(module, root), takehead(path, root));
    return netpath(path, WINPATHS) && !its;
}

// Where a source is on this machine: where the debug info says, or if the
// folders have moved since, where the longest part of its path is found
// from the module's folder or one above that. A path that isn't absolute
// is by the folder that it was built in, which may be any of those too, and
// only at last by the current one. Null if nowhere. A library's file isn't
// taken for another of its name.
static Str findsource(Os *os, Module *m, Arena *perm, Arena scratch, i32 file)
{
    LineFile *f     = &m->dbg.src.files[file];
    i32       lines = lastline(&m->dbg.src, file);
    iz        root  = pathroot(f->path, WINPATHS);
    if (root && !foreign(f->path, m->path) && maybesource(os, scratch, f->path, lines)) {
        return f->path;
    }
    for (iz i = root; i < f->path.len; i++) {
        if (i>root && f->path[i-1]!='/') {
            continue;
        }
        Str rest = cuthead(f->path, i);
        Str dir  = parentof(m->path);
        iz  most = pathroot(m->path, WINPATHS) - 1;  // no higher than C: or //host/share
        for (i32 up = 0; up<8 && dir.len>=most && dir.len && (f->own || find(rest, "/")>=0); up++) {
            Arena t = scratch;
            Str   p = join(&t, dir, rest);
            if (maybesource(os, t, p, lines)) {
                return clone(perm, p);
            }
            dir = parentof(dir);
        }
    }
    return !root && maybesource(os, scratch, f->path, lines) ? f->path : Str{};
}

// A file's text as UTF-8, without a byte order mark. What isn't UTF-8 is
// taken for Latin-1, as old sources have it.
static Str sourcetext(Arena *a, Str s)
{
    b32 odd = 0;
    s = startswith(s, "\xef\xbb\xbf") ? cuthead(s, 3) : s;
    for (iz i = 0; i<s.len && !odd;) {
        odd = utf8strict(s, &i) < 0;
    }
    if (!odd) {
        return s;
    }
    Buf b(a, s.len + s.len/8 + 64);
    for (iz i = 0; i < s.len;) {
        iz  at = i;
        b32 ok = utf8strict(s, &i) >= 0;
        for (; at < i; at++) {
            u8 c[4];
            print(&b, ok ? Str{s.data+at, 1} : Str{c, utf8encode(c, s[at])});
        }
    }
    return finish(&b);
}

// Whether a source is C++, by its name: a header is if the module has any
// source of that.
static b32 iscxx(Module *m, Str path)
{
    if (endswith(path, ".c") || endswith(path, ".h")) {
        for (iz i = 0; i<m->dbg.src.files.len && endswith(path, ".h"); i++) {
            LineFile *f = &m->dbg.src.files[i];
            if (f->own && !endswith(f->path, ".h") && !endswith(f->path, ".c")) {
                return 1;
            }
        }
        return 0;
    }
    return 1;
}

// One of LineInfo.files, read on the first call. Its text is null if it
// can't be.
static Source *modulesource(Os *os, Module *m, Arena scratch, i32 file)
{
    Source *s = &m->sources[file];
    if (s->tried) {
        return s;
    }
    s->tried = 1;
    s->path  = findsource(os, m, &m->perm, scratch, file);
    s->text  = s->path.data ? os_readfile(os, &m->perm, s->path) : Str{};
    if (!s->text.data) {
        return s;
    }
    s->text  = sourcetext(&m->perm, s->text);
    s->newer = os_stamp(os, scratch, s->path).time > m->stamp.time;

    s->start = push(&m->perm, s->start, 0);
    for (iz i = 0; i < s->text.len; i++) {
        if (s->text.data[i] == '\n') {
            s->start = push(&m->perm, s->start, (i32)i+1);
        }
    }
    s->start = push(&m->perm, s->start, (i32)s->text.len+1);
    s->toks  = hlsource(&m->perm, s->text, iscxx(m, m->dbg.src.files[file].path));
    iz k = 0;
    for (iz i = 0; i+1 < s->start.len; i++) {
        for (; k<s->toks.len && s->toks[k].end<=s->start[i]; k++) {}
        s->tok0 = push(&m->perm, s->tok0, (i32)k);
    }
    s->code = alloc<u8>(&m->perm, s->start.len+1);
    for (iz i = 0; i < m->dbg.places.len; i++) {
        DbgPlace *p = &m->dbg.places[i];
        if (p->file==file && p->flags&PLACE_BREAK && p->line>0 && p->line<s->start.len) {
            s->code[p->line] = 1;
        }
    }
    for (iz i = 0; i<m->dbg.src.rows.len && !m->dbg.src.files[file].own; i++) {
        LineRow *r = &m->dbg.src.rows.data[i];
        if (r->file==file && r->flags&LINE_STMT && r->line>0 && r->line<s->start.len) {
            s->code[r->line] = 1;
        }
    }
    return s;
}

static i32 sourcelines(Source *s)
{
    return s->text.data ? (i32)s->start.len - 1 : 0;
}

static Str sourceline(Source *s, i32 line)  // from 1, or null
{
    if (line<1 || line>sourcelines(s)) {
        return {};
    }
    i32 beg = s->start[line-1];
    i32 end = s->start[line] - 1;
    end -= end>beg && s->text[end-1]=='\r';
    return span(s->text.data+beg, s->text.data+end);
}


// Names

static Str typenameof(swashm_Type t);  // command.cpp

enum : u64 { DW_AT_linkage = 0x6e };  // DW_AT_linkage_name, which dwarfvars.cpp doesn't read

enum : u8 {  // opcodes that plugdebug.cpp doesn't name
    WASM_CATCH    = 0x07,
    WASM_CATCHALL = 0x19,
};

static Slice<FuncExport> functionexports(Str wasm, Arena *a)
{
    Slice<FuncExport> r = {};
    DwCur             c = {wasm, 8};
    while (c.at<c.b.len && !c.bad) {
        u64 id   = dwint(&c, 1);
        Str body = dwbytes(&c, dwuleb(&c));
        if (id != 7) {
            continue;
        }
        DwCur e = {body, 0};
        for (u64 n = dwuleb(&e); n && !e.bad; n--) {
            Str is   = dwbytes(&e, dwuleb(&e));
            u64 kind = dwint(&e, 1);
            u64 i    = dwuleb(&e);
            if (!kind && i<0x7fffffff && !e.bad) {
                r = push(a, r, FuncExport{is, (i32)i});
            }
        }
        break;
    }
    return r;
}

// The index of a function by a name that it's exported by, or -1.
static i32 functionexported(Module *m, Str name)
{
    for (iz i = 0; i < m->exports.len; i++) {
        if (m->exports[i].name == name) {
            return m->exports[i].func;
        }
    }
    return -1;
}

// The offset where a function's first line begins, or its first instruction,
// or 0 if there's no such function.
static i64 functionfirst(Module *m, i32 func)
{
    swashm_DebugFunc f = swashm_debugfunc(m->dbg.module, func);
    if (f.funcidx < 0) {
        return 0;
    }
    DbgPlace *p = dbgplacefrom(m->dbg.places, f.start);
    for (; p && p<m->dbg.places.data+m->dbg.places.len && p->at<f.body+f.size; p++) {
        if (p->flags & PLACE_BREAK) {
            return p->at;
        }
    }
    return swashm_debugsite(m->dbg.module, f.start);
}

// The index of a function by its own name, or -1.
static i32 functionnamed(Module *m, Str name)
{
    swashm_Module *sm = m->dbg.module;
    for (i32 i = swashm_debuginfo(sm).nfuncimports; swashm_debugfunc(sm, i).funcidx>=0; i++) {
        if (fromswashm(swashm_debugfunc(sm, i).name) == name) {
            return i;
        }
    }
    return -1;
}

// Whether a function is C's or C++'s main, by its entry: one in a namespace
// or a class has another name for the linker.
static b32 ismain(DwInfo *d, DwDie e)
{
    static u64 const want[] = {DW_AT_linkage, DW_AT_origin, DW_AT_spec};
    d->work = DW_LOOK;
    b32 r = dwname(d, e) == "main";
    for (i32 i = 0; i<4 && e.tag && r; i++) {
        DwVal v[3] = {};
        dwattrs(d, &e, want, v, 3);
        r = !v[0].form;
        e = dwref(d, e.u, v[1].form ? v[1] : v[2]);
    }
    return r;
}

// Find where main begins, for the first step of a program to stop there. It
// has other names in Wasm, by its parameters, and may be put inline in what
// calls it.
static i64 modulemain(Module *m)
{
    static Str names[] = {"__main_argc_argv", "__original_main", "main"};
    for (iz i = 0; i < countof(names); i++) {
        i64 at = functionfirst(m, functionnamed(m, names[i]));
        if (at > 0) {
            return at;
        }
    }
    DwInfo *d = &m->dbg.vars;
    for (i32 i = 0; i < d->calls.len; i++) {
        iz n = ismain(d, dwcalldie(d, i)) ? m->dbg.places.len : 0;
        for (iz k = 0; k < n; k++) {
            DbgPlace *p = &m->dbg.places[k];
            i32       c = p->call;
            for (; c > i; c = d->calls[c].up) {}
            if (p->flags&PLACE_BREAK && c==i) {
                return p->at;
            }
        }
    }
    return functionfirst(m, functionexported(m, "_start"));
}

// The index of the function that is meant by an export, or -1. It's the one
// exported, but if the module has constructors, the linker exports another
// that calls those first, NAME.command_export.
static i32 functionbehind(Module *m, Str name)
{
    static Str const wrap = ".command_export";
    i32 r   = functionexported(m, name);
    Str own = r<0 ? Str{} : fromswashm(swashm_debugfunc(m->dbg.module, r).name);
    i32 of  = endswith(own, wrap) ? functionnamed(m, cuttail(own, wrap.len)) : -1;
    return of<0 ? r : of;
}

// Whether an export is a function to call: the instance's making does that
// with the one that begins it.
static b32 exportcalls(swashm_Port *p)
{
    return p->type.kind==SWASHM_EXTERN_FUNC && fromswashm(p->name)!="_initialize";
}

// For printing types while there is no stop. The arena is to have 512 KiB.
static DwView moduletypes(Module *m, Arena *a)
{
    DwView v = {};
    v.d     = &m->dbg.vars;
    v.rules = m->dbg.rules;
    v.call  = -1;
    dwview(&v, a);
    return v;
}

// What an exported function takes and returns, as its source has it, or else
// as Wasm does: (i32, i32) -> i32. Both, if Wasm's takes more or fewer: a
// large result, for one, goes where a pointer before the others says.
static void printsignature(Buf *b, Module *m, DwView *v, swashm_Port *p)
{
    i64 at = functionfirst(m, functionbehind(m, fromswashm(p->name)));
    v->d->work = DW_LOOK;
    swashm_Signature s = p->type.sig;
    i32              n = at>0 ? dwsignature(v, b, (iz)at) : -1;
    if (n == s.nparams) {
        return;
    }
    print(b, n<0 ? Str{} : Str(", in Wasm "));
    putbyte(b, '(');
    for (iz i = 0; i < s.nparams; i++) {
        print(b, i ? Str(", ") : Str{});
        print(b, typenameof(s.params[i]));
    }
    print(b, s.nresults ? Str(") -> ") : Str(")"));
    print(b, s.nresults>1 ? Str("(") : Str{});
    for (iz i = 0; i < s.nresults; i++) {
        print(b, i ? Str(", ") : Str{});
        print(b, typenameof(s.results[i]));
    }
    print(b, s.nresults>1 ? Str(")") : Str{});
}

// The index of a global by its name, or -1.
static i32 globalnamed(Module *m, Str name)
{
    enum : u64 { GLOBALS = 7 };  // of the name section
    for (iz i = 0; i < swashm_customcount(m->dbg.module); i++) {
        swashm_Custom s = swashm_customat(m->dbg.module, i);
        DwCur         c = {fromswashm(s.data), 0};
        while (fromswashm(s.name)=="name" && c.at<c.b.len && !c.bad) {
            u64   id = dwint(&c, 1);
            DwCur e  = {dwbytes(&c, dwuleb(&c)), 0};
            for (u64 n = id==GLOBALS ? dwuleb(&e) : 0; n && !e.bad; n--) {
                u64 at = dwuleb(&e);
                if (dwbytes(&e, dwuleb(&e))==name && at<0x7fffffff) {
                    return (i32)at;
                }
            }
        }
    }
    return -1;
}


// How values show

static Str const libcxx =
#include "libcxx.views"
;

// The user's file of rules for a module's types (dwviews.cpp), in the folder
// of the module or the nearest one above that has it, or null.
static Str findviews(Os *os, Module *m, Arena *a)
{
    Str dir  = parentof(m->path);
    iz  most = pathroot(m->path, WINPATHS) - 1;
    while (dir.len>=most && dir.len) {
        Arena t = *a;
        Str   p = join(&t, dir, "types.views");
        if (os_stamp(os, t, p).size >= 0) {
            return clone(a, p);
        }
        dir = parentof(dir);
    }
    return {};
}

// Read the rules anew, if there are others than before: the user's, and
// after them those for C++'s library. The guest isn't to be running.
static b32 moduleviews(Os *os, Module *m, Arena scratch)
{
    Str   path = findviews(os, m, &scratch);
    Stamp now  = path.data ? os_stamp(os, scratch, path) : Stamp{};
    if (m->dbg.rules && path==m->views && now.time==m->viewstamp.time &&
            now.size==m->viewstamp.size) {
        return 0;
    }
    ViewErr    e    = {};
    Str        text = path.data ? os_readfile(os, &m->perm, path) : Str{};
    text = sourcetext(&m->perm, text);
    ViewRules *r    = viewparse(&m->perm, 0, text, &e, 1);
    m->views     = path.data ? clone(&m->perm, path) : Str{};
    m->viewstamp = path.data && !text.data ? Stamp{} : now;  // to try that again
    m->viewerr   = {};
    if (e.why.len || (path.data && !text.data)) {
        Buf b(&m->perm, 128);
        print(&b, m->views);
        if (e.why.len) {
            print(&b, ":");
            print(&b, (i64)e.line);
        }
        print(&b, ": ");
        print(&b, e.why.len ? e.why : Str("it can't be read"));
        m->viewerr = finish(&b);
    }
    ViewErr none = {};
    m->dbg.rules = viewparse(&m->perm, r, libcxx, &none, 0);
    return 1;
}


// Loading

static b32 ismodule(Str file)  // by its first bytes
{
    static u8 const magic[] = {0, 'a', 's', 'm'};
    return file.len>=4 && !__builtin_memcmp(file.data, magic, 4);
}

static b32 legacyexn(u8 op)  // of the exceptions before exnref
{
    return op==WASM_TRY || op==WASM_CATCH || op==WASM_RETHROW || op==WASM_DELEGATE ||
           op==WASM_CATCHALL;
}

// What is wrong with a file that Swashm won't load, or won't run as the
// user expects: in words about the file, if it's a common mistake.
static Str modulewhy(Arena *a, Str wasm, swashm_Load load)
{
    Str text = fromswashm(load.message);
    if (load.status == SWASHM_OOM) {
        return "There isn't enough memory to load it.";
    } else if (!ismodule(wasm)) {
        return "It isn't a WebAssembly module.";
    } else if (wasm.len>=8 && wasm[6]==1) {
        return "It's a component. Only core modules run here.";
    } else if (text == "malformed limits flags") {
        return "It has a memory or a table of a kind that Swashm doesn't run: shared, "
               "for threads, or with pages of another size.";
    }
    iz at = load.offset;
    if (text=="illegal opcode" && at>=0 && at<wasm.len && legacyexn(wasm[at])) {
        return "It has the older kind of exception instructions. Compile and link it "
               "with -mllvm -wasm-use-legacy-eh=false.";
    }
    Buf b(a, 256);
    print(&b, "Swashm says: ");
    print(&b, text);
    print(&b, ", at ");
    dwhex(&b, (u64)at);
    if (load.func >= 0) {
        print(&b, " in function ");
        print(&b, (i64)load.func);
    }
    print(&b, ".");
    return finish(&b);
}

// Load a module, on any thread. It's never null, but may have err.
static Module *moduleload(Os *os, Str path)
{
    Region *mem = os_reserve((iz)1<<36);
    Arena   a   = newarena(mem);
    Module *m   = alloc<Module>(&a);
    m->mem  = mem;
    m->path = clone(&a, path);
    m->perm = a;

    m->stamp = os_stamp(os, m->perm, m->path);
    swashm_Str wasm = guestfile(toswashm(m->path));
    if (!wasm.data) {
        m->err = m->stamp.size<0 ? Str("There is no such file.") : "It can't be read.";
        return m;
    }
    m->hash = hash(fromswashm(wasm));
    GuestOpen o = guestopen(wasm);
    if (!o.guest) {
        wasm   = guestfile(toswashm(m->path));  // once more, to see what is wrong in it
        m->err = modulewhy(&m->perm, fromswashm(wasm), o.load);
        guestfree(wasm);
        return m;
    }
    swashm_Module *sm = guestmodule(o.guest);
    for (iz i = 0; i < swashm_customcount(sm); i++) {
        if (fromswashm(swashm_customat(sm, i).name) == "linking") {
            guestclose(o.guest);
            m->err = "It's an object file. Link it first.";
            return m;
        }
    }

    m->guest   = o.guest;
    m->nolines = runload(&m->run, m->guest, &m->dbg);
    m->sources = alloc<Source>(&m->perm, m->dbg.src.files.len);
    m->exports = functionexports(m->dbg.wasm, &m->perm);
    m->code    = guestlisting(m->guest);
    m->main    = modulemain(m);
    moduleviews(os, m, newarena(m->run.work));
    modulerows(m);
    return m;
}

// Free it. Its guest, if it can't be killed, frees itself later.
static void moduleclose(Module *m, i32 ms)
{
    if (m->guest) {
        runclose(&m->run, ms);
    }
    os_release(m->mem);
}
