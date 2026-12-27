static Str db_stops    = testfile(TESTS "/prospero", "stops.wasm");
static Str db_stops64  = testfile(TESTS "/prospero", "stops64.wasm");
static Str db_source   = testfile(TESTS "/prospero", "stops.c");
static Str db_throws   = testfile(TESTS "/prospero", "throws.wasm");
static Str db_uncaught = testfile(TESTS "/prospero", "uncaught.wasm");
static Str db_shapes   = testfile(TESTS "/prospero", "shapes.wasm");

static Str const DB_SOURCE = "/prospero/tests/plugins/stops.c";

// The name in a line's comment, //@NAME, or null.
static Str dbmark(Str line)
{
    iz at = find(line, "//@");
    return at>0 ? trim(cuthead(line, at+3)) : Str{};
}

static Str dbline(i32 line)
{
    Cut c = {{}, db_source, 1};
    for (i32 i = 0; i < line; i++) {
        c = cut(c.tail, '\n');
    }
    return c.head;
}

// The line with a name, or 0.
static i32 dbnumber(Str name)
{
    i32 n = 1;
    for (Str rest = db_source; rest.len; n++) {
        Cut c = cut(rest, '\n');
        if (dbmark(c.head) == name) {
            return n;
        }
        rest = c.tail;
    }
    return 0;
}

// Set a breakpoint on the line with a name.
static void dbbreak(DbRig *r, Str name, b32 off = 0)
{
    Slice<DbgBreak> all = {};
    for (iz i = 0; i < r->d.breaks.len; i++) {
        all = push(r->a, all, r->d.breaks[i]);
    }
    DbgBreak b = {};
    b.id     = ++r->d.ids;
    b.source = DB_SOURCE;
    b.line   = dbnumber(name);
    b.text   = trim(dbline(b.line));
    b.off    = off;
    dbgkeep(r->os, &r->d, push(r->a, all, b), r->x);
}

// A row's line, by its name, or by its file and number if that isn't the
// source here.
static Str dbrow(Arena *a, LineInfo *li, LineRow *r)
{
    Str path = li->files[r->file].path;
    return path==DB_SOURCE ? dbmark(dbline(r->line)) :
           concat(a, concat(a, basename(path), ":"), istr(a, r->line));
}

// The line where its call stopped: that of the first frame of its own
// code.
static Str dbwhere(DbRig *r)
{
    PlugHalt *h = plugheld(r->p);
    Plugin   *p = h ? h->slot->p : 0;
    for (iz i = 0; h && i < h->nframes; i++) {
        i64 at = h->frames[i].frame.offset;
        if (at>=0 && dbgmine(&p->src, &p->vars, p->places, at)) {
            LineRow *row = dbgwhere(&p->src, (iz)at);
            return row ? dbrow(r->a, &p->src, row) : Str("?");
        }
    }
    return h ? Str("(none)") : Str{};
}

static Str dbstop(DbRig *r)  // "KIND LINE", or null if it runs
{
    PlugHalt *h = plugheld(r->p);
    return h ? concat(r->a, concat(r->a, halts[h->kind], " "), dbwhere(r)) : Str{};
}

// The frames of the stop, each its function and its line, by its name,
// one of others' code in parentheses.
static Str dbstack(DbRig *r)
{
    PlugHalt *h = plugheld(r->p);
    Plugin   *p = h ? h->slot->p : 0;
    Buf       b(r->a, 256);
    for (iz i = 0; h && i < h->nframes; i++) {
        swashm_Frame *f = &h->frames[i].frame;
        LineRow      *w = f->offset<0 ? 0 : dbgwhere(&p->src, (iz)f->offset);
        b32           o = f->offset>=0 && dbgmine(&p->src, &p->vars, p->places, f->offset);
        print(&b, i ? Str(" < ") : Str(""));
        print(&b, o ? Str("") : Str("("));
        print(&b, plugstr(f->name));
        print(&b, o ? Str(":") : Str(")"));
        print(&b, o && w ? dbrow(r->a, &p->src, w) : Str(""));
    }
    return finish(&b);
}

static void dbgo(DbRig *r, i32 how)
{
    pluggo(plugheld(r->p)->slot->p, r->x, how);
}

// Go on one way until it stops no more: the lines it stops at, from where
// it is, by their names.
static Str dbwalk(DbRig *r, i32 how, i32 max = 200)
{
    Buf b(r->a, 1024);
    for (i32 i = 0; i<max && plugheld(r->p); i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, dbwhere(r));
        dbgo(r, how);
        dbrun(r);
    }
    return finish(&b);
}

// Go on by each letter in turn, (c)ontinue, (o)ver, (i)nto or o(u)t: the
// lines it stops at, from where it is, or "end". A - before them takes
// its breakpoints away.
static Str dbways(DbRig *r, Str how)
{
    if (how.len && how[0]=='-') {
        dbunbreak(r);
        how = cuthead(how, 1);
    }
    Buf b(r->a, 256);
    print(&b, plugheld(r->p) ? dbwhere(r) : Str("end"));
    for (iz i = 0; i<how.len && plugheld(r->p); i++) {
        dbgo(r, how[i]=='c' ? GO_ON : how[i]=='o' ? GO_OVER : how[i]=='i' ? GO_INTO : GO_OUT);
        dbrun(r);
        putbyte(&b, ' ');
        print(&b, plugheld(r->p) ? dbwhere(r) : Str("end"));
    }
    return finish(&b);
}

// The module with a start function: its export named starts.
static Str dbstarts(Arena *a, Str wasm)
{
    iz  exports = 0;
    iz  after   = 0;  // the first section that comes after it
    for (DwCur c = {wasm, 8}; c.at < wasm.len;) {
        iz  at = c.at;
        u64 id = dwint(&c, 1);
        iz  n  = (iz)dwuleb(&c);
        exports = id==7 ? c.at : exports;
        after   = id>8 && id<=12 && !after ? at : after;
        c.at += n;
    }
    DwCur c = {wasm, exports};
    i32   f = -1;
    for (u64 n = dwuleb(&c); n; n--) {
        Str name = dwbytes(&c, dwuleb(&c));
        dwint(&c, 1);
        u64 idx = dwuleb(&c);
        f = name=="starts" ? (i32)idx : f;
    }
    u8 sect[] = {8, 1, (u8)f};
    return f<0 || f>127 ? Str{} :
           concat(a, concat(a, takehead(wasm, after), Str{sect, 3}), cuthead(wasm, after));
}

// A statement begins on each line marked in the source, and on no other;
// and where a breakpoint on another line goes, or on one that only jumps.
static void testdebugplaces(Test *t, Arena *a, Str wasm)
{
    DbRig *r = dbrig(a, wasm);
    dbload(r);
    Plugin *p = r->p;
    expect(t, "debug.load", p->problem, "");
    i32 file = linesource(&p->src, DB_SOURCE);
    Buf got(a, 1024);
    Buf want(a, 1024);
    i32 n = 1;
    for (Str rest = db_source; rest.len; n++) {
        Cut c = cut(rest, '\n');
        b32 any = 0;
        for (iz i = 0; i < p->places.len; i++) {
            any |= p->places[i].file==file && p->places[i].line==n &&
                   p->places[i].flags&PLACE_BREAK;
        }
        if (any) {
            print(&got, (i64)n);
            putbyte(&got, ' ');
        }
        if (dbmark(c.head).len && !startswith(c.head, "//")) {
            print(&want, (i64)n);
            putbyte(&want, ' ');
        }
        rest = c.tail;
    }
    expect(t, "debug.places", finish(&got), finish(&want));

    static struct { Str line; i32 past; Str want; } goes[] = {
        {"least",     0,  "least"},
        {"elseif",    0,  "elseif"},
        {"else",      0,  "even"},      // which only ends the arm before it
        {"break",     0,  "break"},
        {"least",    -2,  "least"},     // its function's first line, above it
        {"one",       1,  "recurse"},   // a } that ends an arm
        {"sum",       2,  "again"},     // an attribute's line
        {"triangle",  1,  "(none)"},    // between two functions
        {"turn",      0,  "more"},      // which only goes back
        {"round",    -1,  "round"},     // its function's, with a comment
        {"round",    -2,  "(none)"},    // above it
        {"done",      3,  "skill"},     // the next function's first line
        {"skills",    3,  "(none)"},    // past the last
    };
    for (iz i = 0; i < countof(goes); i++) {
        i32 line = dbnumber(goes[i].line) + goes[i].past;
        i32 to   = dbgsettle(p->scopes, p->places, file, line, trim(dbline(line)));
        expect(t, concat(a, concat(a, "debug.settle.", goes[i].line), istr(a, goes[i].past)),
               to ? dbmark(dbline(to)) : Str("(none)"), goes[i].want);
    }
    plugfree(p);
}

// An optimized build's: a call inlined has lines of its own, one of which
// clang marked no statement on, and a line's second statement, in another
// column, is for steps alone (*).
static void testdebuginlined(Test *t, Arena *a)
{
    DbRig *r = dbrig(a, li_lineso);
    dbload(r);
    Plugin *p = r->p;
    Buf     b(a, 256);
    for (iz i = 0; i < p->places.len; i++) {
        print(&b, i ? Str(" ") : Str(""));
        print(&b, basename(p->src.files[p->places[i].file].path));
        putbyte(&b, ':');
        print(&b, (i64)p->places[i].line);
        print(&b, p->places[i].flags&PLACE_BREAK ? Str("") : Str("*"));
    }
    expect(t, "debug.inlined", finish(&b), "lines.c:27 lines.c:29 lines.c:32 lines.c:32* "
           "lines.c:22 lines.h:7 lines.h:8 lines.c:23");
    plugfree(p);
}

// The places that rows give over a module's code, in the room that a
// load gives them and no more.
static Slice<DbgPlace> dbplaces(Arena *a, LineInfo *li, swashm_Module *m)
{
    DwInfo  none = {};
    iz      most = dbgmost(li, &none, dbgbytes(m));
    DbgSize need = dbgsize(most, li, &none);
    Arena   perm = carve(a, need.perm);
    Arena   work = carve(a, need.scratch);
    return dbgplaces(&perm, work, li, &none, m, most);
}

// Made-up rows over the module's code: a site of each instruction that
// does something begins a statement, and a row on another goes on to the
// next of those.
static void testdebugrows(Test *t, Arena *a, Str wasm)
{
    DbRig *r = dbrig(a, wasm);
    dbload(r);
    swashm_Module *m     = r->p->module;
    Str            code  = dbgbytes(m);
    LineFunc       loops = r->p->funcs[linefunc(&r->p->src, r->p->places[0].at)];
    i32            here  = linesource(&r->p->src, DB_SOURCE);
    for (iz i = 0; i < r->p->places.len; i++) {
        DbgPlace *p = &r->p->places[i];
        b32       is = p->file==here && p->line==dbnumber("zero");
        loops = is ? r->p->funcs[linefunc(&r->p->src, p->at)] : loops;
    }
    LineFile file = {"/x.c", 1};
    LineInfo li   = {};
    li.files = {&file, 1, 1};

    // As many as there can be: a line at each site of each function, then
    // four statements of one at each of a function's
    for (i32 per = 1; per <= 4; per += 3) {
        Arena b    = *a;
        iz    want = 0;
        li.funcs = r->p->funcs;
        if (per > 1) {
            li.funcs = {&loops, 1, 1};
        }
        li.rows = {};
        for (iz i = 0; i < li.funcs.len; i++) {
            iz  end  = li.funcs[i].end;
            i32 last = 0;
            for (iz k = swashm_debugsite(m, li.funcs[i].beg); k>=0 && k<end;
                    k = swashm_debugsite(m, k+1)) {
                last  = code[k]==WASM_BLOCK || code[k]==WASM_LOOP || code[k]==WASM_END ||
                        code[k]==WASM_ELSE;
                want += !last;
                for (i32 n = 0; n < per; n++) {
                    LineRow row = {(u32)k, (i32)(li.rows.len/per) + 1, 0, ((u32)n + 1) & 0xffffff, LINE_STMT};
                    li.rows = push(&b, li.rows, row);
                }
            }
            want += last;  // the function's end is one, with nothing after it
        }
        expect(t, concat(&b, "debug.rows.most.", istr(&b, per)),
               istr(&b, dbplaces(&b, &li, m).len), istr(&b, want));
    }

    // One row of a function with two loops: each turn is one for steps
    {
        Arena   b    = *a;
        LineRow rows[] = {{(u32)swashm_debugsite(m, loops.beg), 7, 0, 1, LINE_STMT}};
        li.funcs = {&loops, 1, 1};
        li.rows  = {rows, countof(rows), countof(rows)};
        Slice<DbgPlace> places = dbplaces(&b, &li, m);
        Str got = {};
        for (iz i = 0; i < places.len; i++) {
            got = concat(&b, got, places[i].flags&PLACE_BREAK ? Str("break ") : Str("step "));
            got = concat(&b, got, istr(&b, places[i].line));
            got = concat(&b, got, ", ");
        }
        expect(t, "debug.rows.turns", got, "break 7, step 7, step 7, ");
    }

    // A line goes on over code without one, to where its code does
    // something
    {
        Arena b     = *a;
        iz    block = loops.beg;
        for (; block>=0 && code[block]!=WASM_BLOCK; block = swashm_debugsite(m, block+1)) {}
        iz      next   = swashm_debugsite(m, block + 1);
        LineRow rows[] = {
            {(u32)swashm_debugsite(m, loops.beg), 4, 0, 1, LINE_STMT},
            {(u32)block,     5, 0, 1, LINE_STMT},
            {(u32)next,      0, 0, 0, 0},
        };
        li.rows = {rows, countof(rows), countof(rows)};
        Slice<DbgPlace> places = dbplaces(&b, &li, m);
        i32 n = 0;
        for (iz i = 0; i < places.len; i++) {
            n += places[i].flags&PLACE_BREAK && places[i].line==5;
        }
        expect(t, "debug.rows.noline", istr(&b, n), "1");
    }

    plugfree(r->p);

    // A statement of a function's end, which has nothing after it, is at
    // the last of its bytes, if that is reached, as in this one
    {
        Arena b = *a;
        r = dbrig(&b, db_throws);
        dbload(r);
        LineFunc f      = r->p->funcs[r->p->funcs.len-1];
        LineRow  rows[] = {{f.beg, 5, 0, 1, LINE_STMT}, {f.end - 1, 6, 0, 1, LINE_STMT}};
        li.funcs = {&f, 1, 1};
        li.rows  = {rows, countof(rows), countof(rows)};
        Slice<DbgPlace> places = dbplaces(&b, &li, r->p->module);
        expect(t, "debug.rows.end", istr(&b, places.len==2 && places[1].at==f.end-1), "1");
        plugfree(r->p);
    }
}

// The places that rows give over the code of shapes.wat. Each row is
// "AT:LINE.COL", AT its byte there, and then x if it is no statement, l in
// a library's file, f in another of its own, or e for an end. Each place
// is "AT:LINE", then f in that file, * if for steps alone, and ! if it
// only jumps.
static Str dbshape(Arena *a, LineInfo *li, swashm_Module *m, Str rows)
{
    LineFunc f   = li->funcs[1];
    i64      beg = swashm_debugsite(m, f.beg);
    li->rows = {};
    for (Str rest = rows; rest.len;) {
        Cut     row  = cut(rest, ' ');
        Cut     at   = cut(row.head, ':');
        Cut     line = cut(at.tail, '.');
        LineRow r    = {};
        r.at    = (u32)(beg + parseint(at.head).val);
        r.line  = (i32)parseint(line.head).val;
        r.col   = (u32)(line.tail[0] - '0') & 0xffffff;
        r.flags = LINE_STMT;
        for (iz i = 1; i < line.tail.len; i++) {
            switch (line.tail[i]) {
            case 'x': r.flags = 0;        break;
            case 'e': r.flags = LINE_END; break;
            case 'l': r.file  = 1;        break;
            case 'f': r.file  = 2;        break;
            }
        }
        li->rows = push(a, li->rows, r);
        rest = row.tail;
    }
    Slice<DbgPlace> places = dbplaces(a, li, m);
    Buf b(a, 256);
    for (iz i = 0; i < places.len; i++) {
        DbgPlace *p = &places[i];
        print(&b, i ? Str(" ") : Str(""));
        print(&b, (i64)p->at - beg);
        putbyte(&b, ':');
        print(&b, (i64)p->line);
        print(&b, p->file==2             ? Str("f") : Str(""));
        print(&b, p->flags & PLACE_BREAK ? Str("")  : Str("*"));
        print(&b, p->flags & PLACE_JUMP  ? Str("!") : Str(""));
    }
    return finish(&b);
}

// Where a statement's place is, by the shape of the code at its row. The
// loop's turn, at 5, is one too, of the line in effect.
static void testdebugshapes(Test *t, Arena *a)
{
    DbRig *r = dbrig(a, db_shapes);
    dbload(r);
    expect(t, "debug.shapes", r->p->problem, "");
    LineFile files[] = {{"/x.c", 1}, {"/rustc/x.rs", 0}, {"/y.c", 1}};
    LineInfo li      = {};
    li.files = {files, countof(files), countof(files)};
    li.funcs = r->p->funcs;
    static struct { Str rows; Str want; } shapes[] = {
        {"0:4.1",                        "0:4 5:4*"},
        {"0:4.1 1:5.1",                  "0:4 5:5"},         // past a block and a loop
        {"0:4.1 12:5.1",                 "0:4 5:4* 14:5"},   // and ends
        {"0:4.1 22:5.1",                 "0:4 5:4* 23:5"},   // an else at the row
        {"0:4.1 21:5.1",                 "0:4 5:4* 22:5"},   // one that ends the arm
        {"0:4.1 32:5.1",                 "0:4 5:4* 32:5"},   // the function's end
        // Another line at the place, and that of another file
        {"0:4.1 13:5.3 14:6.9 25:6.9",   "0:4 5:4* 14:6 25:6"},
        {"0:4.1 13:5.3 14:5.9f 25:5.9f", "0:4 5:4* 14:5f 25:5f"},
        // A line without a statement has one at its first row, and any in
        // that column that aren't more of it
        {"0:4.1 3:7.1x 14:5.1",          "0:4 5:7 14:5"},
        {"0:4.1 14:5.1x 22:6.1 25:5.1x", "0:4 5:4* 14:5 23:6 25:5"},
        {"0:4.1 14:5.1x 22:5.1x 25:6.1", "0:4 5:4* 14:5 25:6"},
        {"0:4.1 14:5.1x 22:6.1 25:5.3x", "0:4 5:4* 14:5 23:6"},
        // A turn's line may be a library's, or none
        {"0:4.1 1:7.1l 14:5.1",          "0:4 14:5"},
        {"0:4.1 1:4.1e 14:5.1",          "0:4 14:5"},
        {"0:4.1 1:0.0x 14:5.1",          "0:4 5:4* 14:5"},   // the line before goes on
        // A branch alone: at its line's next row in another column,
        {"0:4.1 10:5.1",                 "0:4 5:4* 10:5!"},
        {"0:4.1 10:5.1 14:5.9x",         "0:4 5:4* 14:5"},
        {"0:4.1 10:5.1 13:0.0x 14:5.9x", "0:4 5:4* 14:5"},
        {"0:4.1 10:5.1 14:5.1x 25:5.9",  "0:4 5:4* 25:5"},
        {"0:4.1 10:5.1 14:5.9f",         "0:4 5:4* 10:5! 14:5f"},
        {"0:4.1 10:5.1 14:6.1 25:5.9",   "0:4 5:4* 10:5*! 14:6 25:5"},
        // else at the statement before, if that does more
        {"0:5.9 10:5.1 14:6.1",          "0:5 5:5* 14:6"},
        {"0:5.9x 10:5.1 14:6.1",         "5:5* 10:5! 14:6"},
        // LLVM gives an end the place of some branch before it, which is no
        // line's of what follows
        {"0:4.1 10:5.1 12:4.1 14:6.1",   "0:4 5:4* 10:5! 14:6"},
        {"0:4.1 10:5.1 12:5.1",          "0:4 5:4* 10:5!"},
        {"0:4.1 10:5.1 12:5.3",          "0:4 5:4* 14:5"},   // though one of its own may be
        {"0:4.1 10:5.9 28:5.1 31:6.1",   "0:4 5:4* 28:5! 31:6"},
        // A line's breakpoint is its first column's
        {"0:4.1 14:5.2 23:5.7 25:5.2",   "0:4 5:4* 14:5 23:5* 25:5"},
    };
    for (iz i = 0; i < countof(shapes); i++) {
        Arena b = *a;
        expect(t, concat(&b, "debug.shape, ", shapes[i].rows),
               dbshape(&b, &li, r->p->module, shapes[i].rows), shapes[i].want);
    }

    // The line before goes on in its own function alone, and not past its
    // rows' end
    u32     one    = li.funcs[0].beg;
    u32     two    = li.funcs[1].beg;
    LineRow rows[] = {{one, 3, 0, 1, LINE_STMT}, {two, 0, 0, 0, 0},
                      {two + 1, 3, 0, 1, LINE_END}, {two + 2, 0, 0, 0, 0}};
    li.rows = {rows, countof(rows), countof(rows)};
    static struct { Str name; b32 two; i32 past; b32 want; } wheres[] = {
        {"debug.where", 0, 1, 1}, {"debug.where.other", 1, 0, 0}, {"debug.where.past", 1, 2, 0},
    };
    for (iz i = 0; i < countof(wheres); i++) {
        LineRow *row = dbgwhere(&li, (iz)(wheres[i].two ? two : one) + wheres[i].past);
        expect(t, wheres[i].name, istr(a, row!=0), istr(a, wheres[i].want));
    }
    plugfree(r->p);
}

// How far below a line its function's first row may be, by its text, for
// a line of the function's head; and which lines only jump where they
// have a branch alone.
static void testdebugtexts(Test *t, Arena *a)
{
    static struct { Str text; i32 want; } heads[] = {
        {"int main(void)",             3},
        {"  fn go() -> i32",           3},
        {"static Str *find(Str s, ",   8},
        {"static int",                 3},  // a head's on two lines
        {"gnu(int a, int b)",          2},
        {"int b,",                     2},
        {"{",                          2},
        {"template<class T>",          2},
        {"return a",                   2},
        {"else if (x)",                2},
        {"",                           0},
        {"// a",                       0},
        {"/* a",                       0},
        {" * a",                       0},
        {"#endif",                     0},
        {"int f(void);",               0},
        {"}",                          0},
        {"  x = 1;  ",                 0},
    };
    for (iz i = 0; i < countof(heads); i++) {
        expect(t, concat(a, "debug.head, ", heads[i].text), istr(a, dbghead(heads[i].text)),
               istr(a, heads[i].want));
    }
    static struct { Str text; b32 want; } jumps[] = {
        {"else", 1}, {"} else {", 1}, {"for (;;) {", 1}, {"while (1)", 1}, {"loop {", 1},
        {"do {", 1}, {"double x;", 0}, {"format(x);", 0}, {"done();", 0}, {"else_();", 0},
        {"break;", 0}, {"}", 0}, {"", 0},
    };
    for (iz i = 0; i < countof(jumps); i++) {
        expect(t, concat(a, "debug.jumps, ", jumps[i].text), istr(a, dbgjumps(jumps[i].text)),
               istr(a, jumps[i].want));
    }
}

// Where a breakpoint on a line without code goes: on in the innermost
// function that holds it, whichever comes first in the module, and never
// in one that only has another's lines inlined.
static void testdebugsettle(Test *t, Arena *a)
{
    LineRow rows[] = {
        // A closure's, amid its function's lines
        {12, 10, 0, 1, LINE_STMT}, {14, 13, 0, 1, LINE_STMT},
        // Its function: line 8 is a turn's, for steps alone
        {22,  5, 0, 1, LINE_STMT}, {24,  8, 0, 1, LINE_STMT}, {26, 20, 0, 1, LINE_STMT},
        // Another, a jump back to whose line 42 is the last of it
        {32, 40, 0, 1, LINE_STMT}, {34, 44, 0, 1, LINE_STMT}, {36, 42, 0, 1, LINE_STMT},
        // One that has line 2 of a helper inlined
        {42, 60, 0, 1, LINE_STMT}, {44,  2, 0, 1, LINE_STMT}, {46, 65, 0, 1, LINE_STMT},
    };
    LineFile file    = {"/x.c", 1};
    LineFunc funcs[] = {{10, 20}, {20, 30}, {30, 40}, {40, 50}};
    LineInfo li      = {};
    li.rows  = {rows, countof(rows), countof(rows)};
    li.files = {&file, 1, 1};
    li.funcs = {funcs, countof(funcs), countof(funcs)};
    DbgPlace at[countof(rows)] = {};
    for (iz i = 0; i < countof(rows); i++) {
        at[i].at    = rows[i].at;
        at[i].line  = rows[i].line;
        at[i].call  = -1;
        at[i].flags = rows[i].line==8 ? 0 : (u32)PLACE_BREAK;
        at[i].flags = rows[i].line==42 ? (u32)PLACE_BREAK|(u32)PLACE_JUMP : at[i].flags;
    }
    static struct { i32 line; Str text; i32 want; } goes[] = {
        {13, "x;",            13},
        {11, "x;",            13},  // in the closure
        {14, "x;",            20},  // past it, in its function
        {6,  "x;",            20},
        {8,  "x;",            20},
        {38, "int f(int n)",  40},  // a head
        {36, "int f(int a,",  40},  // of more lines
        {36, "int f(int n)",  0},   // too far above for that
        {39, "x;",            0},   // no head
        {40, "x;",            40},
        {43, "x;",            44},
        {42, "for (;;) {",    44},  // it only goes back
        {42, "x;",            42},
        {41, "x;",            44},  // past that
        {30, "x;",            0},   // in none
        {3,  "x;",            0},   // the helper's, whose lines are nowhere else
        {1,  "x;",            2},   // but for one near
        {61, "x;",            65},
        {66, "x;",            0},
    };
    DwInfo          none   = {};
    Slice<DbgPlace> places = {at, countof(at), countof(at)};
    Arena           work   = carve(a, 1<<16);
    Slice<DbgScope> scopes = dbgscopes(a, work, &li, &none, places);
    for (iz i = 0; i < countof(goes); i++) {
        i32 got = dbgsettle(scopes, places, 0, goes[i].line, goes[i].text);
        expect(t, concat(a, concat(a, concat(a, "debug.goes.", istr(a, goes[i].line)), ", "),
                         goes[i].text), istr(a, got), istr(a, goes[i].want));
    }
}

// What a step does at the sites it comes to, from a frame four calls
// below the nearest of its callers with places, at depth 2.
static void testdebugmove(Test *t, Arena *a)
{
    static struct {
        Str name;
        i32 how;
        iz  depth;
        i32 func;
        i32 file;
        i32 line;
        b32 first;
        i32 want;
    } moves[] = {
        // name                 how         depth, func, file, line, first
        {"its own line",        SWASHM_STEP_OVER, 6, 7, 0, 10, 0, SWASHM_STEP_OVER},
        {"another line",        SWASHM_STEP_OVER, 6, 7, 0, 11, 0, SWASHM_STEP_NONE},
        {"another file's",      SWASHM_STEP_OVER, 6, 7, 1, 10, 0, SWASHM_STEP_NONE},
        {"no line",             SWASHM_STEP_OVER, 6, 7, 0, 0,  0, SWASHM_STEP_OVER},
        {"out, its own line",   SWASHM_STEP_OUT,  6, 7, 0, 10, 0, SWASHM_STEP_OVER},
        {"out, no line",        SWASHM_STEP_OUT,  6, 7, 0, 0,  0, SWASHM_STEP_OVER},
        {"out, another line",   SWASHM_STEP_OUT,  6, 7, 0, 11, 0, SWASHM_STEP_OUT},
        {"out, called again",   SWASHM_STEP_OUT,  6, 7, 0, 0,  1, SWASHM_STEP_OUT},
        {"over a call",         SWASHM_STEP_OVER, 7, 7, 0, 11, 0, SWASHM_STEP_OUT},
        {"into a call",         SWASHM_STEP_INTO, 7, 7, 0, 0,  1, SWASHM_STEP_INTO},
        {"into its line",       SWASHM_STEP_INTO, 7, 7, 0, 10, 0, SWASHM_STEP_NONE},
        {"called again",        SWASHM_STEP_OVER, 6, 7, 0, 0,  1, SWASHM_STEP_OUT},
        {"into it again",       SWASHM_STEP_INTO, 6, 7, 0, 10, 1, SWASHM_STEP_NONE},
        {"another in place",    SWASHM_STEP_OVER, 6, 8, 0, 11, 0, SWASHM_STEP_OUT},
        {"over one nearer",     SWASHM_STEP_OVER, 4, 7, 0, 0,  1, SWASHM_STEP_OUT},
        {"over another nearer", SWASHM_STEP_OVER, 3, 8, 0, 11, 0, SWASHM_STEP_OUT},
        {"into one nearer",     SWASHM_STEP_INTO, 4, 7, 0, 0,  1, SWASHM_STEP_INTO},
        {"into its line there", SWASHM_STEP_INTO, 4, 7, 0, 10, 0, SWASHM_STEP_NONE},
        {"the caller",          SWASHM_STEP_OVER, 2, 9, 0, 0,  0, SWASHM_STEP_NONE},
        {"out to the caller",   SWASHM_STEP_OUT,  2, 9, 0, 0,  0, SWASHM_STEP_NONE},
        {"a caller past it",    SWASHM_STEP_OUT,  1, 9, 0, 30, 0, SWASHM_STEP_NONE},
    };
    DwInfo none = {};
    for (iz i = 0; i < countof(moves); i++) {
        DbgStep  s = {};
        DbgPlace p = {};
        s.how       = moves[i].how;
        s.in.func   = 7;
        s.in.depth  = 6;
        s.in.line   = 10;
        s.in.call   = -1;
        s.out.func  = 9;
        s.out.depth = 2;
        s.out.call  = -1;
        p.at        = 1;
        p.call      = -1;
        p.file      = moves[i].file;
        p.line      = moves[i].line;
        DbgPlace *place = p.line ? &p : 0;
        dbgsited(&s, moves[i].depth, moves[i].func, moves[i].first);
        b32 more = dbgmore(&s, moves[i].depth, moves[i].func, place);
        i32 got  = dbgmove(&s, &none, moves[i].depth, moves[i].func, -1, place, more);
        expect(t, concat(a, "debug.move, ", moves[i].name), istr(a, got), istr(a, moves[i].want));
    }

    // The same from an inlined call, 2, which 1 made on line 20, itself
    // inlined in the function; 3 is one that 2 makes, 4 another of 1's, 5
    // one of the function's. The site is one of line 10 but for the last
    // digit of line
    static struct {
        Str name;
        i32 how;
        iz  depth;
        i32 func;
        i32 call;
        i32 line;
        i32 want;
        i32 then;  // and at line 11 of 2, after it
    } inlines[] = {
        {"its own line",      SWASHM_STEP_OVER, 6, 7, 2, 10, SWASHM_STEP_OVER, SWASHM_STEP_NONE},
        {"another line",      SWASHM_STEP_OVER, 6, 7, 2, 11, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"out, another line", SWASHM_STEP_OUT,  6, 7, 2, 11, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"over a call",       SWASHM_STEP_OVER, 6, 7, 3, 30, SWASHM_STEP_OVER, SWASHM_STEP_NONE},
        {"into a call",       SWASHM_STEP_INTO, 6, 7, 3, 30, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"into its line",     SWASHM_STEP_INTO, 6, 7, 3, 10, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"the caller",        SWASHM_STEP_OVER, 6, 7, 1, 20, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"out to the caller", SWASHM_STEP_OUT,  6, 7, 1, 20, SWASHM_STEP_NONE, SWASHM_STEP_OVER},
        {"a caller past it",  SWASHM_STEP_OVER, 6, 7, 0, 40, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"over the next",     SWASHM_STEP_OVER, 6, 7, 4, 50, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"into the next",     SWASHM_STEP_INTO, 6, 7, 4, 50, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"out, the next",     SWASHM_STEP_OUT,  6, 7, 4, 50, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"over one further",  SWASHM_STEP_OVER, 6, 7, 5, 50, SWASHM_STEP_OVER, SWASHM_STEP_OVER},
        {"over a real call",  SWASHM_STEP_OVER, 7, 7, 2, 11, SWASHM_STEP_OUT,  SWASHM_STEP_NONE},
        {"out, a real call",  SWASHM_STEP_OUT,  7, 7, 2, 11, SWASHM_STEP_OUT,  SWASHM_STEP_OVER},
        {"into a real call",  SWASHM_STEP_INTO, 7, 8, 9, 11, SWASHM_STEP_NONE, SWASHM_STEP_NONE},
        {"one in its place",  SWASHM_STEP_OVER, 6, 8, 9, 20, SWASHM_STEP_OUT,  SWASHM_STEP_OUT},
        {"out of all",        SWASHM_STEP_OVER, 2, 9, 8, 60, SWASHM_STEP_NONE, SWASHM_STEP_OUT},
    };
    DwCall calls[10] = {};
    static i32 ups[] = {-1, 0, 1, 2, 1, 0, -1, -1, -1, -1};
    for (i32 i = 0; i < countof(calls); i++) {
        calls[i].up = ups[i];
    }
    DwInfo d = {};
    d.calls = {calls, countof(calls), countof(calls)};
    for (iz i = 0; i < countof(inlines); i++) {
        DbgStep  s = {};
        DbgPlace p = {};
        s.how       = inlines[i].how;
        s.in.func   = s.up.func  = 7;
        s.in.depth  = s.up.depth = 6;
        s.in.line   = 10;
        s.in.call   = 2;
        s.up.line   = 20;
        s.up.call   = 1;
        s.out.func  = 9;
        s.out.depth = 2;
        s.out.call  = 8;
        p.at        = 1;
        p.line      = inlines[i].line;
        p.call      = inlines[i].call;
        dbgsited(&s, inlines[i].depth, inlines[i].func, 0);
        b32 more = dbgmore(&s, inlines[i].depth, inlines[i].func, &p);
        i32 got  = dbgmove(&s, &d, inlines[i].depth, inlines[i].func, p.call, &p, more);
        expect(t, concat(a, "debug.move.inline, ", inlines[i].name), istr(a, got),
               istr(a, inlines[i].want));
        p.at   = 2;
        p.line = 11;
        p.call = 2;
        dbgsited(&s, 6, 7, 0);
        more = dbgmore(&s, 6, 7, &p);
        got  = dbgmove(&s, &d, 6, 7, 2, &p, more);
        expect(t, concat(a, "debug.move.then, ", inlines[i].name), istr(a, got),
               istr(a, inlines[i].then));
    }

    // The places that a call amid line 10 at byte 100 comes to, one after
    // another, and whether each is more of that line: in its frame, and in
    // its caller's, amid line 20 at byte 50.
    static struct { iz depth; i32 func; i32 file; i32 line; u32 at; b32 want; } pieces[] = {
        {6, 7, 0, 10, 110, 1},
        {7, 7, 0, 10, 120, 0},  // of a call it made
        {6, 8, 0, 10, 125, 0},  // of another in its place
        {6, 7, 0, 10, 130, 1},
        {6, 7, 0, 10, 105, 0},  // back: the line again
        {6, 7, 0, 10, 110, 0},
        {2, 9, 0, 20, 60,  1},
        {2, 9, 1, 20, 65,  0},  // another file's
        {2, 9, 0, 20, 70,  0},  // past which it begins again
    };
    DbgStep s = {};
    s.how      = SWASHM_STEP_OUT;
    s.in.func  = 7;
    s.in.depth = 6;
    s.in.line  = 10;
    s.in.at    = 100;
    s.out.func  = 9;
    s.out.depth = 2;
    s.out.line  = 20;
    s.out.at    = 50;
    for (iz i = 0; i < countof(pieces); i++) {
        DbgPlace p = {};
        p.at   = pieces[i].at;
        p.file = pieces[i].file;
        p.line = pieces[i].line;
        b32 got = dbgmore(&s, pieces[i].depth, pieces[i].func, &p);
        expect(t, concat(a, "debug.more.", istr(a, i)), istr(a, got), istr(a, pieces[i].want));
    }

    // Its frame gone, another of its function in its place has its own
    // line 10
    DbgPlace p = {};
    p.at    = 110;
    p.line  = 10;
    s.in.at = 100;
    s.left  = 1;
    expect(t, "debug.more.gone", istr(a, dbgmore(&s, 6, 7, &p)), "0");
}

// Steps through each of its tools: every line that runs, in order, and
// no other.
static void testdebugsteps(Test *t, Arena *a, Str wasm)
{
    static struct { Str tool; i32 how; Str want; Str reply; } walks[] = {
        {"recurse", GO_OVER, "tool input ifrecurse torecurse digit reply done", "6"},
        {"recurse", GO_INTO, "tool input ifrecurse torecurse least recurse least recurse least one "
                             "triangle recurse add triangle recurse add triangle torecurse digit "
                             "reply done", "6"},
        {"recurse", GO_OUT,  "tool", "6"},
        {"tail",    GO_OVER, "tool input ifrecurse iftail totail digit reply done", "6"},
        {"tail",    GO_INTO, "tool input ifrecurse iftail totail empty again empty again empty "
                             "again empty sum tail totail digit reply done", "6"},
        {"loop",    GO_OVER, "tool input ifrecurse iftail ifloop toloop digit reply done", "1"},
        {"loop",    GO_INTO, "tool input ifrecurse iftail ifloop toloop zero for if elseif even "
                             "for if elseif odd else for if elseif even for if elseif odd else "
                             "for if break while less while less while less while turned toloop "
                             "digit reply done", "1"},
        {"library", GO_OVER, "tool input ifrecurse iftail ifloop iflibrary tolibrary digit reply "
                             "done", "9"},
        {"library", GO_INTO, "tool input ifrecurse iftail ifloop iflibrary tolibrary twice "
                             "twice tolibrary digit reply done", "9"},
    };
    for (iz i = 0; i < countof(walks); i++) {
        static Str hows[] = {"on", "over", "into", "out"};
        Arena  b    = *a;
        Str    name = concat(&b, concat(&b, concat(&b, "debug.step.", walks[i].tool), "."),
                             hows[walks[i].how]);
        DbRig *r    = dbrig(&b, wasm);
        dbload(r);
        dbrun(r);
        dbbreak(r, "tool");
        dbtool(r, walks[i].tool);
        dbrun(r);
        expect(t, name, dbwalk(r, walks[i].how), walks[i].want);
        expect(t, concat(&b, name, ".result"), dbresult(r), walks[i].reply);
        plugfree(r->p);
    }

    // A few of each kind, from a breakpoint on
    static struct { Str tool; Str at; Str how; Str want; } ways[] = {
        // A call in the place of its caller counts as a call
        {"tail",    "again",      "-o",       "again totail"},
        {"tail",    "again",      "-u",       "again totail"},
        {"tail",    "empty",      "-iii",     "empty again empty again"},
        // Back from a call that was the last of its line, to the next
        {"after",   "before",     "-iuo",     "before spin after afterone"},
        // Loops: a for begins once, one without a condition turns at its
        // head, and a break isn't where one ends by itself
        {"loop",    "for",        "c",        "for end"},
        {"forever", "round",      "oooooooooo", "round more enough turn more enough turn more "
                                                "enough forever toforever"},
        {"leave",   "leavefor",   "oooo",     "leavefor leaveadd leaveif leavemore leavefor"},
        {"leave",   "leavebreak", "",         "end"},
        // A line of three statements is one
        {"both",    "both",       "o",        "both bothed"},
        {"both",    "both",       "c",        "both end"},
        // Another file's line, of the same number, is another
        {"other",   "odd",        "",         "end"},
        {"other",   "toother",    "iiii",     "toother other.c:80 other.c:81 other.c:82 toother"},
    };
    for (iz i = 0; i < countof(ways); i++) {
        Arena  b    = *a;
        Str    name = concat(&b, concat(&b, concat(&b, "debug.way.", ways[i].at), ", "), ways[i].how);
        DbRig *r    = dbrig(&b, wasm);
        dbload(r);
        dbbreak(r, ways[i].at);
        dbtool(r, ways[i].tool);
        dbrun(r);
        expect(t, name, dbways(r, ways[i].how), ways[i].want);
        plugfree(r->p);
    }

    // Out of the third call down, one at a time
    Arena  b = *a;
    DbRig *r = dbrig(&b, wasm);
    dbload(r);
    dbbreak(r, "one");
    dbtool(r, "recurse");
    dbrun(r);
    expect(t, "debug.step.stack", dbstack(r),
           "triangle:one < triangle:recurse < triangle:recurse < prospero_tool:torecurse");
    expect(t, "debug.step.out", dbwalk(r, GO_OUT), "one recurse recurse torecurse");
    // At each turn that comes to a breakpoint; and none stops at an else,
    // where the arm before it ends
    dbbreak(r, "odd");
    dbbreak(r, "else");
    dbbreak(r, "break");
    dbbreak(r, "less");
    dbtool(r, "loop");
    dbrun(r);
    expect(t, "debug.step.breaks", dbwalk(r, GO_ON),
           "even odd even odd break less less less");
    // A breakpoint in what a step goes over stops it
    dbbreak(r, "twice");
    dbbreak(r, "tolibrary");
    dbtool(r, "library");
    dbrun(r);
    dbgo(r, GO_OVER);
    expect(t, "debug.step.within", dbrun(r), "breakpoint twice");
    expect(t, "debug.step.within.stack", dbstack(r),
           "twice:twice < (below) < (apply) < prospero_tool:tolibrary");
    // And a step out of that passes the library's next call, though that
    // one is nearer to where it goes
    dbgkeep(r->os, &r->d, {}, r->x);
    dbgo(r, GO_OUT);
    expect(t, "debug.step.within.out", dbrun(r), "step tolibrary");
    dbgo(r, GO_ON);
    expect(t, "debug.step.within.on", dbrun(r), "");
    // Of more frames than are kept, those are the innermost, and a step
    // knows its caller
    dbbreak(r, "one");
    dbtool(r, "deep");
    expect(t, "debug.step.deep", dbrun(r), "breakpoint one");
    PlugHalt *h = plugheld(r->p);
    expect(t, "debug.step.deep.depth", istr(&b, h->depth), "201");
    expect(t, "debug.step.deep.frames", istr(&b, h->nframes), "201");
    expect(t, "debug.step.deep.out", dbways(r, "uuc"), "one recurse recurse end");
    expect(t, "debug.step.deep.result", dbresult(r), "3");
    // A judgment's line of two statements is one as well
    dbunbreak(r);
    dbbreak(r, "verdict");
    dbjudge(r);
    dbrun(r);
    expect(t, "debug.step.verdict", dbways(r, "c"), "verdict end");
    // One that is off stops nothing
    dbunbreak(r);
    dbbreak(r, "less", 1);
    dbtool(r, "loop");
    expect(t, "debug.step.off", dbrun(r), "");
    expect(t, "debug.step.off.result", dbresult(r), "1");
    plugfree(r->p);
}

// Have a row of a line, by its column, begin a statement in another, or
// none, in a build that has yet to run. A statement has all of its code in
// that column then, up to the next.
static void dbedit(DbRig *r, Str name, i32 col, i32 to, b32 stmt)
{
    Plugin *p    = r->p;
    i32     file = linesource(&p->src, DB_SOURCE);
    b32     more = 0;
    for (iz i = 0; i < p->src.rows.len; i++) {
        LineRow *l  = &p->src.rows[i];
        b32      is = l->file==file && l->line==dbnumber(name);
        b32      it = is && l->col==(u32)col;
        more = it ? stmt : more && is && !(l->flags & LINE_STMT);
        if (it) {
            l->flags = stmt ? (u32)LINE_STMT : 0;
        }
        l->col = it || more ? (u32)to & 0xffffff : l->col;
    }
    plugplaces(p, r->x);
}

// The places where a breakpoint on a line stops, the last one's offset.
static Slice<i64> dbstops(DbRig *r, Str name)
{
    Slice<i64> all  = {};
    i32        file = linesource(&r->p->src, DB_SOURCE);
    for (iz i = 0; i < r->p->places.len; i++) {
        DbgPlace *l = &r->p->places[i];
        if (l->file==file && l->line==dbnumber(name) && l->flags&PLACE_BREAK) {
            all = push(r->a, all, (i64)l->at);
        }
    }
    return all;
}

// Line tables that this compiler doesn't write, though others may: a line
// with more statements in the column of its first, as an inlined
// function's has in each of its copies, and one that begins amid its line.
static void testdebugedits(Test *t, Arena *a, Str wasm)
{
    for (i32 how = GO_ON; how <= GO_OUT; how++) {
        // What is left of a line stops nothing as a call goes on from it
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        dbbreak(r, "both");
        dbload(r);
        dbedit(r, "both", 31, 13, 1);
        dbedit(r, "both", 24, 13, 1);
        expect(t, "debug.edits.both", istr(&b, dbstops(r, "both").len), "3");
        dbtool(r, "both");
        expect(t, "debug.edits.both.stop", dbrun(r), "breakpoint both");
        dbgo(r, how);
        static Str wants[] = {"", "step bothed", "step bothed", "step toboth"};
        expect(t, concat(&b, "debug.edits.both.", istr(&b, how)), dbrun(r), wants[how]);
        plugfree(r->p);
    }
    for (i32 how = GO_ON; how <= GO_OUT; how += GO_OUT) {
        // But as a loop comes around to it, it stops where that begins,
        // and once it is back at its condition
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        dbbreak(r, "leavefor");
        dbload(r);
        dbedit(r, "leavefor", 35, 14, 1);
        dbedit(r, "leavefor", 21, 14, 1);
        Slice<i64> stops = dbstops(r, "leavefor");
        expect(t, "debug.edits.loop", istr(&b, stops.len), "3");
        dbtool(r, "leave");
        expect(t, "debug.edits.loop.stop", dbrun(r), "breakpoint leavefor");
        for (iz i = stops.len-1; i > 0; i--) {
            dbgo(r, how);
            expect(t, "debug.edits.loop.again", dbrun(r), "breakpoint leavefor");
            expect(t, "debug.edits.loop.where", istr(&b, r->p->halt.frames[0].frame.offset),
                   istr(&b, stops[i]));
        }
        plugfree(r->p);
    }
    {
        // A step back to a caller, amid the line after its call, goes on
        // to where that line's statement begins
        Arena  b = *a;
        DbRig *r = dbrig(&b, wasm);
        dbbreak(r, "before");
        dbload(r);
        dbedit(r, "after", 9, 9, 0);
        dbedit(r, "after", 11, 11, 1);
        dbtool(r, "after");
        expect(t, "debug.edits.back.stop", dbrun(r), "breakpoint before");
        dbgo(r, GO_INTO);
        dbrun(r);
        dbgo(r, GO_OUT);
        expect(t, "debug.edits.back", dbrun(r), "step after");
        expect(t, "debug.edits.back.at",
               dbgplaceat(r->p->places, r->p->frames[0].frame.offset) ? Str("a statement") : Str("amid one"),
               "a statement");
        plugfree(r->p);
    }
}

// A breakpoint is where its line is after an edit, by its text, if the
// file is here to read: as a build loads, which waits for that, though
// not for long.
static void testdebugfollow(Test *t, Arena *a)
{
    static struct { Str file; i32 line; Str text; i32 want; } moves[] = {
        {"a\nb\nc\n",             2, "b", 2},
        {"new\na\n  b\nc\n",       2, "b", 3},
        {"b\na\nx\nb\nc",         3, "b", 4},
        {"b\nx\nb\n",             2, "b", 1},   // as near on either side: the first
        {"a\nb",                  9, "b", 2},
        {"a\nc\n",                2, "b", 0},
        {"a\n\nc\n",              2, "",  0},
        {"",                      1, "b", 0},
        {"a\r\nb\r\n",            1, "b", 2},
        {"bb\nab\n b\t\n",        1, "b", 3},
        {"b\na\na\na\nx\na\nb\n", 5, "b", 7},   // nearer than the one before
        // In windows-1252, which Files decodes, or not quite UTF-8
        {"new\r\nn++; // Z\xe4hl\r\n",        1, "n++; // Z\xc3\xa4hl", 2},
        {"new\nn++; // \xe4\xf6\n",            1, "n++; // \xc3\xa4\xc3\xb6", 2},
        {"\xc3\xa4\n\xe4 \xff\n",             1, "\xc3\xa4 \xef\xbf\xbd", 2},
        {"\xe4\n\xc3\xb6\n\xc3\xa4\n",        1, "\xc3\xa4", 3},  // the same first
        {"n++; // Zahl\nn++; // Z\xe4h\n",     1, "n++; // Z\xc3\xa4hl", 0},
        {"n++; // Z\xe4hler\n",                1, "n++; // Z\xc3\xa4hl", 0},
        {"a\ncase '\xc3\xa8': n++;\n",          1, "case '\xc3\xa9': n++;", 0},  // UTF-8
    };
    for (iz i = 0; i < countof(moves); i++) {
        i32 got = dbgfollow(moves[i].file, moves[i].line, moves[i].text);
        expect(t, concat(a, "debug.follow.", istr(a, i)), istr(a, got), istr(a, moves[i].want));
    }

    // A long line by its beginning, all that a breakpoint keeps
    Str big = {};
    for (i32 i = 0; i < DBG_TEXT/4; i++) {
        big = concat(a, big, i==DBG_TEXT/8 ? Str("a  b") : Str("ab c"));
    }
    Str lines = concat(a, concat(a, concat(a, "x\n  ", big), " d\n"), "y\n");
    Str kept  = dbgtext(concat(a, concat(a, "  ", big), " d"));
    expect(t, "debug.follow.kept", kept, big);
    expect(t, "debug.follow.long", istr(a, dbgfollow(lines, 9, kept)), "2");
    expect(t, "debug.follow.cut", dbgtext(concat(a, concat(a, takehead(big, DBG_TEXT-2), "  "), "z")),
           takehead(big, DBG_TEXT-2));
    Str most = concat(a, takehead(big, DBG_TEXT-2), "z");  // and half a character
    expect(t, "debug.follow.whole", dbgtext(concat(a, most, "\xc3\xa9")), most);

    Str ansi = concat(a, concat(a, "x\n\xe4", big), "\n");
    kept = dbgtext(concat(a, "\xc3\xa4", big));
    expect(t, "debug.follow.ansi", istr(a, dbgfollow(ansi, 9, kept)), "2");
    Str gap = {};
    for (i32 i = 0; i < DBG_TEXT/8; i++) {
        gap = concat(a, gap, " ");
    }
    Str head = takehead(big, DBG_TEXT-10);  // cut in the space, which goes too
    ansi = concat(a, concat(a, concat(a, "x\n\xe4", head), gap), "\\\n");
    kept = dbgtext(concat(a, concat(a, concat(a, "\xc3\xa4", head), gap), "\\"));
    expect(t, "debug.follow.gap", istr(a, dbgfollow(ansi, 9, kept)), "2");
}
