// values_test: what variables show, by the rules for their types
//
//   $ values_test GUESTS           compare with values/*.txt
//   $ values_test GUESTS write     have those be what it shows now
//   $ values_test GUESTS damage ROUNDS SEED
//   $ values_test GUESTS checks NAME
//
// types.cpp has libc++'s types and mine.cpp those of an arena-based program.
// Each stops in stop() now and then, and a text says what to look at in the
// function that called it, with what that shows:
//
//   == N           go on to its Nth stop, and list the variables
//   == N PATH...   list these alone, each of them open
//   > EXPR         what an expression comes to
//   @ PATH         the paths of what is in something
//
// Any other line is what the one before it is to show, with 0x* for an
// address. A libc++ whose members have other names shows here.
//
// Then types.cpp again, optimized: a variable is to be what it is at -O0, or
// to say that it isn't there. And those that keep their expressions with what
// clang has each of them come to (checked.h), to compare with.
//
// With damage, some of memory, of the rules or of an expression is changed at
// each of those stops, in as many rounds, and most of what shows is opened. A
// row's path is to give what the row has.
//
// This is free and unencumbered software released into the public domain.
#include "engine.cpp"
#include "tests/testos.cpp"
#include "tests/checks.cpp"

#undef  assert  // base.cpp's is a promise to the compiler in a release build
#define assert(c)   while (!(c)) __builtin_trap()

static Str libcxx =
#include "libcxx.views"
;

struct Con {
    Run  run;
    Dbg  dbg;
    Event *changed;
    i32  stop;    // which it is at, 0 for none
};

static char const *guests;
static Region     *mem[4];


// The guest

static void onchange(void *ctx)
{
    os_signal(((Con *)ctx)->changed);
}

// Load a guest that stops as stop() is called, and call its export run, or
// if it has none, begin it.
static b32 load(Con *c, char const *name)
{
    static char path[1<<12];
    snprintf(path, sizeof(path), "%s/%s.wasm", guests, name);
    GuestOpen o = guestopen(guestfile(toswashm(strof(path))));
    if (!o.guest) {
        printf("    cannot load %s\n", path);
        return 0;
    }
    *c = {};
    c->changed = newevent();
    runload(&c->run, o.guest, &c->dbg);
    c->run.onchange = onchange;
    c->run.ctx      = c;
    swashm_Str  args[] = {swashm_str("guest.wasm")};
    GuestConfig conf   = runconfig(&c->run);
    conf.args  = args;
    conf.nargs = 1;
    guestconfig(o.guest, &conf);

    DbgPoint         p = {};
    swashm_Module   *m = c->dbg.module;
    swashm_DebugInfo n = swashm_debuginfo(m);
    for (i32 i = n.nfuncimports; i < n.nfuncs; i++) {
        swashm_DebugFunc f = swashm_debugfunc(m, i);
        Str s = fromswashm(f.name);
        p.at = startswith(s, "stop(") || s=="stop" ? f.start : p.at;
    }
    p.id = 1;
    runpoints(&c->run, {&p, 1, 1});
    swashm_Val arg = {};
    arg.type   = SWASHM_I32;
    arg.as.i32 = 5;
    iz run = swashm_exportindex(m, swashm_str("run"));
    return runcall(&c->run, run<0 ? guestentry(o.guest) : run, &arg, run>=0);
}

static b32 next(Con *c)  // go on to its next stop, 0 if there is none
{
    if (c->stop) {
        rungo(&c->run, GO_ON);
    }
    for (;;) {
        GuestStatus s = runlook(&c->run);
        if (s.state != GUEST_RUNNING) {
            c->stop = s.state==GUEST_STOPPED ? c->stop+1 : 0;
            return c->stop != 0;
        }
        waitfor(c->changed, 1000);
    }
}

// What there is in the function that called stop().
static DwView look(Con *c, ViewRules *rules)
{
    static Arena a;
    a = newarena(mem[0]);
    Slice<DbgFrame> f = dbgframes(&c->dbg, &a);
    assert(f.len > 1);
    c->dbg.rules = rules;
    return frameview(&c->dbg, &a, newarena(mem[1]), &f[1]);
}


// Texts

// What follows an address that s begins with, or null if it doesn't, or if
// that is but a small number, as a function's is.
static Str addressed(Str s)
{
    iz n = 2;
    for (; n<s.len && (digit(s[n]) || (s[n]>='a' && s[n]<='f')); n++) {}
    return startswith(s, "0x") && n>5 ? cuthead(s, n) : Str{};
}

static void printmasked(Buf *b, Str s)
{
    while (s.len) {
        Str past = addressed(s);
        print(b, past.data ? Str("0x*") : takehead(s, 1));
        s = past.data ? past : cuthead(s, 1);
    }
}

static void printrows(Buf *b, Slice<DwRow> r)
{
    for (iz i = 0; i < r.len; i++) {
        for (i32 k = 0; k < 2*r[i].depth; k++) {
            putbyte(b, ' ');
        }
        print(b, r[i].open ? Str("- ") : r[i].kids ? Str("+ ") : Str("  "));
        if (r[i].more) {
            print(b, "...\n");
            continue;
        }
        print(b, r[i].name);
        if (r[i].name == "[raw]") {  // its value has much that a build changes
            print(b, "\n");
            continue;
        }
        print(b, " = ");
        if (r[i].why.len) {
            print(b, "<");
            print(b, r[i].why);
            print(b, ">");
        } else {
            printmasked(b, r[i].value);
        }
        print(b, "   : ");
        print(b, r[i].type);
        print(b, "\n");
    }
}

// The same text with what it shows now.
static Str answered(Con *c, Arena *perm, Str text, ViewRules *rules)
{
    Buf b(perm, 1<<20);
    while (text.len) {
        Cut l  = cut(text, '\n');
        text   = l.tail;
        b32 at = startswith(l.head, "== ");
        if (!at && !startswith(l.head, "> ") && !startswith(l.head, "@ ") &&
                !startswith(l.head, "#") && l.head.len) {
            continue;  // it's made anew
        }
        print(&b, l.head);
        print(&b, "\n");
        if (!l.head.len || l.head[0]=='#') {
            continue;
        }
        Cut words = cut(cuthead(l.head, at ? 3 : 2), ' ');
        for (Int n = parseint(words.head); at && c->stop<n.val && next(c);) {}
        if (!c->stop) {
            print(&b, "it has ended\n");
            continue;
        }
        Arena         a    = newarena(mem[2]);
        Arena         s    = newarena(mem[3]);
        DwView        v    = look(c, rules);
        Slice<DwOpen> open = {};
        if (l.head[0] == '@') {
            open = push(&a, open, DwOpen{cuthead(l.head, 2), 20});
            Slice<DwRow> r = dwlistpath(&v, &a, s, cuthead(l.head, 2), open);
            for (iz i = 1; i < r.len; i++) {
                print(&b, "  ");
                print(&b, r[i].path);
                print(&b, " = ");
                printmasked(&b, r[i].name=="[raw]" ? Str("...") : r[i].why.len ? r[i].why : r[i].value);
                if (!r[i].path.data) {
                    print(&b, "\n");
                    continue;
                }
                Arena        t  = a;
                Slice<DwRow> is = dwlistpath(&v, &t, s, r[i].path, {});
                b32 same = is[0].value==r[i].value && is[0].why==r[i].why && is[0].type==r[i].type;
                print(&b, same ? Str("\n") : Str("   which its path doesn't give\n"));
            }
            continue;
        } else if (!at) {
            printrows(&b, dwlistpath(&v, &a, s, cuthead(l.head, 2), open));
            continue;
        } else if (!words.tail.len) {
            printrows(&b, dwlistvars(&v, &a, s, open));
            continue;
        }
        for (Str rest = words.tail; rest.len;) {
            Cut w = cut(rest, ' ');
            rest  = w.tail;
            open  = push(&a, open, DwOpen{w.head, 20});
        }
        for (iz i = 0; i < open.len; i++) {
            b32 within = 0;  // one that is listed
            for (iz k = 0; k<i && !within; k++) {
                within = startswith(open[i].path, open[k].path);
            }
            if (!within) {
                v.d->work = DW_LOOK;
                printrows(&b, dwlistpath(&v, &a, s, open[i].path, open));
            }
        }
    }
    return finish(&b);
}

static i32 differences(char const *name, Str is, Str want)  // it prints the first
{
    i32 r = 0;
    for (i32 line = 1; is.len || want.len; line++) {
        Cut a = cut(is, '\n');
        Cut b = cut(want, '\n');
        is    = a.tail;
        want  = b.tail;
        if (a.head!=b.head && r++<10) {
            printf("    %s:%d\n      is: %.*s\n    want: %.*s\n", name, line,
                   (int)a.head.len, (char *)a.head.data, (int)b.head.len, (char *)b.head.data);
        }
    }
    return r;
}

static ViewRules *rulesof(Arena *a, char const *file)  // the file's, then libc++'s
{
    ViewErr    e = {};
    ViewRules *r = file ? viewparse(a, 0, testfile(TESTS, file), &e, 1) : 0;
    r = e.why.len ? r : viewparse(a, r, libcxx, &e, 0);
    if (e.why.len) {
        printf("    line %d: %.*s\n", e.line, (int)e.why.len, (char *)e.why.data);
    }
    check(!e.why.len);
    return r;
}


struct Text {
    char const *guest;
    char const *text;
    char const *rules;   // or null
};

static Text texts[] = {
    {"types-O0", "values/types.txt", 0},
    {"mine32",   "values/mine.txt",  "../example.views"},
    {"mine64",   "values/mine.txt",  "../example.views"},
    {"odd32",    "values/odd.txt",   "values/odd.views"},
    {"odd64",    "values/odd.txt",   "values/odd.views"},
    {"args32",   "values/args.txt",  "values/args.views"},
    {"args64",   "values/args.txt",  "values/args.views"},
    {"names32",  "values/names.txt", 0},
    {"names64",  "values/names.txt", 0},
    {"gone",     "values/gone.txt",  0},
};

static Str textnow(Arena *a, Text *t)
{
    static Con c;
    ViewRules *rules = rulesof(a, t->rules);
    Str        r     = {};
    if (load(&c, t->guest) && next(&c)) {
        r = answered(&c, a, testfile(TESTS, t->text), rules);
    }
    check(r.len);
    runclose(&c.run);
    return r;
}


// Optimized code

struct Value {
    Str text;
    b32 part;       // some of it isn't there
};

// Whether some of a variable isn't there, as its rows say, some levels down.
static b32 inpart(DwView *v, Arena a, Str path)
{
    Slice<DwOpen> open = {};
    b32           r    = 0;
    for (i32 deep = 0; deep<4 && !r; deep++) {
        Slice<DwRow> rows = dwlistpath(v, &a, newarena(mem[3]), path, open);
        for (iz i = 0; i < rows.len; i++) {
            r   |= find(rows[i].value, "optimized away")>=0 || find(rows[i].why, "optimized away")>=0;
            open = rows[i].kids && !rows[i].open ? push(&a, open, DwOpen{rows[i].path, 8}) : open;
        }
    }
    return r;
}

// Each variable's value, the outermost of a name.
static Map<Value> *valuesnow(Con *c, Arena *perm, ViewRules *rules)
{
    Map<Value>   *r    = 0;
    Arena         a    = newarena(mem[2]);
    DwView        v    = look(c, rules);
    Slice<DwRow>  rows = dwlistvars(&v, &a, newarena(mem[3]), {});
    for (iz i = 0; i < rows.len; i++) {
        if (!rows[i].path.data || upsert(&r, rows[i].name, (Arena *)0)) {
            continue;
        }
        Str name = clone(perm, rows[i].name);
        Buf b(perm, 64);
        print(&b, rows[i].why.len ? Str("<") : Str{});
        printmasked(&b, rows[i].why.len ? rows[i].why : rows[i].value);
        Str text = finish(&b);
        *upsert(&r, name, perm) = {text, inpart(&v, a, rows[i].path)};
    }
    return r;
}

struct Score {
    i32 same;
    i32 part;   // some of it isn't there,
    i32 count;  //   but how many it has
    i32 none;
    i32 wrong;
};

static void compare(Arena *a, Score *r, i32 stop, Map<Value> *was, Map<Value> *is)
{
    static Str const known = "vbig";  // clang 23 says that its pointer is 0
    if (!was) {
        return;
    }
    Value *v = upsert(&is, was->key, (Arena *)0);
    if (!v || startswith(v->text, "<")) {
        r->none++;
    } else if (v->text == was->val.text) {
        r->same++;
    } else if (v->part && startswith(v->text, "[") && startswith(was->val.text, "[") &&
               cut(v->text, ' ').head!=cut(was->val.text, ' ').head) {
        r->wrong++;
        printf("    %d: %s has %s\n", stop, cstr(a, was->key), cstr(a, v->text));
    } else if (v->part) {
        r->part++;
        r->count += startswith(v->text, "[");
    } else if (was->key != known) {
        r->wrong++;
        printf("    %d: %s = %s\n      not %s\n", stop, cstr(a, was->key), cstr(a, v->text),
               cstr(a, was->val.text));
    }
    for (i32 i = 0; i < 4; i++) {
        compare(a, r, stop, was->child[i], is);
    }
}

static void testoptimized(Arena a, char const *guest, i32 same, i32 count)
{
    static Con plain;
    static Con c;
    ViewRules *rules = rulesof(&a, 0);
    Score      r     = {};
    check(load(&plain, "types-O0") && load(&c, guest));
    for (i32 stop = 1; next(&plain); stop++) {
        check(next(&c));
        Map<Value> *was = valuesnow(&plain, &a, rules);
        compare(&a, &r, stop, was, valuesnow(&c, &a, rules));
    }
    printf("    %d are the same, %d in part (%d: how many), %d not there, %d wrong\n", r.same,
           r.part, r.count, r.none, r.wrong);
    check(r.same>=same && r.count>=count && !r.wrong);
    runclose(&plain.run);
    runclose(&c.run);
}

// Damage

struct Damage {
    u64 rng;
    i64 rows;
    i64 paths;
    i64 wrong;    // paths that gave something else
    i64 fine;     // damaged expressions that came to something,
    i64 taken;    // and rules that could be read
    i64 work;     // the most that a listing took of DW_LOOK
    f64 ms;       // and its time
};

static u32 wordat(Str m, iz at)
{
    u32 r = 0;
    copybytes(&r, m.data+at, 4);
    return r;
}

// Change some words of memory from lo to hi, most of them such as are used.
static void damagemem(u64 *rng, Str m, i32 lo, i32 hi)
{
    for (i32 n = 1 + rnd(rng, 40); n; n--) {
        i32 at = lo + rnd(rng, hi-lo-8);
        i32 to = lo + rnd(rng, hi-lo-8);
        at = rnd(rng, 4) ? at & -4 : at;
        for (; at<hi-8 && !wordat(m, at); at += 4) {}
        u32 v = wordat(m, at);
        switch (rnd(rng, 10)) {
        case 0:  v  = 0;                                break;
        case 1:  v  = (u32)rnd(rng, 100);               break;
        case 2:  v  = (u32)-1;                          break;
        case 3:  v  = (u32)*rng;                        break;
        case 4:  v  = (u32)(m.len - rnd(rng, 64));      break;
        case 5:  v  = 0x80000000 - (u32)rnd(rng, 2);    break;
        case 6:  v += (u32)rnd(rng, 9) - 4;             break;
        case 7:  v  = wordat(m, to);                    break;
        default: v  = (u32)to & ~3u;                    break;
        }
        copybytes(m.data+at, &v, 4);
    }
}

// A text with some of it left out, and with some put in that means something.
static Str damagetext(u64 *rng, Arena *a, Str s, i32 n)
{
    static Str const bits[] = {
        "*", "&", "(", ")", "[", "]", "->", ".", "#", ",x", ",!", ",5", "$0", "$i", "$#", "$1<0>",
        "this", "sizeof(", "typeof(", "funcof(", "classof(", "<0>", " *)", "::", "?", ":", "+", "-",
        "/", "%", "0", "999999999999", "\"", "'", "{", "}", "=>", " where ", "if ", ": ", "let ",
        "\n", "\n    ", "say ", "list[", "tree ", "trie ", "each[", "show ", "nth[3] ", "bases ",
        "text[", "name ", "_", "1.5", "int", "char", "<<", "&&", ".size()", "(iptr)",
    };
    for (; n; n--) {
        iz  at   = rnd(rng, (i32)s.len+1);
        Str head = clone(a, takehead(s, at));
        Str tail = cuthead(s, at);
        Str in   = bits[rnd(rng, countof(bits))];
        u8  byte = (u8)rnd(rng, 256);
        switch (rnd(rng, 4)) {
        case 0:
            tail = cuthead(tail, tail.len<3 ? tail.len : 1+rnd(rng, 3));
            in   = {};
            break;
        case 1:
            in = {&byte, 1};
        }
        s = concat(a, concat(a, head, in), tail);
    }
    return s;
}

static void looked(Damage *d, DwView *v, f64 since)
{
    i64 work = DW_LOOK - v->d->work;
    f64 ms   = msnow() - since;
    d->work = work>d->work ? work : d->work;
    d->ms   = ms>d->ms ? ms : d->ms;
}

// List it with most of it open, some levels down, then each row by its path.
// At times there is little memory for that, and then less may show.
static void damaged(Damage *d, DwView *v, Arena a, Arena scratch, b32 globals)
{
    Slice<DwOpen> open   = {};
    Slice<DwRow>  rows   = {};
    b32           little = !rnd(&d->rng, 4);
    if (little) {
        scratch = carve(&scratch, (64<<10) + rnd(&d->rng, 1<<19));
    }
    for (i32 level = 0; level < 5; level++) {
        f64 since = msnow();
        v->d->work = DW_LOOK;
        rows = globals ? dwlistglobals(v, &a, scratch, open) : dwlistvars(v, &a, scratch, open);
        looked(d, v, since);
        iz had = open.len;
        for (iz i = 0; i<rows.len && open.len<had+60; i++) {
            if (rows[i].kids && !rows[i].open && rnd(&d->rng, 3)) {
                open = push(&a, open, DwOpen{rows[i].path, 1+rnd(&d->rng, 60)});
            }
        }
        if (open.len == had) {
            break;
        }
    }
    d->rows += rows.len;
    for (iz i = 0; i < rows.len; i++) {
        DwRow *r = &rows[i];
        assert(r->depth>=0 && (!i || r->depth<=r[-1].depth || r[-1].open));
        if (!r->path.data || r->more || !rnd(&d->rng, 4)) {
            continue;
        }
        Arena t     = a;
        f64   since = msnow();
        v->d->work = DW_LOOK;
        Slice<DwRow> is = dwlistpath(v, &t, scratch, r->path, {});
        looked(d, v, since);
        d->paths++;
        b32 same  = is.len && is[0].value==r->value && is[0].why==r->why && is[0].type==r->type;
        b32 spent = little || (is.len && (is[0].why==dwspent || r->why==dwspent));
        if (!same && !spent && d->wrong++<10) {
            printf("    %s = %s%s : %s\n", cstr(&t, r->path), cstr(&t, r->value),
                   cstr(&t, r->why), cstr(&t, r->type));
            DwRow none = {};
            r = is.len ? &is[0] : &none;
            printf("      but its path gives %s%s : %s\n", cstr(&t, r->value), cstr(&t, r->why),
                   cstr(&t, r->type));
        }
    }
}

// The expressions that a text has for a stop.
static Slice<Str> texted(Arena *a, Str text, i32 stop)
{
    Slice<Str> r  = {};
    i32        at = 0;
    while (text.len) {
        Cut l = cut(text, '\n');
        text  = l.tail;
        if (startswith(l.head, "== ")) {
            at = (i32)parseint(cut(cuthead(l.head, 3), ' ').head).val;
        } else if (at==stop && startswith(l.head, "> ")) {
            r = push(a, r, cuthead(l.head, 2));
        }
    }
    return r;
}

static void damagestop(Damage *d, Con *c, Text *t, ViewRules *rules, i32 rounds, Arena a)
{
    Str        text  = t->rules ? testfile(TESTS, t->rules) : libcxx;
    Slice<Str> exprs = texted(&a, testfile(TESTS, t->text), c->stop);
    DwView     v     = look(c, rules);
    Str        was   = v.mem;
    Str        mine  = clone(&a, was);
    i32        lo    = 1024;
    i32        hi    = (i32)was.len;
    for (; hi>lo+64 && !wordat(was, hi-4); hi -= 4) {}
    for (i32 i = 0; i < rounds; i++) {
        Arena b = a;
        copybytes(mine.data+lo, was.data+lo, hi-lo);
        if (i) {
            damagemem(&d->rng, mine, lo, hi);
        }
        v = look(c, rules);
        v.mem = mine;
        v.hex = rnd(&d->rng, 8) == 0;
        damaged(d, &v, newarena(mem[2]), newarena(mem[3]), rnd(&d->rng, 4)==0);

        ViewErr    e     = {};
        Str        some  = damagetext(&d->rng, &b, text, 1+rnd(&d->rng, 5));
        ViewRules *other = viewparse(&b, 0, some, &e, 1);
        assert(!e.why.len == !e.line);
        d->taken += !e.why.len;
        v = look(c, e.why.len ? rules : other);
        v.mem = rnd(&d->rng, 4) ? was : mine;
        for (i32 k = 0; k < 20; k++) {
            Arena         p     = newarena(mem[2]);
            Str           expr  = exprs.len ? exprs[rnd(&d->rng, (i32)exprs.len)] : Str("*this");
            Str           path  = damagetext(&d->rng, &p, expr, rnd(&d->rng, 5));
            Slice<DwOpen> open  = push(&p, Slice<DwOpen>{}, DwOpen{path, 20});
            f64           since = msnow();
            v.d->work = DW_LOOK;
            Slice<DwRow>  r     = dwlistpath(&v, &p, newarena(mem[3]), path, open);
            looked(d, &v, since);
            d->fine += r.len && !r[0].why.len;
        }
        if (!e.why.len) {
            damaged(d, &v, newarena(mem[2]), newarena(mem[3]), 0);
        }
        assert(!v.deep);
    }
}

static void testdamage(Arena a, i32 rounds, u64 seed)
{
    for (iz i = 0; i < countof(texts); i++) {
        static Con c;
        Arena      b     = a;
        Damage     d     = {};
        Text      *t     = &texts[i];
        ViewRules *rules = rulesof(&b, t->rules);
        d.rng = seed;
        printf("%s\n", t->guest);
        check(load(&c, t->guest));
        for (; next(&c);) {
            damagestop(&d, &c, t, rules, rounds, b);
        }
        printf("    %lld rows, %lld paths, %lld of them wrong\n", (long long)d.rows,
               (long long)d.paths, (long long)d.wrong);
        printf("    %lld expressions that came to something, %lld rules that could be read\n",
               (long long)d.fine, (long long)d.taken);
        printf("    %.1f%% of what a listing may look through, in %.1f ms, at most\n",
               1e2*(f64)d.work/(f64)DW_LOOK, d.ms);
        check(!d.wrong && d.paths && d.fine);
        runclose(&c.run);
    }
}

// Expressions by the compiler

static u64 wordof(Str m, u64 at, i32 size)
{
    u64 r = 0;
    assert(at<=(u64)m.len && (u64)size<=(u64)m.len-at);
    copybytes(&r, m.data+(iz)at, size);
    return r;
}

static void testchecks(Arena perm, char const *guest)
{
    static Con c;
    ViewRules *rules = rulesof(&perm, 0);
    i32        n     = 0;
    i32        wrong = 0;
    i32        total = 0;
    Damage     paths = {};
    check(load(&c, guest));
    while (next(&c)) {
        Arena  a    = newarena(mem[2]);
        DwView v    = look(&c, rules);
        i32    asz  = v.d->units[0].asz;
        DwObj  all  = dwfind(&v, &a, "&checks[0]");
        DwObj  many = dwfind(&v, &a, "nchecks");
        Str    why  = {};
        u64    at   = dwbits(&v, &all, &why);
        u64    end  = at + 32*dwbits(&v, &many, &why);
        assert(!why.len);
        total = (i32)(end - at)/32;
        for (; at < end; at += 32) {  // a Check of checked.h
            if (wordof(v.mem, at+28, 4) != (u64)c.stop) {
                continue;
            }
            Arena b    = a;
            Str   m    = cuthead(v.mem, (iz)wordof(v.mem, at, asz));
            Str   text = takehead(m, (iz)viewlength(takehead(m, m.len<200 ? m.len : 200), 1));
            v.d->work = DW_LOOK;
            DwObj o   = dwfind(&v, &b, text);
            DwNum is  = dwoperand(&v, &b, &o, &why);
            DwNum to  = {};
            f64   f   = (f64)is.f;
            u64   u   = (u64)is.u;
            to.u    = wordof(v.mem, at+8, 8);
            to.kind = (i32)wordof(v.mem, at+16, 4);
            to.size = (i32)wordof(v.mem, at+20, 4);
            to.rank = (i32)wordof(v.mem, at+24, 4);
            is.size = is.kind==NUM_POINTER ? asz : is.size;
            u       = is.kind==NUM_POINTER ? dwmask(u, asz) : u;
            if (is.kind == NUM_FLOAT) {
                copybytes(&u, &f, 8);
                u = f!=f ? (u64)to.u : u;  // any NaN
            }
            b32 same = !why.len && is.kind==to.kind && is.size==to.size && is.rank==to.rank && u==to.u;
            n++;
            if (!same && wrong++<40) {
                static char const *const kinds[] = {"none", "signed", "unsigned", "fraction", "pointer"};
                printf("    %d: %s\n", c.stop, cstr(&b, text));
                printf("      is %s %d rank %d %llx %s\n", kinds[is.kind], is.size, is.rank,
                       (unsigned long long)u, cstr(&b, why));
                printf("    want %s %d rank %d %llx\n", kinds[to.kind], to.size, to.rank,
                       (unsigned long long)to.u);
            }
        }
        for (i32 i = 0; i < 4; i++) {  // no damage: another choice of what is open
            damaged(&paths, &v, newarena(mem[2]), newarena(mem[3]), i&1);
        }
    }
    printf("    %d expressions, %d of them wrong\n", n, wrong);
    printf("    %lld paths, %lld of them wrong\n", (long long)paths.paths, (long long)paths.wrong);
    check(n && n==total && !wrong && paths.paths && !paths.wrong);
    runclose(&c.run);
}


// Rules that can't be read: what is said of the first mistake, and where it
// is. Those of before stay.
static void testmistakes(Arena perm)
{
    static struct { Str text; i32 line; Str why; } const all[] = {
        {"A show b\n",                            0, {}},
        {"\n# A\nA<int, (1 > 2)>\n\tshow b",     0, {}},
        {"A show b\nB\n    if x show y\n",       3, "a condition is to be: if this: that"},
        {"A if : show y\n",                      1, "a condition is to be: if this: that"},
        {"A if x: \n",                           1, "a condition is to be: if this: that"},
        {"# A\n\nA\n    frob x\n",               4, "there is no such kind of view"},
        {"A\n    shown x\n",                     2, "there is no such kind of view"},
        {"A show[3] x\n",                        1, "it has no use for a count"},
        {"A text[] x\n",                         1, "there is no count in its []"},
        {"A each $i\n",                          1, "it needs a count, as in each[n]"},
        {"A bits x\n",                           1, "it needs a count, as in each[n]"},
        {"A say\n",                              1, "it needs a text"},
        {"A name \n",                            1, "it needs a text"},
        {"A let x\n",                            1, "it is to be: let name = value"},
        {"A let = x\n",                          1, "it is to be: let name = value"},
        {"A show\n",                             1, "it lacks some of what it takes"},
        {"A tree root, left\n",                  1, "it lacks some of what it takes"},
        {"A list head, next\n",                  1, "it lacks what to show of each"},
        {"A list head, next, where x\n",         1, "it lacks what to show of each"},
        {"A list head, next, x => where y\n",    0, {}},
        {"    show x\n",                         1, "it is for no type"},
        {"ns:: show x\n",                        1, "it is no type's name"},
    };
    ViewErr    e   = {};
    ViewRules *old = viewparse(&perm, 0, "Old show x\n", &e, 1);
    for (i32 i = 0; i < countof(all); i++) {
        Arena      a  = perm;
        ViewErr    is = {};
        ViewRules *r  = viewparse(&a, old, all[i].text, &is, 1);
        b32        ok = is.why==all[i].why && is.line==all[i].line &&
                        (r==old)==(is.why.len>0) && old->rules.len==1;
        if (!ok) {
            printf("    mistake %d: line %d: %.*s\n", i, is.line, (int)is.why.len, (char *)is.why.data);
        }
        check(ok);
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return 2;
    }
    guests = argv[1];
    for (iz i = 0; i < countof(mem); i++) {
        mem[i] = os_reserve((iz)1<<28);
    }
    Arena perm   = newarena(os_reserve((iz)1<<30));
    b32   write  = argc>2 && strof(argv[2])=="write";
    b32   damage = argc>2 && strof(argv[2])=="damage";
    if (damage && argc<5) {
        return 2;
    } else if (argc>3 && strof(argv[2])=="checks") {  // of a guest that is made for it
        printf("%s\n", argv[3]);
        testchecks(perm, argv[3]);
        return !!failed;
    } else if (damage) {
        i64 rounds = parseint(strof(argv[3])).val;
        testdamage(perm, (i32)rounds, (u64)parseint(strof(argv[4])).val);
    }
    for (iz i = 0; i<countof(texts) && !damage; i++) {
        Arena a = perm;
        Text *t = &texts[i];
        printf("%s\n", t->guest);
        Str now = textnow(&a, t);
        if (write) {
            FILE *f = fopen(cstr(&a, concat(&a, concat(&a, TESTS, "/"), strof(t->text))), "wb");
            check(f && fwrite(now.data, 1, (uz)now.len, f)==(uz)now.len && !fclose(f));
        } else {
            check(!differences(t->text, now, testfile(TESTS, t->text)));
        }
    }
    if (!write && !damage) {
        printf("mistakes\n");
        testmistakes(perm);
        printf("types-Og\n");
        testoptimized(perm, "types-Og", 150, 4);
        printf("types-O2\n");
        testoptimized(perm, "types-O2", 90, 12);
        static char const *const exprs[] = {
            "exprs-c32", "exprs-c64", "exprs-cpp32", "exprs-cpp64", "names32", "names64",
            "wide-c32", "wide-c64", "wide-cpp32", "wide-cpp64", "holds",
        };
        for (i32 i = 0; i < countof(exprs); i++) {
            printf("%s\n", exprs[i]);
            testchecks(perm, exprs[i]);
        }
    }
    printf("%d ok, %d failed\n", passed, failed);
    return !!failed;
}
