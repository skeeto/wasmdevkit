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

struct Module {
    Region         *mem;
    Arena           perm;
    Str             path;     // absolute
    Stamp           stamp;    // its file's as it was read
    u64             hash;     // of its bytes
    Str             err;      // why it isn't one, and then the rest is null
    Guest          *guest;
    Dbg             dbg;
    Run             run;
    Str             nolines;  // why it has no debug info, or null
    GuestListing    code;
    Slice<CodeRow>  rows;
    Source         *sources;  // as many as LineInfo.files
    i64             main;     // where its function main begins, or -1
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

// Where a source is on this machine: where the debug info says, or if the
// folders have moved since, where the longest part of its path is found
// from the module's folder or one above that. Null if nowhere. A library's
// file isn't taken for another of its name.
static Str findsource(Os *os, Module *m, Arena *perm, Arena scratch, LineFile *f)
{
    if (os_stamp(os, scratch, f->path).size >= 0) {
        return f->path;
    }
    iz root = pathroot(f->path, 1);
    for (iz i = root; i < f->path.len; i++) {
        if (i>root && f->path[i-1]!='/') {
            continue;
        }
        Str rest = cuthead(f->path, i);
        Str dir  = parentof(m->path);
        for (i32 up = 0; up<8 && dir.len && (f->own || find(rest, "/")>=0); up++) {
            Arena t = scratch;
            Str   p = concat(&t, concat(&t, dir, "/"), rest);
            if (os_stamp(os, t, p).size >= 0) {
                return clone(perm, p);
            }
            dir = parentof(dir);
        }
    }
    return {};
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
    s->path  = findsource(os, m, &m->perm, scratch, &m->dbg.src.files[file]);
    s->text  = s->path.data ? os_readfile(os, &m->perm, s->path) : Str{};
    if (!s->text.data) {
        return s;
    }
    s->newer = os_stamp(os, scratch, s->path).time > m->stamp.time;

    s->start = push(&m->perm, s->start, 0);
    for (iz i = 0; i < s->text.len; i++) {
        if (s->text.data[i] == '\n') {
            s->start = push(&m->perm, s->start, (i32)i+1);
        }
    }
    s->start = push(&m->perm, s->start, (i32)s->text.len+1);
    s->toks  = hlsource(&m->perm, s->text);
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


// Loading

// What is wrong with a file that Swashm won't load, or won't run as the
// user expects: in words about the file, if it's a common mistake.
static Str modulewhy(Arena *a, Str wasm, swashm_Load load)
{
    static u8 const magic[] = {0, 'a', 's', 'm'};
    Str text = fromswashm(load.message);
    b32 is   = wasm.len>=4 && !__builtin_memcmp(wasm.data, magic, 4);
    if (load.status == SWASHM_OOM) {
        return "There isn't enough memory to load it.";
    } else if (!is) {
        return "It isn't a WebAssembly module.";
    } else if (wasm.len>=8 && wasm[6]==1) {
        return "It's a component. Only core modules run here.";
    } else if (text == "malformed limits flags") {
        return "It has a memory or a table of a kind that Swashm doesn't run: shared, "
               "for threads, or with pages of another size.";
    }
    iz  at = load.offset;
    u8  op = text=="illegal opcode" && at>=0 && at<wasm.len ? wasm[at] : 0;
    if (op==0x06 || op==0x07 || op==0x18 || op==0x19 || op==0x09) {
        return "It has the older kind of exception instructions. Compile and link it "
               "with -mllvm -wasm-use-legacy-eh=false.";
    }
    Buf b(a, 256);
    print(&b, "Swashm says: ");
    print(&b, text);
    print(&b, ", at 0x");
    printhex(&b, (u64)at, hexdigits((u64)at));
    print(&b, load.func>=0 ? Str(" in function ") : Str{});
    if (load.func >= 0) {
        print(&b, (i64)load.func);
    }
    print(&b, ".");
    return finish(&b);
}

// Find where main begins, for the first step of a program to stop there. It
// may be put inline in what calls it.
static void modulemain(Module *m)
{
    DwInfo *d = &m->dbg.vars;
    for (iz i = 0; i<d->calls.len && m->main<0; i++) {
        d->work = DW_LOOK;
        if (dwname(d, dwcalldie(d, (i32)i)) != "main") {
            continue;
        }
        for (iz k = 0; k<m->dbg.places.len && m->main<0; k++) {
            DbgPlace *p = &m->dbg.places[k];
            if (p->flags&PLACE_BREAK && dwwithin(d, p->call, (i32)i)) {
                m->main = p->at;
            }
        }
    }
}

// The index of a function by the name that it's exported by, or -1.
static i32 moduleexport(Module *m, Str name)
{
    DwCur c = {m->dbg.wasm, 8};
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
            if (!kind && is==name && i<0x7fffffff) {
                return (i32)i;
            }
        }
        break;
    }
    return -1;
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
    m->main = -1;

    swashm_Str file = {m->path.data, m->path.len};
    m->stamp = os_stamp(os, m->perm, m->path);
    swashm_Str wasm = guestfile(file);
    if (!wasm.data) {
        m->err = m->stamp.size<0 ? Str("There is no such file.") : "It can't be read.";
        return m;
    }
    m->hash = hash(fromswashm(wasm));
    GuestOpen o = guestopen(wasm, SWASHM_LOAD_DEBUG);
    if (!o.guest) {
        wasm   = guestfile(file);  // once more, to see what is wrong in it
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
    m->code    = guestlisting(m->guest);
    modulerows(m);
    modulemain(m);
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
