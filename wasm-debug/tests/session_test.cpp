// session_test.cpp: the window's work without a window
//
//   $ session_test GUESTS SCRATCH [TEST]...
//
// SCRATCH is a folder that this may write to: the settings go there, and
// programs that are built anew as it runs. Both are absolute.
//
// This is free and unencumbered software released into the public domain.
#include "engine.cpp"
#include "tests/testos.cpp"
#include "tests/harness.cpp"
#include <sys/stat.h>
#if _WIN32
#  include <direct.h>
#  define mkdir(path, mode) _mkdir(path)
#  define rmdir _rmdir
#else
#  include <unistd.h>
#endif

struct Os {
    Event changed;
    Str   folder;
};

#include "platform.cpp"
#include "highlight.cpp"
#include "functions.cpp"
#include "module.cpp"
#include "console.cpp"
#include "command.cpp"
#include "session.cpp"

static char const *guests;
static char const *scratch;
static Os          os_;


// The platform, by C's library

static Stamp os_stamp(Os *, Arena a, Str path)
{
    struct stat st = {};
    Stamp       r  = {-1, 0};
    if (!stat(cstr(&a, path), &st) && (st.st_mode&S_IFMT)==S_IFREG) {
        r.size = st.st_size;
        r.time = (i64)st.st_mtime;
    }
    return r;
}

static Str held;  // a file that another program has, so that it can't be read

static Str os_readfile(Os *, Arena *a, Str path, iz most)
{
    if (held.len && path==held) {
        return {};
    }
    static char name[1<<12];
    snprintf(name, sizeof(name), "%.*s", (int)path.len, (char *)path.data);
    FILE *f = fopen(name, "rb");
    if (!f) {
        return {};
    }
    fclose(f);
    Str r = readfile(a, name);
    r.data = r.data ? r.data : allocbytes(a, 1);
    r.len  = r.len<most ? r.len : most;
    return r;
}

static b32 os_writefile(Os *, Arena a, Str path, Str data)
{
    char *name = cstr(&a, path);
    for (iz i = 3; i < path.len; i++) {
        if (name[i] == '/') {
            name[i] = 0;
            mkdir(name, 0777);
            name[i] = '/';
        }
    }
    FILE *f = fopen(name, "wb");
    if (!f) {
        return 0;
    }
    b32 ok = fwrite(data.data, 1, (uz)data.len, f) == (uz)data.len;
    return !fclose(f) && ok;
}

static b32 os_isfolder(Os *, Arena a, Str path)
{
    struct stat st = {};
    return !stat(cstr(&a, path), &st) && (st.st_mode&S_IFMT)==S_IFDIR;
}

static Str os_folder(Os *os, Arena *)
{
    return os->folder;
}

static Str os_env(Os *, Arena *a, Str name)
{
    return name=="XDG_CONFIG_HOME" ? clone(a, Str{(u8 *)scratch, (iz)strlen(scratch)}) : Str{};
}

static i64 os_ticks(Os *)
{
    return (i64)(msnow()*1000);
}

static i32 late;  // atomic: ms that a thread takes to ring, after what it did

static void os_wake(Os *os)
{
    i32 ms = __atomic_load_n(&late, __ATOMIC_RELAXED);
    if (ms) {
        nap(ms);
    }
    os_signal(&os->changed);
}


// The window's part

// Wait for so long, and look at it only if that's asked for (gui_wake), or
// nobody would notice if it weren't.
static void await(Session *s, i32 ms)
{
    if (waitfor(&s->os->changed, ms)) {
        sessionpoll(s);
    }
    sessiontick(s, os_ticks(s->os));
}

// Go on until it's done with what it's at, or for so long.
static i32 settle(Session *s, i32 ms = 10000)
{
    f64 end = msnow() + ms;
    for (await(s, 0);; await(s, s->due ? 10 : 50)) {
        i32 at   = sessionstate(s);
        b32 busy = at==AT_LOADING || at==AT_RUNNING || at==AT_ENDING;
        if (!busy || msnow()>end) {
            return at;
        }
    }
}

static i32 settleinput(Session *s)  // or until it waits for input
{
    f64 end = msnow() + 10000;
    for (await(s, 0); msnow() < end; await(s, 50)) {
        i32 at = sessionstate(s);
        if (at==AT_STOPPED || at==AT_READY || sessionguest(s).waits==WAIT_INPUT) {
            return at;
        }
    }
    return -1;
}

static Str const states[] = {"nothing", "loading", "ready", "running", "stopped", "ending"};

static Str statename(Session *s)
{
    return states[sessionstate(s)];
}

// Where it is stopped: FILE:LINE FUNCTION, of the frame that's looked at.
static Str place(Arena *a, Session *s)
{
    DbgFrame *f = sessionframe(s);
    if (!f) {
        return s->notice.len ? s->notice : s->result.len ? s->result : statename(s);
    }
    Buf b(a);
    printframe(&b, s, f);
    print(&b, " ");
    print(&b, f->name);
    return finish(&b);
}

static Str front(Arena *a, Session *s)  // what shows of it before it runs
{
    DbgPlace *p = dbgplaceat(s->mod->dbg.places, sessionfront(s));
    Buf       b(a);
    if (p) {
        printplace(&b, s->mod->dbg.src.files[p->file].path, p->line, 0);
    }
    return finish(&b);
}

static Str output(Arena *a, Session *s)  // the console's lines, by a | each
{
    Buf b(a);
    for (iz i = 0; i < s->con.lines.len; i++) {
        print(&b, conline(&s->con, i));
        print(&b, i+1<s->con.lines.len ? Str("|") : Str{});
    }
    return finish(&b);
}

static Str variable(Arena *a, Session *s, Str path)
{
    Slice<DwRow> r = sessioneval(s, a, path);
    return r.len ? rowvalue(&r[0]) : Str("(none)");
}

static i32 filenamed(Session *s, Str name)
{
    for (iz i = 0; s->mod && i<s->mod->dbg.src.files.len; i++) {
        if (basename(s->mod->dbg.src.files[i].path) == name) {
            return (i32)i;
        }
    }
    return -1;
}

// Set or take away the breakpoint on the line with a text, plus some.
static void toggle(Session *s, Str file, Str text, i32 more = 0)
{
    i32     f   = filenamed(s, file);
    Source *src = modulesource(s->os, s->mod, newarena(s->work), f);
    for (i32 i = 1; i <= sourcelines(src); i++) {
        if (find(sourceline(src, i), text) >= 0) {
            breaktoggle(s, {f, i+more, 0});
            return;
        }
    }
    printf("no line with %.*s\n", (int)text.len, (char *)text.data);
}

static Session *start(Str command)  // in the guests' folder
{
    os_.folder = strof(guests);
    Session *s = newsession(&os_);
    sessioncommand(s, s->cmd.folder, command);
    sessionopen(s);
    settle(s);
    sessioncommand(s, strof(guests), command);  // not one that an earlier test ran
    return s;
}

static void copyfile(Arena a, char const *from, char const *to, char const *name)
{
    static char p[1<<12];
    snprintf(p, sizeof(p), "%s/%s/%s", guests, from, name);
    Str s = readfile(&a, p);
    if (!s.len) {
        printf("cannot read %s\n", p);
    }
    snprintf(p, sizeof(p), "%s/%s/%s", scratch, to, name);
    os_writefile(&os_, a, strof(p), s);
}


// Tests

static void testwords(Test *t)
{
    static struct { Str text; Str words; Str input; Str err; } all[] = {
        {"prog.wasm a b",              "prog.wasm|a|b", {}, {}},
        {"  prog.wasm\ta  ",           "prog.wasm|a", {}, {}},
        {"\"my prog.wasm\" \"a b\" c", "my prog.wasm|a b|c", {}, {}},
        {"C:\\dir\\prog.wasm \\\"q\\\"", "C:\\dir\\prog.wasm|\"q\"", {}, {}},
        {"\"C:\\my dir\\\\\" x",       "C:\\my dir\\|x", {}, {}},
        {"a\"b c\"d \"\" e",           "ab cd||e", {}, {}},
        {"\"say \"\"hi\"\"\" x",       "say \"hi\"|x", {}, {}},
        {"p.wasm <in.txt a",           "p.wasm|a", "in.txt", {}},
        {"p.wasm < \"in put.txt\"",    "p.wasm", "in put.txt", {}},
        {"p.wasm a<b",                 "p.wasm|a<b", {}, {}},
        {"p.wasm \"<b\"",              "p.wasm|<b", {}, {}},
        {"p.wasm <",                   {}, {}, "A file is missing after <."},
        {"p.wasm >out",                {}, {}, "This isn't a shell, so only <FILE works here. "
                                               "To pass it on, put this in quotes: >"},
        {"",                           {}, {}, {}},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena a = t->perm;
        Words w = commandwords(&a, all[i].text);
        Buf   b(&a);
        for (iz k = 0; k<w.words.len && !w.err.len; k++) {
            print(&b, k ? Str("|") : Str{});
            print(&b, w.words[k].text);
        }
        expect(t, all[i].text, finish(&b), all[i].words);
        expect(t, "words.input", w.input, all[i].input);
        expect(t, "words.err", w.err, all[i].err);
        // Written again, they are the same
        Buf c(&a);
        for (iz k = 0; k<w.words.len && !w.err.len; k++) {
            print(&c, k ? Str(" ") : Str{});
            printword(&c, w.words[k].text);
        }
        Words again = commandwords(&a, finish(&c));
        Buf   d(&a);
        for (iz k = 0; k<again.words.len && !w.err.len; k++) {
            print(&d, k ? Str("|") : Str{});
            print(&d, again.words[k].text);
        }
        expect(t, "words.again", finish(&d), all[i].words);
    }
}

static void testnumbers(Test *t)
{
    static struct { swashm_Type type; Str text; Str hex; } all[] = {
        {SWASHM_I32, "0", "0"},              {SWASHM_I32, "-1", "ffffffff"},
        {SWASHM_I32, "4294967295", "ffffffff"}, {SWASHM_I32, "4294967296", "no"},
        {SWASHM_I32, "-2147483648", "80000000"}, {SWASHM_I32, "-2147483649", "no"},
        {SWASHM_I32, "0x10", "10"},          {SWASHM_I32, "-0x10", "fffffff0"},
        {SWASHM_I32, "0x", "no"},            {SWASHM_I32, "", "no"},
        {SWASHM_I32, "-", "no"},             {SWASHM_I32, "1x", "no"},
        {SWASHM_I32, "+7", "7"},             {SWASHM_I32, "1.0", "no"},
        {SWASHM_I64, "18446744073709551615", "ffffffffffffffff"},
        {SWASHM_I64, "18446744073709551616", "no"},
        {SWASHM_I64, "-9223372036854775808", "8000000000000000"},
        {SWASHM_F32, "1", "3f800000"},       {SWASHM_F32, "-0.1", "bdcccccd"},
        {SWASHM_F64, "0.1", "3fb999999999999a"}, {SWASHM_F64, "inf", "7ff0000000000000"},
        {SWASHM_F64, "-Infinity", "fff0000000000000"}, {SWASHM_F64, "x", "no"},
        {SWASHM_FUNCREF, "0", "no"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena  a = t->perm;
        Buf    b(&a);
        Number n = parsenumber(all[i].text, all[i].type);
        printhex(&b, n.bits, hexdigits(n.bits));
        expect(t, all[i].text, n.ok ? finish(&b) : Str("no"), all[i].hex);
    }

    // Floats: what one is printed as is read as that one again
    static struct { Str text; u64 bits; } wide[] = {
        {".5", 0x3fe0000000000000}, {"5.", 0x4014000000000000}, {"-0", 0x8000000000000000},
        {"1e100", 0x54b249ad2594c37d}, {"0.9452706955539223", 0x3fee3fa85468ae3c},
        {"4.9406564584124654e-324", 1}, {"2.4703282292062327e-324", 0},
        {"2.4703282292062328e-324", 1},
        {"4.94065645841246544176568792868221372365059802614e-324", 1},
        {"2.2250738585072011e-308", 0x000fffffffffffff},
        {"1.7976931348623157e308",  0x7fefffffffffffff},
        {"1.7976931348623159e308", 0x7ff0000000000000}, {"1e999999999", 0x7ff0000000000000},
        {"1e-999999999", 0}, {"9007199254740993", 0x4340000000000000},
        {"9007199254740993.00000000000000000000000000000000000000000001", 0x4340000000000001},
        {"0.000000000000000000000000000000000000000000000000001", 0x3557f1fb6f10934c},
    };
    for (iz i = 0; i < countof(wide); i++) {
        Number n = parsenumber(wide[i].text, SWASHM_F64);
        expect(t, wide[i].text, istr(&t->room, (i64)(n.ok && n.bits==wide[i].bits)), "1");
    }
    static Str bad[] = {".", "e5", "1e", "1e+", "1.2.3", "0x1p3", "1 ", "--1", ""};
    for (iz i = 0; i < countof(bad); i++) {
        expect(t, bad[i], istr(&t->room, parsenumber(bad[i], SWASHM_F64).ok), "0");
    }
    u64 rng   = 1;
    i64 wrong = 0;
    for (i32 i = 0; i < 20000; i++) {
        Arena a    = t->perm;
        rng = rng*0x3243f6a8885a308d + 1;
        u64   bits = rng ^ rng>>29;
        u32   half = (u32)(bits >> 32);
        f64   v    = 0;
        f32   w    = 0;
        __builtin_memcpy(&v, &bits, 8);
        __builtin_memcpy(&w, &half, 4);
        Buf b(&a, 64), c(&a, 64);
        dwfloat(&b, v, 8);
        dwfloat(&c, w, 4);
        wrong += v==v && parsenumber(finish(&b), SWASHM_F64).bits!=bits;
        wrong += w==w && (u32)parsenumber(finish(&c), SWASHM_F32).bits!=half;
    }
    expect(t, "numbers.again", istr(&t->room, wrong), "0");
}

static void testconsole(Test *t)
{
    static Console c;
    static struct { Str in; Str lines; } all[] = {
        {"one\ntwo",                      "one|two"},
        {"one\r\ntwo\r\n",                "one|two|"},
        {" 10%\r 20%\r100%\ndone\n",      "100%|done|"},
        {"\x1b[31mred\x1b[0m \x1b[1;4mx", "red x"},
        {"\x1b]0;title\x07""a\x1b]8;;u\x1b\\b", "ab"},
        {"\x1b(Bplain\x1b""7",            "plain"},
        {"a\0b\tc",                       "a\xc2\xb7""b\tc"},
        {"abc\r",                         "abc"},
    };
    for (iz i = 0; i < countof(all); i++) {
        for (i32 step = 1; step <= 100; step += 33) {  // in pieces, or whole
            conclear(&c);
            for (iz k = 0; k < all[i].in.len; k += step) {
                iz n = all[i].in.len - k;
                conput(&c, CON_OUT, takehead(cuthead(all[i].in, k), n<step ? n : step));
            }
            Arena a = t->perm;
            Buf   b(&a);
            for (iz k = 0; k < c.lines.len; k++) {
                print(&b, k ? Str("|") : Str{});
                print(&b, conline(&c, k));
            }
            expect(t, "console.lines", finish(&b), all[i].lines);
        }
    }

    // Who wrote what, on one line
    Arena a = t->perm;
    conclear(&c);
    conput(&c, CON_OUT, "name? ");
    conput(&c, CON_IN, "ann\n");
    conput(&c, CON_ERR, "hm");
    conput(&c, CON_ERR, "m\n");
    expect(t, "console.runs", istr(&a, c.runs.len), "3");
    expect(t, "console.run.0", istr(&a, c.runs[conrun(&c, 5)].stream), "1");
    expect(t, "console.run.1", istr(&a, c.runs[conrun(&c, 6)].stream), "0");
    expect(t, "console.run.2", istr(&a, c.runs[conrun(&c, c.lines[1].beg)].stream), "2");

    // A line without an end is broken, but not amid a character
    conclear(&c);
    for (i32 i = 0; i < 5000; i++) {
        conput(&c, CON_OUT, "\xe2\x82\xac");
    }
    b32 whole = 1;
    for (iz i = 0; i < c.lines.len; i++) {
        Str s = conline(&c, i);
        whole &= s.len && s.len<=CON_WIDE+4 && s.len%3==0;
    }
    expect(t, "console.wide", istr(&a, c.lines.len*10 + whole), "41");

    // No end of output takes no end of memory
    conclear(&c);
    static u8 big[1<<20];
    for (iz i = 0; i < countof(big); i++) {
        big[i] = (u8)(i%50==49 ? '\n' : 'a' + i%26);
    }
    for (i32 i = 0; i < 100; i++) {
        conput(&c, i%2 ? CON_ERR : CON_OUT, {big, countof(big)});
    }
    b32 kept = c.len>=CON_KEEP-100 && c.len<=CON_CAP;
    expect(t, "console.kept", istr(&a, kept), "1");
    Str last = conline(&c, c.lines.len-2);
    expect(t, "console.last", istr(&a, last.len), "49");
    iz run = conrun(&c, c.lines[c.lines.len-2].beg);
    expect(t, "console.last.run", istr(&a, c.runs[run].stream), "2");
    b32 order = c.runs.len>0 && !c.runs[0].beg && !c.lines[0].beg;
    for (iz i = 1; i < c.runs.len; i++) {
        order &= c.runs[i].beg>c.runs[i-1].beg;
    }
    expect(t, "console.order", istr(&a, order), "1");
    conclear(&c);
    for (i32 i = 0; i < 5; i++) {
        __builtin_memset(big, '\n', countof(big));
        conput(&c, CON_OUT, {big, countof(big)});
    }
    expect(t, "console.empty", istr(&a, c.lines.len<=CON_LINES && c.lines.len>=CON_LINES/2), "1");
}

// The class of the token that a word of some code begins, as a letter.
static Str colorof(Slice<HlTok> toks, Str code, Str word)
{
    static Str const names[] = {"plain", "comment", "keyword", "type", "string", "number",
                                "directive", "variable", "function", "input", "error"};
    iz at = find(code, word);
    for (iz i = 0; i < toks.len; i++) {
        if (at>=toks[i].beg && at<toks[i].end) {
            return names[toks[i].cls];
        }
    }
    return "nothing";
}

// Whether tokens cover all of some code, one after another.
static b32 hlcovers(Slice<HlTok> toks, Str code)
{
    i32 at = 0;
    for (iz i = 0; i < toks.len; i++) {
        HlTok t = toks[i];
        if (t.beg!=at || t.end<=t.beg || t.cls<0 || t.cls>=HL_COUNT) {
            return 0;
        }
        at = t.end;
    }
    return at == code.len;
}

static void testcolors(Test *t)
{
    static struct { Str code; Str word; Str want; } source[] = {
        {"int main(void) { return 0; }",         "int",     "type"},
        {"int main(void) { return 0; }",         "main",    "function"},
        {"int main(void) { return 0; }",         "return",  "keyword"},
        {"int main(void) { return 0; }",         "0",       "number"},
        {"#include <stdio.h>\nint x;",           "#",       "directive"},
        {"#include <stdio.h>\nint x;",           "<stdio",  "string"},
        {"#define F(x) x",                       "F",       "function"},
        {"x = \"a // b\"; // c",                 "a //",    "string"},
        {"x = \"a // b\"; // c",                 "// c",    "comment"},
        {"/* one\ntwo */ int x;",                "two",     "comment"},
        {"/* one\ntwo */ int x;",                "int",     "type"},
        {"auto s = R\"x(a\"b)x\"; int y;",       "b)",      "string"},
        {"auto s = R\"x(a\"b)x\"; int y;",       "int",     "type"},
        {"i64 n = 1'000'000 + 0x1p-3;",          "000",     "number"},
        {"i64 n = 1'000'000 + 0x1p-3;",          "p-3",     "number"},
        {"static Str takehead(Str s, iz n)\n{",  "Str",     "type"},
        {"static Str takehead(Str s, iz n)\n{",  "takeh",   "function"},
        {"struct node { struct node *next; };",  "node",    "type"},
        {"char c = '\\''; int x;",               "int",     "type"},
        {"x = 'a",                               "'a",      "string"},
    };
    static struct { Str code; Str word; Str want; } listing[] = {
        {"  local.get 2",                        "local",   "type"},
        {"  local.get 2",                        "2",       "number"},
        {"    br_if 0",                          "br_if",   "keyword"},
        {"  call $std::f(int, char const*) const", "char",  "function"},
        {"  global.set $__stack_pointer",        "$",       "variable"},
        {"(func $a::b(int) (;13;) (param i32) (result i64)", "b(int)",  "function"},
        {"(func $a::b(int) (;13;) (param i32) (result i64)", "13",      "comment"},
        {"(func $a::b(int) (;13;) (param i32) (result i64)", "i64",     "keyword"},
        {"(import \"env\" \"f\" (func $f (;0;)))", "env",                 "string"},
        {"(import \"env\" \"f\" (func $f (;0;)))", "$f",                  "function"},
        {"  f64.const -2.5e-292 (;0x03;)",       "-292",    "number"},
        {"  i32.store offset=12 align=1",        "12",      "number"},
        {"end)",                                 "end",     "keyword"},
        {"",                                     "",        "nothing"},
    };
    for (iz i = 0; i < countof(source); i++) {
        Arena        a = t->perm;
        Slice<HlTok> r = hlsource(&a, source[i].code, 1);
        expect(t, source[i].code, colorof(r, source[i].code, source[i].word), source[i].want);
        expect(t, "colors.cover", istr(&a, hlcovers(r, source[i].code)), "1");
    }
    for (iz i = 0; i < countof(listing); i++) {
        Arena        a = t->perm;
        Slice<HlTok> r = hlinstr(&a, listing[i].code);
        expect(t, listing[i].code, colorof(r, listing[i].code, listing[i].word), listing[i].want);
        expect(t, "colors.cover", istr(&a, hlcovers(r, listing[i].code)), "1");
    }

    // Whatever the bytes, the tokens are all of them, in order
    u64 rng = 1;
    i32 bad = 0;
    for (i32 i = 0; i < 20000; i++) {
        static Str const some = "\"'/*\\\n#<>R(){};x0.e+$ ;\x80\xff_i";
        Arena a = t->perm;
        Str   s = {allocbytes(&a, 40), 0};
        for (rng = rng*0x3243f6a8885a308d + 1; s.len < (iz)(rng>>59)+1; s.len++) {
            rng = rng*0x3243f6a8885a308d + 1;
            s.data[s.len] = ((Str)some)[(iz)((rng>>33) % (u64)some.len)];
        }
        bad += !hlcovers(hlsource(&a, s, i%2), s) + !hlcovers(hlinstr(&a, s), s);
    }
    expect(t, "colors.random", istr(&t->perm, bad), "0");
}

// The nth catch of a try whose block ends at the "@}" here: all from there on.
static void testcatches(Test *t)
{
    static struct { Str code; i32 n; Str want; } all[] = {
        {"try { f(); @} catch (int) {} catch (...) {}",         0, "catch (int) {} catch (...) {}"},
        {"try { f(); @} catch (int) {} catch (...) {}",         1, "catch (...) {}"},
        {"try { f(); @} catch (int) {} catch (...) {}",         2, ""},
        {"@}\ncatch (A<(1>2)> &a)\n{\n}\n\ncatch (B)\n{\n}\n", 1, "catch (B)\n{\n}\n"},
        {"@} catch (A) { if (a) { b(); } } catch (B) {}",       1, "catch (B) {}"},
        {"@} catch (A) { try {} catch (C) {} } catch (B) {}",   1, "catch (B) {}"},
        {"@} // catch (A)\n/* } catch (A) { */ catch (B) {}",   0, "catch (B) {}"},
        {"@} catch (A) { f(\"} catch (B)\", '}'); } catch (C)", 1, "catch (C)"},
        {"@} catch (A) { f(R\"(})\"); } catch (C)",             1, "catch (C)"},
        {"@} catch (A) { // }\n } catch (C)",                   1, "catch (C)"},
        {"@}\n#if X /* ) */ \\\n }\ncatch (A) {}\n#endif\ncatch (B)", 1, "catch (B)"},
        {"@} CATCH(A) {} catch (B) {}",                         0, ""},
        {"@} catcher (A) {} catch (B) {}",                      0, ""},
        {"@} while (0); catch (B) {}",                          0, ""},
        {"@} } catch (B) {}",                                   0, ""},
        {"@; } catch (B) {}",                                   0, ""},
        {"@} catch (A) {",                                      1, ""},
        {"@} catch",                                            0, "catch"},
        {"@}",                                                  0, ""},
        {"@",                                                   0, ""},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena a    = t->perm;
        iz    at   = find(all[i].code, "@");
        Str   code = concat(&a, takehead(all[i].code, at), cuthead(all[i].code, at+1));
        iz    r    = hlcatch(code, hlsource(&a, code, 1), at, all[i].n);
        expect(t, all[i].code, r<0 ? Str{} : cuthead(code, r), all[i].want);
    }
}

static void testtexts(Test *t)
{
    static struct { Str in; Str out; } all[] = {
        {"plain",                          "plain"},
        {"\xef\xbb\xbfint x;",             "int x;"},
        {"caf\xc3\xa9",                    "caf\xc3\xa9"},
        {"caf\xe9 \xfc",                   "caf\xc3\xa9 \xc3\xbc"},
        {"\xe2\x82 cut",                   "\xc3\xa2\xc2\x82 cut"},
        {"\xc3\xa9 and \xe9",              "\xc3\xa9 and \xc3\xa9"},
        {"",                               ""},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena a = t->perm;
        expect(t, all[i].in, sourcetext(&a, all[i].in), all[i].out);
    }
}

static void testprogram(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("session-O0.wasm");
    expect(t, "program.ready", statename(s), "ready");
    expect(t, "program.front", front(&a, s), "session.cpp:53");
    toggle(s, "session.cpp", "int r = n * by;");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "program.break", place(&a, s), "session.cpp:11 scale");
    expect(t, "program.value", variable(&a, s, "by"), "3");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "program.on", variable(&a, s, "by"), "5");
    VarRows *v = sessionvars(s, VARS_LOCALS);
    expect(t, "program.rows", istr(&a, v->rows.len), "3");
    expect(t, "program.unchanged", istr(&a, v->changed[0] + v->changed[1]), "0");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "program.over", place(&a, s), "session.cpp:12 scale");
    v = sessionvars(s, VARS_LOCALS);
    expect(t, "program.changed",
           istr(&a, v->rows.len==3 && v->changed[2] && !v->changed[0] && !v->changed[1]), "1");
    sessionlook(s, 1);
    expect(t, "program.up", place(&a, s), "session.cpp:18 mix");
    expect(t, "program.up.value", variable(&a, s, "v.y"), "1");
    v = sessionvars(s, VARS_LOCALS);
    expect(t, "program.up.rows", v->rows.len ? v->rows[0].name : Str{}, "v");
    sessionexpand(s, VARS_LOCALS, "v", 50);
    v = sessionvars(s, VARS_LOCALS);
    expect(t, "program.open", v->rows.len>1 ? v->rows[1].path : Str{}, "v.x");
    sessionexpand(s, VARS_LOCALS, "v", 0);
    v = sessionvars(s, VARS_LOCALS);
    expect(t, "program.close", v->rows.len>1 ? v->rows[1].name : Str{}, "a");
    sessiongo(s, GO_OUT);
    settle(s);
    expect(t, "program.out", place(&a, s), "session.cpp:18 mix");
    toggle(s, "session.cpp", "int r = n * by;");
    expect(t, "program.gone", istr(&a, s->breaks.len), "0");
    sessiongoto(s, {filenamed(s, "session.cpp"), 57, 0});
    settle(s);
    expect(t, "program.goto", place(&a, s), "session.cpp:58 main");
    sessiongo(s, GO_ON);
    settleinput(s);
    expect(t, "program.runs", statename(s), "running");
    sessionpause(s);
    settle(s);
    expect(t, "program.paused", place(&a, s), "session.cpp:63 main");
    expect(t, "program.pause", istr(&a, s->stop.halt==HALT_PAUSE && s->stop.frame>0), "1");
    sessiongo(s, GO_ON);
    settleinput(s);
    sessioninput(s, "3\n");
    settle(s);
    expect(t, "program.end", place(&a, s), "Exited with 0");
    expect(t, "program.output", output(&a, s), "limit 7, sum 68|guarded -796|3|work 12|");
    // Once more, stopping in main, and an end amid it
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "program.main.first", place(&a, s), "session.cpp:53 main");
    expect(t, "program.once", istr(&a, s->stop.once), "1");
    expect(t, "program.output.new", output(&a, s), "");
    sessiongo(s, GO_OVER1);
    settle(s);
    expect(t, "program.insn", istr(&a, s->stop.halt==HALT_STEP && !s->stop.frame), "1");
    sessionend(s);
    settle(s);
    expect(t, "program.stop", place(&a, s), "Stopped");
    sessionrestart(s);
    settleinput(s);
    expect(t, "program.restart", statename(s), "running");
    sessionend(s);
    settle(s);
    expect(t, "program.stopped", place(&a, s), "Stopped");
    expect(t, "program.output.kept", output(&a, s), "limit 7, sum 68|guarded -796|");
    sessionclose(s, 1000);
}

static void testinput(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("echo.wasm");
    sessiongo(s, GO_ON);
    settleinput(s);
    sessioninput(s, "ann\n");
    sessioninput(s, "bob\n");
    settleinput(s);
    sessioneof(s);
    settle(s);
    expect(t, "input.end", place(&a, s), "Exited with 2");
    expect(t, "input.output", output(&a, s),
           "name? ann|bob|1: hello, ann|2: hello, bob|end of input after 2|");
    sessioninput(s, "late\n");  // there is nothing to take it

    char path[1<<10];
    snprintf(path, sizeof(path), "%s/lines.txt", scratch);
    Buf big(&a);
    for (i32 i = 0; i < 30000; i++) {
        print(&big, "line\n");
    }
    os_writefile(&os_, t->room, strof(path), finish(&big));
    Str cmd = concat(&a, concat(&a, "echo.wasm <\"", strof(path)), "\"");
    sessioncommand(s, s->cmd.folder, cmd);
    sessiongo(s, GO_ON);
    settle(s, 60000);
    expect(t, "input.file", place(&a, s), "Exited with 30000");
    sessioncommand(s, s->cmd.folder, "echo.wasm <nosuch.txt");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "input.nofile", takehead(s->result, 31), "It couldn't begin: cannot read ");
    sessionclose(s, 1000);
}

static void testarguments(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("-e NAME=x -d mnt hello.wasm 5 \"b c\"");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "arguments.end", place(&a, s), "Exited with 5");
    expect(t, "arguments.output", output(&a, s),
           "argv[0] = hello.wasm|argv[1] = 5|argv[2] = b c|NAME = x|file: some text in a file|"
           "to stderr|count = 1|");
    sessioncommand(s, s->cmd.folder, "-d nowhere hello.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "arguments.mount", s->notice,
           concat(&a, concat(&a, "It couldn't begin: cannot mount ", strof(guests)), "/nowhere"));
    sessioncommand(s, s->cmd.folder, "-q hello.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "arguments.option", s->notice, "No such option: -q");
    sessioncommand(s, s->cmd.folder, "");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "arguments.none", s->notice, "No FILE.wasm to run");
    sessionclose(s, 1000);
}

static i32 parselast(Str place)  // the line of a FILE:LINE
{
    return (i32)parseint(cuthead(place, find(place, ":")+1)).val;
}

static Str textplace(Arena *a, Session *s, Str file, Str text)  // as place has it
{
    i32     f   = filenamed(s, file);
    Source *src = f<0 ? 0 : modulesource(s->os, s->mod, newarena(s->work), f);
    for (i32 i = 1; src && i<=sourcelines(src); i++) {
        if (find(sourceline(src, i), text) >= 0) {
            Buf b(a);
            printplace(&b, file, i, 0);
            return finish(&b);
        }
    }
    return "no such line";
}

static void testexports(Test *t)
{
    static struct { Str command; Str end; } all[] = {
        {"free32.wasm addi32 2 -3",       "addi32 returned -1"},
        {"free32.wasm addi64 0x100 1",    "addi64 returned 257 (0x101)"},
        {"free32.wasm mulf32 0.5 3",      "mulf32 returned 1.5"},
        {"free32.wasm addi32 1.5 2",      "Argument 1 must be of type i32, which this isn't: "
                                          "1.5. In quotes it's text."},
        {"free32.wasm addi32 \"1.5\" 2 3", "addi32 takes 2 arguments: i32, i32."},
        {"free32.wasm addi32 4294967296 2", "Argument 1 must be of type i32, which this isn't: "
                                          "4294967296. In quotes it's text."},
        {"free32.wasm spin2",             "It exports no function spin2. It has addi32, addi64, "
                                          "mulf32, divf64, mixed, count, fail, spin, useask, "
                                          "sizeofptr, poke."},
        {"mute.wasm add 1 2",             "This module exports no function at all."},
        {"free32.wasm addi32 2",          "addi32 takes 2 arguments: i32, i32."},
        {"free32.wasm mulf32 a 1",        "Argument 1 must be of type f32, which this isn't: a"},
        {"free32.wasm",                   "This module has no _start. To call an export, add its "
                                          "name and arguments to the command. It has addi32, "
                                          "addi64, mulf32, divf64, mixed, count, fail, spin, "
                                          "useask, sizeofptr, poke."},
        {"free64.wasm sizeofptr",         "sizeofptr returned 8"},
        {"bytes32.wasm length hello",     "length returned 5"},
        {"bytes32.wasm length \"a b\"",   "length returned 3"},
        {"bytes32.wasm length \"\"",      "length returned 0"},
        {"bytes32.wasm sum [100000] 100000", "sum returned 0"},
        {"bytes32.wasm sum abc 3",        "sum returned 294 (0x126)"},
        {"bytes32.wasm fill [6] secret 6", "fill returned 0"},
        {"bytes32.wasm length @mnt/input.txt", "length returned 20"},
        {"bytes32.wasm length @nosuch",   "Can't read "},
        {"bytes32.wasm length \"1234\"",   "length returned 4"},
        {"bytes32.wasm length \"[9]\"",    "length returned 3"},
        {"free32.wasm mulf32 \"0.5\" 3",   "mulf32 returned 1.5"},
        {"bytes64.wasm length hello",     "length returned 5"},
        {"bytes64.wasm sum [100000] 100000", "sum returned 0"},
        {"bytes32.wasm both 1.5 2.25 -4", "both returned -0.25"},
        {"reactor.wasm check 40",         "check returned 42"},
        // On its stack, not where its allocator has what it wants
        {"bump32.wasm letters \"the quick brown fox jumps over the lazy dog, the quick brown fox\" 65",
                                          "letters returned 51"},
        {"bump64.wasm letters \"the quick brown fox jumps over the lazy dog, the quick brown fox\" 65",
                                          "letters returned 51"},
        {"ctor.wasm room 100",            "room returned 555 (0x22b)"},
        {"free32.wasm fail 0",            "It trapped: integer division by zero"},
    };
    Session *s = start("free32.wasm");
    for (iz i = 0; i < countof(all); i++) {
        sessioncommand(s, s->cmd.folder, all[i].command);
        sessiongo(s, GO_ON);
        settle(s);
        if (sessionstate(s) == AT_STOPPED) {
            expect(t, "exports.fault", s->stop.did, "trapped: integer division by zero");
            sessiongo(s, GO_ON);
            settle(s);
        }
        Str got = s->notice.len ? s->notice : s->result;
        b32 is  = find(got, all[i].end)>=0;
        expect(t, all[i].command, is ? all[i].end : got, all[i].end);
    }
    // A file with a space in its name, and what is a text for its quotes
    Arena a = t->perm;
    char  path[1<<10];
    snprintf(path, sizeof(path), "%s/a file.txt", scratch);
    os_writefile(s->os, a, strof(path), "seven b");
    Str at = concat(&a, "bytes32.wasm length @\"", strof(path));
    sessioncommand(s, s->cmd.folder, concat(&a, at, "\""));
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "exports.space", s->notice.len ? s->notice : s->result, "length returned 7");
    sessioncommand(s, s->cmd.folder, "bytes32.wasm length \"@a b\"");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "exports.at", s->notice.len ? s->notice : s->result, "length returned 4");
    // Its first line
    sessioncommand(s, s->cmd.folder, "ctor.wasm room 100");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "exports.ctor", place(&a, s),
           concat(&a, textplace(&a, s, "ctor.cpp", "// the export's first line"), " room"));
    expect(t, "exports.ctor.arg", variable(&a, s, "want"), "100");
    sessionend(s);
    settle(s);
    sessioncommand(s, s->cmd.folder, "bytes32.wasm sum abc 3");
    sessiongo(s, GO_INTO);
    settle(s);
    expect(t, "exports.first", place(&a, s), "bytes.c:15 sum");
    expect(t, "exports.arg", variable(&a, s, "n"), "3");
    expect(t, "exports.bytes", variable(&a, s, "p[1]"), "98 'b'");
    sessionclose(s, 1000);
}

static Str guestpath(Arena *a, Str name)
{
    return concat(a, concat(a, strof(guests), "/"), name);
}

static Str asked(Session *s)  // the import's name that it's stopped at
{
    i32 i = sessionasks(s);
    return i<0 ? Str{} : fromswashm(swashm_importinfo(s->mod->dbg.module, i).name);
}

static void testimports(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("free32.wasm useask 5");
    sessiongo(s, GO_ON);
    settle(s);
    GuestStatus st = sessionguest(s);
    expect(t, "imports.stop", istr(&a, s->stop.halt), istr(&a, HALT_IMPORT));
    expect(t, "imports.args", istr(&a, st.nargs*1000 + st.args[1].as.i32), "2006");
    expect(t, "imports.frame", place(&a, s), "free.c:31 useask");
    expect(t, "imports.name", s->stop.names[0], "env.note");
    expect(t, "imports.name.up", s->stop.names[1], "useask");
    expect(t, "imports.front", front(&a, s), "free.c:31");
    sessionanswer(s, "", 1);    // note, always
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "imports.ask", asked(s), "ask");
    expect(t, "imports.odd", istr(&a, sessionanswer(s, "x", 0)), "0");
    sessionanswer(s, "37", 0);
    sessiongo(s, GO_OVER);      // a step over the call has it too
    settle(s);
    expect(t, "imports.over", variable(&a, s, "r"), "37");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "imports.end", place(&a, s), "useask returned 42");
    sessionrestart(s);
    settle(s);
    expect(t, "imports.again", asked(s), "ask");

    // One that is given always goes on from build to build and day to day,
    // until the user takes it back
    sessionanswer(s, "30", 1);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "imports.always", place(&a, s), "useask returned 35");
    sessionrestart(s);
    settle(s);
    expect(t, "imports.unasked", place(&a, s), "useask returned 35");
    sessionclose(s, 1000);
    s = start("hello.wasm");
    sessionchoose(s, guestpath(&a, "free32.wasm"));
    settle(s);
    expect(t, "imports.saved", istr(&a, s->answers.len), "2");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "imports.another", place(&a, s), "useask returned 35");
    answerremove(s, s->answers[1].id);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "imports.back", asked(s), "ask");
    answerremove(s, s->answers[0].id);
    sessionend(s);
    settle(s);

    // A step over a line that calls one is still a step, and a run to a line
    // still gets there
    i32 f = filenamed(s, "free.c");
    sessiongo(s, GO_OVER);
    settle(s);
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "imports.step.asks", asked(s), "note");
    sessiongo(s, s->how);
    settle(s);
    expect(t, "imports.step", place(&a, s), "free.c:32 useask");
    sessiongoto(s, {f, 33, 0});
    settle(s);
    expect(t, "imports.goal.asks", asked(s), "ask");
    sessiongo(s, s->how);
    settle(s);
    expect(t, "imports.goal", place(&a, s), "free.c:33 useask");
    sessionclose(s, 1000);
}

static void testerrors(Test *t)
{
    static struct { char const *name; Str bytes; Str say; } all[] = {
        {"text.wasm",      "not a module", "text.wasm isn't a WebAssembly module."},
        {"empty.wasm",     "", "empty.wasm isn't a WebAssembly module."},
        {"component.wasm", "\0asm\x0d\0\1\0", "It's a component."},
        {"cut.wasm",       "\0asm\1\0\0\0\x0a\x7f", "Swashm says: "},
    };
    Session *s = start("hello.wasm");
    expect(t, "errors.first", statename(s), "ready");
    for (iz i = 0; i < countof(all); i++) {
        Arena a = t->perm;
        Str path = concat(&a, concat(&a, strof(scratch), "/"), strof(all[i].name));
        os_writefile(&os_, t->room, path, all[i].bytes);
        sessionchoose(s, path);
        settle(s);
        b32 is = find(s->notice, all[i].say) >= 0;
        expect(t, strof(all[i].name), is ? all[i].say : s->notice, all[i].say);
        expect(t, "errors.still", statename(s), "ready");  // the last one
    }
    sessioncommand(s, s->cmd.folder, "nosuch.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "errors.none", s->notice, "nosuch.wasm can't be loaded. There is no such file.");
    static Str others[][2] = {
        {"shared.wasm", "shared, for threads"},
        {"object.wasm", "It's an object file. Link it first."},
        {"legacy.wasm", "older kind of exception instructions"},
        {"hello.wasm",  {}},
    };
    for (iz i = 0; i < countof(others); i++) {
        Arena a = t->perm;
        sessionchoose(s, concat(&a, concat(&a, strof(guests), "/"), others[i][0]));
        settle(s);
        b32 is = find(s->notice, others[i][1])>=0;
        expect(t, others[i][0], is ? others[i][1] : s->notice, others[i][1]);
    }
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "errors.good", s->result, "Exited with 0");
    sessionclose(s, 1000);
}

// Another build: the breakpoints are where their lines went, and all that's
// set is there for the next session too.
static void testedits(Test *t)
{
    Arena a = t->perm;
    copyfile(t->room, "edit1", "work", "edit.c");
    copyfile(t->room, "edit1", "work", "edit.wasm");
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/work/edit.wasm", scratch);
    Session *s = start("hello.wasm");
    sessionchoose(s, strof(path));
    settle(s);
    expect(t, "edits.ready", statename(s), "ready");
    breaksclear(s);  // of an earlier test
    sessioncommand(s, s->cmd.folder, "edit.wasm one two");
    toggle(s, "edit.c", "total += triple(i);");
    toggle(s, "edit.c", "static int triple");  // on the next line that has code
    expect(t, "edits.head", istr(&a, s->breaks.len*10 + s->breaks[1].line), "26");
    toggle(s, "edit.c", "static int triple");
    expect(t, "edits.head.off", istr(&a, s->breaks.len), "1");
    toggle(s, "edit.c", "static int triple");
    toggle(s, "edit.c", "first build");
    expect(t, "edits.breaks", istr(&a, s->breaks.len), "3");
    expect(t, "edits.settled", istr(&a, s->breaks[2].stop), "0");
    breakset(s, &s->breaks[1], 0);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "edits.first", place(&a, s), "edit.c:14 main");
    breaktoggle(s, {-1, 0, s->mod->dbg.frames[0].frame.offset});
    expect(t, "edits.insn", istr(&a, s->breaks.len), "4");

    nap(1100);                  // so that its time is another
    copyfile(t->room, "edit2", "work", "edit.c");
    copyfile(t->room, "edit2", "work", "edit.wasm");
    sessiongo(s, GO_OVER);      // the old one still runs, as it was
    settle(s);
    expect(t, "edits.old", place(&a, s), "edit.c:13 main");
    sessionrestart(s);
    settle(s);
    expect(t, "edits.second", place(&a, s), "edit.c:18 main");
    expect(t, "edits.count", istr(&a, s->breaks.len), "3");
    expect(t, "edits.told", istr(&a, find(s->notice, "Another build")>=0), "1");
    expect(t, "edits.off", istr(&a, s->breaks[1].line*10 + s->breaks[1].off), "91");
    expect(t, "edits.output", output(&a, s), "second|");
    sessionclose(s, 1000);

    s = start("hello.wasm");    // as it's begun another day
    sessionchoose(s, strof(path));
    settle(s);
    expect(t, "edits.saved", s->cmd.text, "edit.wasm one two");
    expect(t, "edits.saved.breaks", istr(&a, s->breaks.len), "3");
    expect(t, "edits.saved.off", istr(&a, s->breaks[1].line*10 + s->breaks[1].off), "91");
    expect(t, "edits.recent", s->recent.len ? basename(s->recent[0]) : Str{}, "edit.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "edits.saved.stop", place(&a, s), "edit.c:18 main");
    sessionclose(s, 1000);
}

// What a module's settings have for a key, first.
static Str setting(Session *s, Arena *a, Str module, Str key)
{
    Str t = os_readfile(&os_, a, settingsfile(s, a, module));
    while (t.len) {
        Cut line = cut(t, '\n');
        Cut pair = cut(line.head, '=');
        if (pair.head == key) {
            return pair.tail;
        }
        t = line.tail;
    }
    return {};
}

static void testfolders(Test *t)
{
    Arena a = t->perm;
    // Two modules of one name, in two folders
    Str      one = guestpath(&a, "edit1/edit.wasm");
    Str      two = guestpath(&a, "edit2/edit.wasm");
    Session *s   = start("hello.wasm");
    sessionchoose(s, one);
    settle(s);
    expect(t, "folders.one", s->mod->path, one);
    sessionchoose(s, two);
    settle(s);
    expect(t, "folders.two", s->mod->path, two);
    expect(t, "folders.command", s->cmd.text, "edit.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "folders.run", output(&a, s), "second|total 12|");
    sessionchoose(s, one);
    settle(s);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "folders.again", output(&a, s), "total 9|");

    // The command is edited while its module loads: it isn't this module's
    Str hello = guestpath(&a, "hello.wasm");
    Str loop  = guestpath(&a, "loop.wasm");
    sessioncommand(s, strof(guests), "loop.wasm one");
    sessionopen(s);
    sessioncommand(s, s->cmd.folder, "hello.wasm of another module");
    settle(s);
    expect(t, "folders.late", s->mod->path, loop);
    toggle(s, "loop.c", "main");
    expect(t, "folders.late.own", setting(s, &a, loop, "command"), "loop.wasm one");
    sessioncommand(s, s->cmd.folder, "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz.wasm");
    breaksclear(s);
    expect(t, "folders.later.own", setting(s, &a, loop, "command"), "loop.wasm one");

    // Its folder is gone, which is told if it's to have that. Chosen again,
    // it's as if it never had one
    char dir[1<<10];
    snprintf(dir, sizeof(dir), "%s/gone", scratch);
    mkdir(dir, 0777);
    sessioncommand(s, strof(dir), concat(&a, concat(&a, "-d . \"", hello), "\" x"));
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "folders.there", s->result, "Exited with 0");
    rmdir(dir);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "folders.gone", takehead(s->result, 32), "It couldn't begin: cannot mount ");
    sessionchoose(s, loop);
    settle(s);
    sessionchoose(s, hello);
    settle(s);
    expect(t, "folders.new", s->cmd.folder, strof(guests));
    expect(t, "folders.new.command", s->cmd.text, "hello.wasm");

    // A file that is no module ends nothing, nor does a mistaken command
    sessiongo(s, GO_OVER);
    settle(s);
    sessionchoose(s, guestpath(&a, "edit1/edit.c"));
    settle(s);
    expect(t, "folders.wrong", s->notice, "edit.c isn't a WebAssembly module.");
    expect(t, "folders.wrong.state", statename(s), "stopped");
    sessioncommand(s, s->cmd.folder, "hello.wasm <");
    sessionrestart(s);
    settle(s);
    expect(t, "folders.wrong.command", statename(s), "stopped");
    sessioncommand(s, s->cmd.folder, "hello.wasm");

    // A name that could be an option
    char dash[1<<10];
    snprintf(dash, sizeof(dash), "%s/work/-s.wasm", scratch);
    copyfile(t->room, "", "work", "hello.wasm");
    snprintf(dir, sizeof(dir), "%s/work/hello.wasm", scratch);
    remove(dash);
    rename(dir, dash);
    sessionchoose(s, strof(dash));
    settle(s);
    expect(t, "folders.dash", s->notice, "");
    expect(t, "folders.dash.command", s->cmd.text, "./-s.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "folders.dash.run", s->result, "Exited with 0");

    // One is chosen while another loads, which then can't be
    sessionchoose(s, guestpath(&a, "legacy.wasm"));
    sessionchoose(s, guestpath(&a, "free32.wasm"));
    settle(s);
    expect(t, "folders.next", basename(s->mod->path), "free32.wasm");
    expect(t, "folders.next.notice", s->notice, "");
    sessionclose(s, 1000);
}

// Two modules whose folders' names differ only in case, where that makes two.
static void testcases(Test *t)
{
    Arena    a   = t->perm;
    Str      one = concat(&a, strof(scratch), "/case/edit.wasm");
    Str      two = concat(&a, strof(scratch), "/CASE/edit.wasm");
    Session *s   = start("hello.wasm");
    b32      its = settingsfile(s, &a, one) == settingsfile(s, &a, two);
    expect(t, "cases.path", istr(&a, samepath(one, two)), istr(&a, FOLDPATHS));
    expect(t, "cases.settings", istr(&a, its), istr(&a, FOLDPATHS));
    if (!FOLDPATHS) {
        copyfile(t->room, "edit1", "case", "edit.c");
        copyfile(t->room, "edit1", "case", "edit.wasm");
        copyfile(t->room, "edit2", "CASE", "edit.c");
        copyfile(t->room, "edit2", "CASE", "edit.wasm");
        sessionchoose(s, one);
        settle(s);
        breaksclear(s);  // of an earlier run
        toggle(s, "edit.c", "main");
        sessionchoose(s, two);
        settle(s);
        expect(t, "cases.other", s->mod->path, two);
        expect(t, "cases.other.breaks", istr(&a, s->breaks.len), "0");
        expect(t, "cases.recent", s->recent.len>1 ? s->recent[1] : Str{}, one);
        sessiongo(s, GO_ON);
        settle(s);
        expect(t, "cases.other.run", output(&a, s), "second|total 12|");
        sessionchoose(s, one);
        settle(s);
        expect(t, "cases.breaks", istr(&a, s->breaks.len), "1");
    }
    sessionclose(s, 1000);
}

// What runs is the command as it was when the user said so, whatever they
// make of it meanwhile.
static void testedited(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("");
    sessioncommand(s, s->cmd.folder, "free32.wasm addi32 1 2");
    sessiongo(s, GO_ON);
    sessioncommand(s, s->cmd.folder, "free32.wasm >out");
    settle(s);
    expect(t, "edited.loading", s->result, "addi32 returned 3");
    sessioncommand(s, s->cmd.folder, "free32.wasm useask 5");
    sessiongo(s, GO_ON);
    settle(s);
    sessioncommand(s, s->cmd.folder, "free32.wasm addi32 3 4");
    sessiongo(s, GO_ON);
    settle(s);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "edited.running", s->result, "useask returned 5");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "edited.next", s->result, "addi32 returned 7");

    // In its constructor, before the export is called
    sessioncommand(s, s->cmd.folder, "reactor.wasm check 1");
    sessionopen(s);
    settle(s);
    toggle(s, "reactor.c", "strdup");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "edited.make", istr(&a, s->phase==PHASE_MAKE && s->stop.halt), "1");
    breaksclear(s);
    sessioncommand(s, s->cmd.folder, "hello.wasm 1");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "edited.call", s->result, "check returned 3");
    sessionclose(s, 1000);
}

static void testfirst(Test *t)  // a program's first step
{
    static Str names[] = {"first-O0.wasm", "first-Og.wasm", "first-O2.wasm"};
    for (iz i = 0; i < countof(names); i++) {
        Arena    a = t->perm;
        Session *s = start(names[i]);
        Str      want = textplace(&a, s, "first.cpp", "// main's first line");
        expect(t, concat(&a, names[i], " shows"), front(&a, s), want);
        sessiongo(s, GO_OVER);
        settle(s);
        expect(t, concat(&a, names[i], " step"), place(&a, s), concat(&a, want, " main"));
        expect(t, concat(&a, names[i], " output"), output(&a, s), "");
        sessiongo(s, GO_ON);
        settle(s);
        expect(t, concat(&a, names[i], " end"), s->result, "Exited with 0");
        sessionclose(s, 1000);
    }
}

// It writes faster than the console takes it: the window has its turn all
// the same.
static void testfloods(Test *t)
{
    static Str all[] = {"blocks.wasm 100", "blocks.wasm 4096", "blocks.wasm 1000000"};
    for (iz i = 0; i < countof(all); i++) {
        Arena    a     = t->perm;
        Session *s     = start(all[i]);
        f64      worst = 0;
        f64      end   = msnow() + 300;
        sessiongo(s, GO_ON);
        while (msnow() < end) {
            f64 was = msnow();
            sessionpoll(s);
            worst = msnow()-was>worst ? msnow()-was : worst;
        }
        sessionpause(s);
        expect(t, concat(&a, all[i], " turns"), istr(&a, worst < 100), "1");
        expect(t, concat(&a, all[i], " stops"), states[settle(s)], "stopped");
        expect(t, concat(&a, all[i], " wrote"), istr(&a, s->con.dropped+s->con.lines.len>100), "1");
        sessionclose(s, 1000);
    }
    // One that ends: all of it is there then
    Arena    a = t->perm;
    Session *s = start("blocks.wasm 6400 300");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "floods.end", s->result, "Exited with 0");
    expect(t, "floods.lines", istr(&a, s->con.dropped+s->con.lines.len), "30001");
    sessionclose(s, 1000);
}

static void testasks(Test *t)  // for input, without a wait
{
    Arena    a = t->perm;
    Session *s = start("asks.wasm");
    Buf      b(&t->room);
    for (i32 i = 0; i < 40000; i++) {
        print(&b, "line\n");
    }
    Str text = finish(&b);
    sessiongo(s, GO_ON);
    settle(s, 100);
    sessioninput(s, text);
    sessioneof(s);
    settle(s);
    Str last = conline(&s->con, s->con.lines.len-2);
    expect(t, "asks.terminal", conline(&s->con, 0), "terminal, -1");
    expect(t, "asks.all", last, "200000 bytes");

    // And of a file, which is one to it
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/asks.txt", scratch);
    os_writefile(&os_, a, strof(path), text);
    sessioncommand(s, s->cmd.folder, concat(&a, concat(&a, "asks.wasm <\"", strof(path)), "\""));
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "asks.file", output(&a, s), "file, 200000|200000 bytes|");
    sessionclose(s, 1000);
}

// The variables, or what else shows, with a * for those that changed.
static Str marks(Arena *a, Session *s, i32 kind = VARS_LOCALS)
{
    VarRows *v = sessionvars(s, kind);
    Buf      b(a);
    for (iz i = 0; i < v->rows.len; i++) {
        print(&b, i ? Str(" ") : Str{});
        print(&b, v->rows[i].name);
        print(&b, v->changed[i] ? Str("*=") : Str("="));
        print(&b, rowvalue(&v->rows[i]));
    }
    return finish(&b);
}

static void testmarks(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("marks.wasm");
    i32      f = filenamed(s, "marks.c");
    breaksclear(s);
    toggle(s, "marks.c", "// both change");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "marks.begin", marks(&a, s), "x=1 y=2 f=0 s=0");
    sessiongo(s, GO_INTO);
    settle(s);
    expect(t, "marks.in", place(&a, s), concat(&a, textplace(&a, s, "marks.c", "int t = *a;"), " swap"));
    marks(&a, s);
    sessiongo(s, GO_OUT);
    settle(s);
    Str out = marks(&a, s);
    expect(t, "marks.out", takehead(out, 9), "x*=2 y*=1");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "marks.over", takehead(marks(&a, s), 7), "x=2 y=1");

    // The calls of a recursion are each a call of its own
    sessionrestart(s);
    settle(s);
    breaksclear(s);
    toggle(s, "marks.c", "if (n < 2)");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "marks.fact4", takehead(marks(&a, s), 4), "n=4 ");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "marks.fact3", takehead(marks(&a, s), 4), "n=3 ");

    // The inner of two names, and then the outer, which was so all along
    breaksclear(s);
    sessiongoto(s, {f, parselast(textplace(&a, s, "marks.c", "// the inner one")), 0});
    settle(s);
    expect(t, "marks.inner", marks(&a, s), "x=1 r=0 x=100");
    sessiongoto(s, {f, parselast(textplace(&a, s, "marks.c", "// the outer one")), 0});
    settle(s);
    expect(t, "marks.outer", marks(&a, s), "x=1 r*=201");
    sessionclose(s, 1000);
}

static void testglobals(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("marks.wasm");
    breaksclear(s);
    toggle(s, "marks.c", "peak = x + y");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "globals.again", marks(&a, s, VARS_GLOBALS), "peak=0");
    sessionexpand(s, VARS_GLOBALS, "peak", 1);
    expect(t, "globals.before", marks(&a, s, VARS_GLOBALS), "peak=0");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "globals.after", marks(&a, s, VARS_GLOBALS), "peak*=229");
    sessiongo(s, GO_OVER1);
    settle(s);
    expect(t, "globals.on", statename(s), "stopped");
    expect(t, "globals.same", marks(&a, s, VARS_GLOBALS), "peak=229");
    sessionclose(s, 1000);

    // Those of each source are compared with what they were as it showed last
    s = start("units.wasm");
    breaksclear(s);
    toggle(s, "units.c", "// at first");
    toggle(s, "units.c", "// and then");
    toggle(s, "unit.c",  "// in the other");
    static Str const units[] = {"here=1", "away=10", "here*=2", "away*=11"};
    for (i32 i = 0; i < countof(units); i++) {
        sessiongo(s, GO_ON);
        settle(s);
        expect(t, concat(&a, "globals.unit", istr(&a, i)), marks(&a, s, VARS_GLOBALS), units[i]);
    }
    sessionclose(s, 1000);
}

static void testwatches(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("marks.wasm");
    breaksclear(s);
    watchesclear(s);
    expect(t, "watches.none", marks(&a, s, VARS_WATCHES), "");
    watchadd(s, " x ");
    watchadd(s, "y + 1");
    watchadd(s, "peak");
    expect(t, "watches.blank", istr(&a, watchadd(s, "  ")), "0");
    expect(t, "watches.ready", marks(&a, s, VARS_WATCHES), "x= y + 1= peak=");
    toggle(s, "marks.c", "// both change");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "watches.first", marks(&a, s, VARS_WATCHES), "x=1 y + 1=3 peak=0");
    sessiongo(s, GO_INTO);
    settle(s);
    Str in = marks(&a, s, VARS_WATCHES);
    expect(t, "watches.in", in, "x=there is no x here y + 1=there is no y here peak=0");
    sessiongo(s, GO_OUT);
    settle(s);
    expect(t, "watches.out", marks(&a, s, VARS_WATCHES), "x*=2 y + 1*=2 peak=0");
    sessionhex(s, 1);
    expect(t, "watches.hex", marks(&a, s, VARS_WATCHES), "x=0x2 y + 1=0x2 peak=0x0");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "watches.hexed", marks(&a, s, VARS_WATCHES), "x=0x2 y + 1=0x2 peak=0x0");
    sessionhex(s, 0);
    expect(t, "watches.decimal", marks(&a, s, VARS_WATCHES), "x=2 y + 1=2 peak=0");

    // One in a call that wasn't seen yet has its value at the last stop
    watchesclear(s);
    i32 r = watchadd(s, "n<2");
    i32 n = watchadd(s, "n");
    breaksclear(s);
    toggle(s, "marks.c", "if (n < 2)");
    sessionrestart(s);
    settle(s);
    expect(t, "watches.fact4", marks(&a, s, VARS_WATCHES), "n<2=false n=4");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "watches.fact3", marks(&a, s, VARS_WATCHES), "n<2=false n*=3");
    sessionlook(s, 1);
    expect(t, "watches.up", marks(&a, s, VARS_WATCHES), "n<2=false n=4");
    sessionlook(s, 0);

    // What is no call's own is compared with the last stop, in any call
    Session *app = start("app-O0.wasm");
    breaksclear(app);
    watchesclear(app);
    watchadd(app, "counter");
    toggle(app, "app.cpp", "int t = twice(s)");
    sessiongo(app, GO_ON);
    settle(app);
    expect(t, "watches.shared", marks(&a, app, VARS_WATCHES), "counter=0");
    breaksclear(app);
    toggle(app, "app.cpp", "return n + n");
    sessiongo(app, GO_ON);
    settle(app);
    expect(t, "watches.shared.in", marks(&a, app, VARS_WATCHES), "counter*=1");
    breaksclear(app);
    sessiongo(app, GO_OUT);
    settle(app);
    expect(t, "watches.shared.out", marks(&a, app, VARS_WATCHES), "counter=1");
    watchesclear(app);
    sessionclose(app, 1000);

    // As they are changed
    watchset(s, n, "n*n");
    watchset(s, r, "");
    watchadd(s, "peak");
    expect(t, "watches.edited", marks(&a, s, VARS_WATCHES), "n*n=9 peak=0");
    expect(t, "watches.gone", istr(&a, watchof(s, r)!=0 || watchof(s, n)!=0), "0");
    sessionend(s);
    settle(s);
    expect(t, "watches.over", marks(&a, s, VARS_WATCHES), "n*n= peak=");
    watchadd(s, "a \\ b");
    sessionclose(s, 1000);
    s = start("marks.wasm");
    expect(t, "watches.saved", marks(&a, s, VARS_WATCHES), "n*n= peak= a \\ b=");
    watchset(s, s->watches[2].id, "x/2");
    Session *other = start("marks.wasm");  // while the first is still there
    expect(t, "watches.set", marks(&a, other, VARS_WATCHES), "n*n= peak= x/2=");
    sessionclose(other, 1000);
    watchset(s, s->watches[2].id, "");
    other = start("marks.wasm");
    expect(t, "watches.unset", marks(&a, other, VARS_WATCHES), "n*n= peak=");
    sessionclose(other, 1000);
    sessionchoose(s, "hello.wasm");
    settle(s);
    expect(t, "watches.other", istr(&a, s->watches.len), "0");
    sessionclose(s, 1000);

    // While it goes on they are what they were, and new ones have none yet
    s = start("session-O0.wasm");
    breaksclear(s);
    watchesclear(s);
    watchadd(s, "limit");
    watchadd(s, "nosuch");
    sessiongoto(s, {filenamed(s, "session.cpp"), 57, 0});
    settle(s);
    Str held = marks(&a, s, VARS_WATCHES);
    expect(t, "watches.held", held, "limit=7 nosuch=there is no nosuch here");
    sessiongo(s, GO_ON);
    settleinput(s);
    expect(t, "watches.runs", statename(s), "running");
    watchadd(s, "sum");
    Str runs = marks(&a, s, VARS_WATCHES);
    expect(t, "watches.running", runs, "limit=7 nosuch=there is no nosuch here sum=");
    sessionclose(s, 1000);

    // Only the Locals show at its stops, and at the end they are what they were
    s = start("marks.wasm");
    breaksclear(s);
    watchesclear(s);
    watchadd(s, "x");
    watchadd(s, "peak");
    expect(t, "watches.before", marks(&a, s, VARS_WATCHES), "x= peak=");
    for (i32 i = 0; i < 4; i++) {
        sessiongo(s, GO_OVER);
        settle(s);
        sessionvars(s, VARS_LOCALS);
        if (!i) {
            expect(t, "watches.shown", marks(&a, s, VARS_WATCHES), "x=0 peak=0");
        }
    }
    expect(t, "watches.behind", statename(s), "stopped");
    sessionend(s);
    settle(s);
    expect(t, "watches.after", marks(&a, s, VARS_WATCHES), "x= peak=");
    sessionclose(s, 1000);

    // Those that a stop didn't show have nothing as it goes on from there
    s = start("session-O0.wasm");
    breaksclear(s);
    watchesclear(s);
    watchadd(s, "limit");
    sessiongoto(s, {filenamed(s, "session.cpp"), 57, 0});
    settle(s);
    expect(t, "watches.once", marks(&a, s, VARS_WATCHES), "limit=7");
    Str once = marks(&a, s, VARS_GLOBALS);
    expect(t, "watches.once.globals", istr(&a, once.len>0), "1");
    for (i32 i = 0; i < 2; i++) {
        sessiongo(s, GO_OVER);
        settle(s);
        sessionvars(s, VARS_LOCALS);
    }
    sessiongo(s, GO_ON);
    settleinput(s);
    expect(t, "watches.unseen", marks(&a, s, VARS_WATCHES), "limit=");
    expect(t, "watches.unseen.globals", marks(&a, s, VARS_GLOBALS), "");
    sessionclose(s, 1000);

    // Those of before there is any module stay, but for what it has already
    copyfile(a, ".", "work", "marks.wasm");
    os_.folder = strof(scratch);
    for (i32 i = 0; i < 2; i++) {
        s = newsession(&os_);
        watchadd(s, "x + y");
        sessionchoose(s, concat(&a, strof(scratch), "/work/marks.wasm"));
        settle(s);
        expect(t, "watches.early", marks(&a, s, VARS_WATCHES), "x + y=");
        sessionclose(s, 1000);
    }
}

static void testviews(Test *t)  // the user's rules for values, which they edit
{
    static Str const rule = "# Ours\nRing<*>\n    each[count] items[(head + $i)%$1]\n";
    static Str const bare = "{items={10, 11, 12, 13}, head=3, count=3}";
    Arena a = t->perm;
    char  path[1<<10];
    char  views[1<<10];
    snprintf(path, sizeof(path), "%s/work/mine32.wasm", scratch);
    snprintf(views, sizeof(views), "%s/types.views", scratch);
    remove(views);
    copyfile(t->room, ".", "work", "mine32.wasm");
    Session *s = start("hello.wasm");
    sessionchoose(s, strof(path));
    settle(s);
    breaksclear(s);
    toggle(s, "mine.cpp", "stop(n);");
    sessioncommand(s, s->cmd.folder, "mine32.wasm run 5");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "views.none", variable(&a, s, "ring"), bare);
    expect(t, "views.rows", istr(&a, find(marks(&a, s), "ring={items=")>=0), "1");

    os_writefile(s->os, a, strof(views), rule);
    expect(t, "views.later", variable(&a, s, "ring"), bare);
    sessionviews(s);
    expect(t, "views.above", variable(&a, s, "ring"), "[3] {13, 10, 11}");
    expect(t, "views.anew", istr(&a, find(marks(&a, s), "ring=[3] {13, 10, 11}")>=0), "1");
    expect(t, "views.quiet", s->notice, "");

    os_writefile(s->os, a, strof(views), "Ring<*>\n    frobnicate items\n");
    sessionviews(s);
    expect(t, "views.bad", variable(&a, s, "ring"), bare);
    expect(t, "views.why", istr(&a, find(s->notice, "/types.views:2: ")>0), "1");
    os_writefile(s->os, a, strof(views), rule);
    sessionviews(s);
    expect(t, "views.again", variable(&a, s, "ring"), "[3] {13, 10, 11}");
    expect(t, "views.good", s->notice, "");

    // However far above the module it is
    static char const folder[] = "work/a/b/c/d/e/f/g/h/i/j";
    char deep[1<<10];
    snprintf(deep, sizeof(deep), "%s/%s/mine32.wasm", scratch, folder);
    copyfile(t->room, ".", folder, "mine32.wasm");
    Session *far = start("hello.wasm");
    sessionchoose(far, strof(deep));
    settle(far);
    expect(t, "views.far", far->mod->views, strof(views));
    sessionclose(far, 1000);

    // To show in another way is no change
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "views.next", istr(&a, find(marks(&a, s), "ring=[3]")>=0), "1");
    remove(views);
    sessionviews(s);
    expect(t, "views.unmarked", istr(&a, find(marks(&a, s), "ring={items=")>=0), "1");

    // As some editors write it, and while one has it
    Str marked = concat(&a, "\xef\xbb\xbf", cuthead(rule, 7));
    os_writefile(s->os, a, strof(views), marked);
    held = strof(views);
    sessionviews(s);
    expect(t, "views.held", istr(&a, find(s->notice, "can't be read")>0), "1");
    held = {};
    sessionviews(s);
    expect(t, "views.bom", variable(&a, s, "ring"), "[3] {13, 10, 11}");
    os_writefile(s->os, a, strof(views), rule);

    // It's read as the module is, and as it begins
    sessionclose(s, 1000);
    s = start("hello.wasm");
    sessionchoose(s, strof(path));
    settle(s);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "views.loaded", variable(&a, s, "ring"), "[3] {13, 10, 11}");
    sessionend(s);
    settle(s);
    remove(views);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "views.removed", variable(&a, s, "ring"), bare);

    // Edited while it runs, it's read at the next stop
    snprintf(path, sizeof(path), "%s/work/session-O0.wasm", scratch);
    copyfile(t->room, ".", "work", "session-O0.wasm");
    sessionchoose(s, strof(path));
    settle(s);
    breaksclear(s);
    sessiongo(s, GO_ON);
    settleinput(s);
    toggle(s, "session.cpp", "int a = scale(v.x");
    os_writefile(s->os, a, strof(views), "Vec\n    say point {x}/{y}\n");
    sessionviews(s);
    sessioninput(s, "3\n");
    settle(s);
    expect(t, "views.late", variable(&a, s, "v"), "point 0/0");

    // The user's come before the library's
    snprintf(path, sizeof(path), "%s/work/app-O0.wasm", scratch);
    copyfile(t->room, ".", "work", "app-O0.wasm");
    os_writefile(s->os, a, strof(views), "string say mine\n");
    sessionchoose(s, strof(path));
    settle(s);
    breaksclear(s);
    toggle(s, "app.cpp", "printf(\"%d %d %d %d %d %s\\n\"");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "views.typedef", variable(&a, s, "text"), "mine");
    expect(t, "views.library", variable(&a, s, "list"), "[3] {3, 2, 1}");
    os_writefile(s->os, a, strof(views), "std::basic_string<*> say mine too\n");
    sessionviews(s);
    expect(t, "views.first", variable(&a, s, "text"), "mine too");
    sessionclose(s, 1000);
    remove(views);
}

static void testasked(Test *t)  // whether it's for the user to say what to call
{
    Arena    a = t->perm;
    Session *s = start("free32.wasm");
    s->asks = 1;
    i64 n = s->asked;
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "asked.none", istr(&a, s->asked-n), "1");
    // While that is loaded, the command becomes another
    sessioncommand(s, strof(guests), "bytes32.wasm");
    sessiongo(s, GO_ON);
    sessioncommand(s, strof(guests), "bytes32.wasm sum abc 3");
    settle(s);
    expect(t, "asked.edited", istr(&a, s->asked-n), "1");
    sessionclose(s, 1000);
}

static void testcalls(Test *t)  // what a command has an export be called with
{
    static struct { Str command; Str call; Str other; } const all[] = {
        {"lib.wasm",                    "",             "lib.wasm f 1"},
        {"-d . lib.wasm add 1 2",       "add 1 2",      "-d . lib.wasm f 1"},
        {"lib.wasm <in.txt",            "",             "lib.wasm f 1 <in.txt"},
        {"<in.txt lib.wasm a",          "a",            "<in.txt lib.wasm f 1"},
        {"lib.wasm add < in.txt 1 2",   "add 1 2",      "lib.wasm f 1 < in.txt"},
        {"\"my lib.wasm\" g \"a b\" ", "g \"a b\"", "\"my lib.wasm\" f 1"},
        {"-e A=\"1 2\" -- -x.wasm b",   "b",            "-e A=\"1 2\" -- -x.wasm f 1"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena   a = t->perm;
        Command c = commandparse(&a, "C:/x", all[i].command);
        expect(t, "calls.parse", c.err, "");
        if (!c.err.len) {
            expect(t, "calls.is", commandcall(&a, &c), all[i].call);
            expect(t, "calls.other", commandcalling(&a, &c, "f 1"), all[i].other);
        }
    }
    Arena   a = t->perm;
    Command c = commandparse(&a, "C:/x", "lib.wasm <in.txt");
    expect(t, "calls.open", commandcalling(&a, &c, "f \"1 2\\"), "lib.wasm f \"1 2\\\\\" <in.txt");
}

static void testagain(Test *t)  // a breakpoint on one of the lines that are alike
{
    Arena a = t->perm;
    char  path[1<<10];
    snprintf(path, sizeof(path), "%s/work/again.wasm", scratch);
    copyfile(t->room, "again1", "work", "again.c");
    copyfile(t->room, "again1", "work", "again.wasm");
    Session *s = start("hello.wasm");
    sessionchoose(s, strof(path));
    settle(s);
    breaksclear(s);
    toggle(s, "again.c", "seven", 1);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "again.first", variable(&a, s, "i"), "7");
    nap(1100);
    copyfile(t->room, "again2", "work", "again.c");
    copyfile(t->room, "again2", "work", "again.wasm");
    sessionrestart(s);
    settle(s);
    expect(t, "again.second", variable(&a, s, "i"), "7");
    expect(t, "again.place", place(&a, s), "again.c:21 main");
    sessionclose(s, 1000);

    copyfile(t->room, "again1", "work", "again.c");  // and back, another day
    copyfile(t->room, "again1", "work", "again.wasm");
    s = start("hello.wasm");
    sessionchoose(s, strof(path));
    settle(s);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "again.saved", place(&a, s), "again.c:17 main");
    sessionclose(s, 1000);
}

static void testgoals(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("session-O0.wasm x");
    i32      f = filenamed(s, "session.cpp");
    breaksclear(s);
    sessiongoto(s, {f, 60, 0});  // before it runs
    settle(s);
    expect(t, "goals.line", place(&a, s), "session.cpp:60 main");
    i64 at = sessionframe(s)->at;
    sessionend(s);
    settle(s);
    sessiongoto(s, {f, 100000, 0});
    settle(s);
    expect(t, "goals.nocode", s->notice, "There is no code on that line, nor soon after it.");
    expect(t, "goals.nocode.state", statename(s), "ready");
    expect(t, "goals.nocode.output", output(&a, s), "");
    sessiongoto(s, {-1, 0, at});
    settle(s);
    expect(t, "goals.insn", istr(&a, sessionframe(s)->at==at), "1");
    sessiongoto(s, {f, 100000, 0});  // stopped, it stays there
    settle(s);
    expect(t, "goals.stay", istr(&a, s->stop.halt && sessionframe(s)->at==at), "1");
    sessionend(s);
    settle(s);

    // One that couldn't begin leaves none behind
    sessioncommand(s, s->cmd.folder, "session-O0.wasm x <nosuch.txt");
    sessiongoto(s, {f, 60, 0});
    settle(s);
    expect(t, "goals.nofile", takehead(s->result, 31), "It couldn't begin: cannot read ");
    sessioncommand(s, s->cmd.folder, "session-O0.wasm x");
    sessiongo(s, GO_ON);
    expect(t, "goals.none", settleinput(s)==AT_STOPPED ? place(&a, s) : statename(s), "running");

    // The frame that a stop shows first, whichever the user looks at then
    sessionend(s);
    settle(s);
    toggle(s, "session.cpp", "int r = n * by;");
    sessiongo(s, GO_ON);
    settle(s);
    sessionlook(s, 2);
    expect(t, "goals.up", place(&a, s), "session.cpp:56 main");
    sessionlook(s, s->stop.first);
    expect(t, "goals.first", place(&a, s), "session.cpp:11 scale");
    breaksclear(s);
    sessionclose(s, 1000);
}

static Source sourceof(Arena *a, Str text)  // as modulesource has it, but for the colors
{
    Source s = {};
    s.text  = text;
    s.start = push(a, s.start, 0);
    for (iz i = 0; i < text.len; i++) {
        if (text[i] == '\n') {
            s.start = push(a, s.start, (i32)i+1);
        }
    }
    s.start = push(a, s.start, (i32)text.len+1);
    return s;
}

// Lines are followed through edits, though many are alike.
static void testmoves(Test *t)
{
    static struct { Str was; Str is; i32 line; i32 lo; i32 hi; } all[] = {
        {"a\nb\nc",             "a\nb\nc",                 2, 2, 2},
        {"a\nb\nc",             "x\na\nb\nc",              2, 3, 3},
        {"a\nb\nc",             "a\nc",                    2, 2, 1},
        {"a\nb\nc",             "a\nB\nc",                 2, 2, 2},
        {"a\nb\nc",             "a\nB\nB2\nc",             2, 2, 3},
        {"f\nr\n}\ng\nr\n}",    "f\nr\n}\ng\nn\nn\nn\nn\nr\n}",  5, 9, 9},
        {"f\nr\n}\ng\nr\n}",    "h\nr\n}\nf\nr\n}\ng\nn\nr\n}",  5, 9, 9},
        {"f\nr\n}\ng\nr\n}",    "h\nr\n}\nf\nr\n}\ng\nn\nr\n}",  2, 5, 5},
        {"f\nr\n}\ng\nr\n}\nk", "f\nr\n}\nk",             5, 4, 3},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena    a   = t->perm;
        Source   was = sourceof(&a, all[i].was);
        Source   is  = sourceof(&a, all[i].is);
        LineSpan r   = linemoved(&was, &is, all[i].line, t->room);
        i32      n   = r.lo>r.hi ? 0 : r.lo*100 + r.hi;
        i32      m   = all[i].lo>all[i].hi ? 0 : all[i].lo*100 + all[i].hi;
        expect(t, concat(&a, "moves.", istr(&a, i)), istr(&a, n), istr(&a, m));
    }

    // Any number of edits, each of lines that are nowhere else: every line
    // that has no other like it is found
    u64 rng = 1;
    i32 bad = 0;
    for (i32 n = 0; n < 2000; n++) {
        Arena a = t->perm;
        Buf   b(&a, 1<<14);
        Buf   c(&a, 1<<14);
        i32   to[64]  = {};
        i32   lines   = 0;
        i32   fresh   = 0;
        i32   often   = 1 + (i32)((rng>>33) % 10);
        for (i32 i = 0; i < 60; i++) {
            rng = rng*0x3243f6a8885a308d + 1;
            b32 same = (rng>>33)%3 == 0;  // as many others
            Str line = same ? Str("return r;") : concat(&a, "line ", istr(&a, i));
            print(&b, line);
            print(&b, "\n");
            rng = rng*0x3243f6a8885a308d + 1;
            for (i32 k = (i32)((rng>>40)%5); (rng>>33)%20<(u64)often && k; k--) {
                print(&c, "new ");
                print(&c, (i64)fresh++);
                print(&c, "\n");
                lines++;
            }
            rng = rng*0x3243f6a8885a308d + 1;
            if ((rng>>33)%20 >= (u64)often/2) {
                print(&c, line);
                print(&c, "\n");
                to[i] = same ? -1 : ++lines;
                lines += same;
            }
        }
        Source was = sourceof(&a, finish(&b));
        Source is  = sourceof(&a, finish(&c));
        for (i32 i = 0; i < 60; i++) {
            LineSpan r = linemoved(&was, &is, i+1, t->room);
            b32 inside = r.lo>=1 && r.hi<=sourcelines(&is);
            bad += !inside || (to[i]>0 && (r.lo!=to[i] || r.hi!=to[i]));
        }
    }
    expect(t, "moves.random", istr(&t->perm, bad), "0");
}

// The first of two modules that are chosen one right after the other, with a
// command of its own. Neither's becomes the other's. The second's loading
// begins before the first's thread is done with ringing.
static void testhurry(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("free32.wasm addi32 1 2");
    Str      free32 = clone(&a, s->mod->path);
    sessionclose(s, 1000);
    s = start("loop.wasm");
    __atomic_store_n(&late, 100, __ATOMIC_RELAXED);
    sessionchoose(s, free32);
    sessionchoose(s, guestpath(&a, "echo.wasm"));
    settle(s);
    __atomic_store_n(&late, 0, __ATOMIC_RELAXED);
    expect(t, "hurry.module", basename(s->mod->path), "echo.wasm");
    expect(t, "hurry.command", takehead(s->cmd.text, 9), "echo.wasm");
    expect(t, "hurry.saved", setting(s, &a, free32, "command"), "free32.wasm addi32 1 2");
    sessionclose(s, 1000);

    // Named alone, and run at once: by its last command
    s = newsession(&os_);
    sessioncommand(s, strof(guests), "free32.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "hurry.alone", s->result, "addi32 returned 3");
    expect(t, "hurry.alone.command", s->cmd.text, "free32.wasm addi32 1 2");
    sessionclose(s, 1000);
}

// Settings that can't be read for a while aren't taken for none.
static void testheld(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("marks.wasm");
    breaksclear(s);
    toggle(s, "marks.c", "int t = *a;");
    Str file = settingsfile(s, &a, s->mod->path);
    sessionclose(s, 1000);
    held = file;
    s    = start("marks.wasm");
    expect(t, "held.none", istr(&a, s->breaks.len), "0");
    toggle(s, "marks.c", "// the inner one");
    held = {};
    expect(t, "held.kept", istr(&a, find(os_readfile(&os_, &a, file, I64MAX), "text=int t = *a;")>=0),
           "1");
    for (f64 end = msnow()+3000; s->unread && msnow()<end;) {
        nap(20);
        sessiontick(s, os_ticks(s->os));
    }
    expect(t, "held.read", istr(&a, s->breaks.len), "2");
    Str now = os_readfile(&os_, &a, file, I64MAX);
    expect(t, "held.both", istr(&a, find(now, "int t = *a;")>=0 && find(now, "the inner one")>=0),
           "1");
    breaksclear(s);
    sessionclose(s, 1000);

    // Which throws stop it is as it was, or as the user has chosen since, also
    // if that's what it is at first
    for (i32 i = 0; i < 2; i++) {
        s = start("marks.wasm");
        sessionthrows(s, THROWS_ALL);
        sessionclose(s, 1000);
        held = file;
        s = start("marks.wasm");
        if (i) {
            sessionthrows(s, THROWS_NONE);
            sessionthrows(s, THROWS_UNCAUGHT);
        }
        held = {};
        for (f64 end = msnow()+3000; s->unread && msnow()<end;) {
            nap(20);
            sessiontick(s, os_ticks(s->os));
        }
        Str want = istr(&a, i ? THROWS_UNCAUGHT : THROWS_ALL);
        expect(t, "held.throws", istr(&a, s->throws), want);
        expect(t, "held.throws.run", istr(&a, s->mod->run.throws), want);
        sessionthrows(s, THROWS_UNCAUGHT);
        sessionclose(s, 1000);
    }

    held = file;  // for good: it's told, and nothing is written over it
    s    = start("marks.wasm");
    for (f64 end = msnow()+4000; !s->notice.len && msnow()<end;) {
        nap(20);
        sessiontick(s, os_ticks(s->os));
    }
    expect(t, "held.told", istr(&a, find(s->notice, "can't be read, and won't be saved")>=0), "1");
    toggle(s, "marks.c", "int t = *a;");
    held = {};
    now  = os_readfile(&os_, &a, file, I64MAX);
    expect(t, "held.safe", istr(&a, find(now, "int t = *a;")), "-1");
    sessionclose(s, 1000);
}

// What is asked for at a moment when something else is under way.
static void testamid(Test *t)
{
    // An answer for good is taken back as it runs: the next run asks again
    Arena    a = t->perm;
    Session *s = start("asker.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    sessionanswer(s, "3", 1);
    sessiongo(s, GO_ON);
    settleinput(s);
    expect(t, "amid.answer", output(&a, s), "sum 18|");
    answerremove(s, s->answers[0].id);
    sessioneof(s);
    settle(s);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "amid.asks", istr(&a, s->stop.halt==HALT_IMPORT), "1");
    sessionend(s);
    settle(s);

    // A goal that was given up for one without code stops nothing later
    i32 f = filenamed(s, "asker.c");
    sessiongoto(s, {f, parselast(textplace(&a, s, "asker.c", "// the goal")), 0});
    settle(s);
    sessiongoto(s, {f, 100000, 0});
    settle(s);
    expect(t, "amid.goal", s->notice, "There is no code on that line, nor soon after it.");
    sessionanswer(s, "1", 1);
    sessiongo(s, GO_ON);
    settleinput(s);
    expect(t, "amid.goal.gone", statename(s), "running");
    answerremove(s, s->answers[0].id);
    sessionend(s);
    settle(s);
    sessionclose(s, 1000);

    // A pause as the instance has just been made is for what comes then
    s = start("free32.wasm spin");
    sessiongo(s, GO_ON);
    sessionpause(s);
    settle(s);
    expect(t, "amid.pause", istr(&a, endswith(place(&a, s), " spin")), "1");
    sessionend(s);
    settle(s);
    sessionclose(s, 1000);

    // A step that begins it is over at a stop on the way
    s = start("reactor.wasm check 1");
    breaksclear(s);
    toggle(s, "reactor.c", "strdup");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "amid.first", istr(&a, s->stop.halt==HALT_BREAK), "1");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "amid.first.on", statename(s), "ready");
    breaksclear(s);
    sessionclose(s, 1000);
}

static i32 stopsof(Session *s)  // how often a run stops
{
    i32 n = 0;
    sessiongo(s, GO_ON);
    for (; settle(s)==AT_STOPPED && n<100; n++) {
        sessiongo(s, GO_ON);
    }
    return n;
}

// The lines of a library's, which breakpoints have by instruction, and places
// to run to that are no lines of code or have a breakpoint that is off.
// Run, and count its stops in calls of a function: each is to be in the first
// frame. -1 for another stop.
static i32 callsof(Session *s, Str name)
{
    i32 r = 0;
    sessiongo(s, GO_ON);
    settle(s);
    for (; statename(s)=="stopped" && r>=0 && r<1000; r++) {
        if (s->stop.first || s->stop.names[0]!=name) {
            printf("    in %.*s\n", (int)s->stop.names[0].len, s->stop.names[0].cdata);
            r = -2;
        }
        sessiongo(s, GO_ON);
        settle(s);
    }
    sessionend(s);
    settle(s);
    return r;
}

// A breakpoint on a function stops each of its calls once, inlined or not,
// though it begins with a loop. The guest counts those itself.
static void testfunctions(Test *t)
{
    static struct { Str name; i32 count; } const all[] = {
        {"turns", 0},             {"whiles", 1},              {"endless", 2},
        {"geo::area", 3},         {"geo::Shape::Shape", 4},   {"geo::Shape::sides", 5},
        {"geo::Square::sides", 6}, {"geo::Shape::grow", 7},   {"twice", 8},
        {"outer", 9},             {"fall", 11},               {"sum", 12},
    };
    static char const *const levels[] = {"O0", "Og", "O1", "O2", "O3", "Os", "lto"};
    for (iz k = 0; k < countof(levels); k++) {
        Arena a = t->perm;
        char  name[64];
        snprintf(name, sizeof(name), "funcs-%s.wasm", levels[k]);
        Session *s = start(strof(name));
        breaksclear(s);
        sessiongo(s, GO_ON);
        settle(s);
        Str counts = clone(&a, conline(&s->con, 1));
        for (iz i = 0; i < countof(all); i++) {
            Arena b    = a;
            Str   want = counts;
            if (i==8 && !strcmp(levels[k], "lto")) {
                continue;  // twice: two of its calls became one
            }
            for (i32 n = 0; n < all[i].count; n++) {
                want = cut(want, ' ').tail;
            }
            breaksclear(s);
            breakfunction(s, all[i].name);
            i32 n = callsof(s, fnbase(all[i].name));
            snprintf(name, sizeof(name), "functions.%s.%.*s", levels[k],
                     (int)all[i].name.len, all[i].name.cdata);
            expect(t, strof(name), istr(&b, n), cut(want, ' ').head);
        }
        breaksclear(s);
        sessionclose(s, 1000);
    }

    // Past the prologue, where its parameters are set, each with its own count
    Arena    a = t->perm;
    Session *s = start("funcs-O0.wasm");
    breakfunction(s, "fall");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "functions.at", place(&a, s), concat(&a, textplace(&a, s, "funcs.cpp", "counts[11]++;"),
                                                   " fall"));
    expect(t, "functions.param", variable(&a, s, "n"), "6");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "functions.again", variable(&a, s, "n"), "5");
    sessiongo(s, GO_OUT);       // stops in the next call on the way
    settle(s);
    expect(t, "functions.out", variable(&a, s, "n"), "4");
    breakset(s, &s->breaks[0], 0);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "functions.off", s->result, "Exited with 0");

    // Set again it's the same one, on. One set as the guest is stopped works
    breakfunction(s, "fall");
    expect(t, "functions.one", istr(&a, s->breaks.len*10 + s->breaks[0].off), "10");
    sessiongo(s, GO_ON);
    settle(s);
    breaksclear(s);
    breakfunction(s, "printf");  // which has no debug info, and is stopped in
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "functions.libc", s->stop.names.len && !s->stop.first ? s->stop.names[0] : Str{},
           "printf");
    sessionend(s);
    settle(s);
    breakfunction(s, "nosuch");
    expect(t, "functions.none", istr(&a, s->breaks[1].points.len), "0");
    sessionclose(s, 1000);

    // As it's begun another day
    s = start("funcs-O0.wasm");
    expect(t, "functions.saved", istr(&a, s->breaks.len), "2");
    expect(t, "functions.name", s->breaks.len ? s->breaks[0].func : Str{}, "printf");
    expect(t, "functions.finds", istr(&a, s->breaks.len ? s->breaks[0].points.len : -1), "1");
    breaksclear(s);
    sessionclose(s, 1000);

    // In another build of the module
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/work/edit.wasm", scratch);
    copyfile(t->room, "edit1", "work", "edit.c");
    copyfile(t->room, "edit1", "work", "edit.wasm");
    s = start("hello.wasm");
    sessionchoose(s, strof(path));
    settle(s);
    breaksclear(s);
    breakfunction(s, "triple");
    expect(t, "functions.first", istr(&a, s->breaks[0].points.len), "1");
    i64 was = s->breaks[0].points.len ? s->breaks[0].points[0].at : 0;
    nap(1100);                  // so that its time is another
    copyfile(t->room, "edit2", "work", "edit.c");
    copyfile(t->room, "edit2", "work", "edit.wasm");
    sessionrestart(s);
    settle(s);
    expect(t, "functions.built", sessionframe(s) ? sessionframe(s)->name : Str{}, "triple");
    b32 is = s->breaks[0].points.len && s->breaks[0].points[0].at!=was;
    expect(t, "functions.moved", istr(&a, is), "1");
    breaksclear(s);
    sessionclose(s, 1000);
}

static void testlibrary(Test *t)
{
    static struct { Str line; Str stops; } lines[] = {
        {"while (n > 0) {",  "4"}, {"n--;", "3"}, {"n++;", "5"}, {"} while (n < 5);", "5"},
    };
    Arena    a = t->perm;
    Session *s = start("visits-O0.wasm");
    i32      f = filenamed(s, "shelf.h");
    expect(t, "library.own", istr(&a, s->mod->dbg.src.files[f].own), "0");
    for (iz i = 0; i < countof(lines); i++) {
        breaksclear(s);
        toggle(s, "shelf.h", lines[i].line);
        expect(t, lines[i].line, istr(&a, stopsof(s)), lines[i].stops);
    }
    breaksclear(s);

    // To where there is a breakpoint that is off
    toggle(s, "shelf.h", "n++;");
    breakset(s, &s->breaks[0], 0);
    Str at = textplace(&a, s, "shelf.h", "n++;");
    sessiongoto(s, {f, parselast(at), 0});
    settle(s);
    expect(t, "library.off", takehead(place(&a, s), at.len), at);
    sessionend(s);
    settle(s);
    expect(t, "library.off.again", istr(&a, stopsof(s)), "0");
    breaksclear(s);

    // To an else, which only ends the arm before it, and to a function's head
    f = filenamed(s, "visits.cpp");
    static struct { Str from; i32 more; Str at; } tos[] = {
        {"puts(\"none\");",               -1, "puts(\"none\");"},
        {"static int count(int k)",       0, "int r = 1;"},
    };
    for (iz i = 0; i < countof(tos); i++) {
        sessiongoto(s, {f, parselast(textplace(&a, s, "visits.cpp", tos[i].from))+tos[i].more, 0});
        settle(s);
        at = textplace(&a, s, "visits.cpp", tos[i].at);
        expect(t, tos[i].from, takehead(place(&a, s), at.len), at);
        sessionend(s);
        settle(s);
    }
    sessionclose(s, 1000);
}

static void teststyle(Test *t)  // values of the user's own kinds of string
{
    Arena    a = t->perm;
    Session *s = start("style.wasm run 2");
    sessiongoto(s, {filenamed(s, "style.cpp"), parselast(textplace(&a, s, "style.cpp",
                                                                   "// the end")), 0});
    settle(s);
    expect(t, "style.text",  variable(&a, s, "text"),  "\"one,two,three\"");
    expect(t, "style.head",  variable(&a, s, "head"),  "\"one\"");
    expect(t, "style.plain", variable(&a, s, "plain"), "\"two\"");
    expect(t, "style.val",   variable(&a, s, "(top)->val"), "\"one\"");
    sessionclose(s, 1000);
}

// A trap that clang merged with others is on no line, not on that of other
// code. One that wasn't is on its own, without a frame for why it is there.
static void testtraps(Test *t)
{
    static struct { Str command; Str at; b32 told; } all[] = {
        {"traps.wasm run 9",       "",                         1},
        {"traps.wasm apart -1",    "// the one",               0},
        {"traps.wasm undefined 10", "while (n > 9) __builtin", 0},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena    a = t->perm;
        Session *s = start(all[i].command);
        sessiongo(s, GO_ON);
        settle(s);
        Str want = all[i].at.len ? textplace(&a, s, "traps.c", all[i].at) : Str{};
        Str is   = place(&a, s);
        expect(t, all[i].command, takehead(is, want.len ? want.len : 2), want.len ? want : "0x");
        expect(t, all[i].command, istr(&a, s->stop.frames.len), "1");
        expect(t, all[i].command, istr(&a, s->notice.len>0), istr(&a, all[i].told));
        sessionclose(s, 1000);
    }
}

static Str throwslist(Arena *a, Session *s)  // each with how often it was
{
    Buf b(a);
    for (iz i = 0; i < s->thrown->len; i++) {
        RunThrown *e = s->thrown->sorted[i];
        print(&b, i ? Str("|") : Str{});
        printthrown(&b, &e->what);
        print(&b, " x");
        print(&b, e->count);
    }
    return finish(&b);
}

static Str throwslast(Arena *a, Session *s)  // and what takes it
{
    Buf b(a);
    if (s->thrown->last) {
        printthrown(&b, &s->thrown->last->what);
        print(&b, " | ");
        printtaker(&b, &s->mod->dbg.src, &s->thrown->last->what);
    }
    return finish(&b);
}

static b32 throwsuntold(Session *s)  // a throw is yet to be looked at
{
    guestlock(s->mod->guest);
    b32 r = s->mod->run.thrown->told;
    guestunlock(s->mod->guest);
    return r;
}

static Str throwstaker(Arena *a, Session *s)  // the frame that is marked, and how
{
    iz i = s->stop.taker;
    return i<0 ? Str("none") : concat(a, concat(a, s->stop.names[i], " "), s->stop.takes);
}

static void testthrows(Test *t)  // which stop it, what is told of them, and their list
{
    static Str const far = "std::out_of_range \"too far\"";
    Arena    a = t->perm;
    Session *s = start("session-O0.wasm x");
    breaksclear(s);
    sessionthrows(s, THROWS_UNCAUGHT);
    sessiongo(s, GO_ON);
    settleinput(s);
    expect(t, "throws.caught", throwslist(&a, s), concat(&a, far, " x1"));
    sessioninput(s, "300\n");
    settle(s);
    Str at = textplace(&a, s, "session.cpp", "throw std::out_of_range");
    expect(t, "throws.uncaught", takehead(place(&a, s), at.len), at);
    expect(t, "throws.did", s->stop.did, "threw std::out_of_range \"too far\", which nothing will catch");
    expect(t, "throws.taker", throwstaker(&a, s), "none");
    expect(t, "throws.list", throwslist(&a, s), concat(&a, concat(&a, far, " x1|"), concat(&a, far, " x1")));
    expect(t, "throws.last", istr(&a, s->thrown->last==s->thrown->sorted[1]), "1");
    i64 run = s->thrown->run;
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "throws.over", s->result, "It threw std::out_of_range \"too far\", which nothing caught");
    expect(t, "throws.kept", istr(&a, s->thrown->len), "2");

    // All, which is chosen as it runs, and is saved
    sessiongo(s, GO_ON);
    settleinput(s);
    expect(t, "throws.anew", throwslist(&a, s), concat(&a, far, " x1"));
    expect(t, "throws.run", istr(&a, s->thrown->run!=run), "1");
    sessionend(s);
    settle(s);
    sessionthrows(s, THROWS_ALL);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "throws.all", takehead(s->stop.did, 55),
           "threw std::out_of_range \"too far\", to be caught at sess");
    Str line = textplace(&a, s, "session.cpp", "catch (std::out_of_range &)");
    Str want = concat(&a, "guarded takes it at line ", taketail(line, line.len-find(line, ":")-1));
    expect(t, "throws.all.taker", takehead(throwstaker(&a, s), want.len), want);
    // A step over the throw goes to its handler, and no further
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "throws.step", place(&a, s), concat(&a, line, " guarded"));
    expect(t, "throws.step.did", s->stop.did, "");
    expect(t, "throws.step.taker", throwstaker(&a, s), "none");
    // From here on, at none, not even at one that ends it
    sessionthrows(s, THROWS_NONE);
    sessiongo(s, GO_ON);
    settleinput(s);
    sessioninput(s, "300\n");
    settle(s);
    expect(t, "throws.none", s->result, "It threw std::out_of_range \"too far\", which nothing caught");
    sessionthrows(s, THROWS_ALL);

    // Another module has its own list and choice
    char path[1<<10];
    snprintf(path, sizeof(path), "%s/jumps-O0.wasm", guests);
    sessionchoose(s, strof(path));
    settle(s);
    expect(t, "throws.other", istr(&a, s->throws), istr(&a, THROWS_UNCAUGHT));
    expect(t, "throws.other.list", throwslist(&a, s), "");
    sessioncommand(s, s->cmd.folder, "jumps-O0.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "throws.jumps", throwslist(&a, s), "longjmp 5 x1|longjmp 7 x1|longjmp 7 x1|"
           "longjmp 1 x1|longjmp 1 x1|longjmp 2 x1|longjmp 3 x1|longjmp 1 x1|longjmp 2 x1|"
           "longjmp 1 x1|longjmp 1 x1|longjmp 1 x1");
    snprintf(path, sizeof(path), "%s/session-O0.wasm", guests);
    sessionchoose(s, strof(path));
    settle(s);
    expect(t, "throws.saved", istr(&a, s->throws), istr(&a, THROWS_ALL));
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "throws.saved.stop", istr(&a, startswith(s->stop.did, "threw")), "1");
    sessionend(s);
    settle(s);
    sessionthrows(s, THROWS_UNCAUGHT);
    sessionclose(s, 1000);

    // Without end, as fast as it can: it's told of all the same, and can stop
    s = start("spins.wasm");
    sessionthrows(s, THROWS_NONE);
    sessiongo(s, GO_ON);
    for (f64 end = msnow()+5000; msnow()<end && (!s->thrown->last || s->thrown->last->count<1000);) {
        await(s, 50);
    }
    expect(t, "throws.spins", istr(&a, s->thrown->len), "1");
    expect(t, "throws.spins.count", istr(&a, s->thrown->last && s->thrown->last->count>=1000), "1");
    i32 rung = 0;
    for (i32 i = 0; i < 4; i++) {  // it's told of more, each time that it has looked
        sessionpoll(s);
        rung += waitfor(&s->os->changed, 2000);
    }
    expect(t, "throws.spins.told", istr(&a, rung), "4");
    sessionpause(s);
    settle(s);
    expect(t, "throws.spins.pause", statename(s), "stopped");
    i64 n = s->thrown->n;
    sessionpoll(s);
    expect(t, "throws.spins.still", istr(&a, s->thrown->n-n), "0");
    // As it's running, it can be told to stop at the next
    sessiongo(s, GO_ON);
    settle(s, 50);
    sessionthrows(s, THROWS_ALL);
    settle(s);
    expect(t, "throws.spins.all", istr(&a, startswith(s->stop.did, "threw")), "1");
    expect(t, "throws.spins.last", istr(&a, s->thrown->last && s->thrown->last->n==s->thrown->n), "1");
    sessionthrows(s, THROWS_UNCAUGHT);
    sessionclose(s, 1000);
}

static void throwsrun(Session *s, Str command, i32 how)  // to its first stop, or its end
{
    sessionend(s);
    settle(s);
    sessioncommand(s, s->cmd.folder, command);
    sessionthrows(s, how);
    sessiongo(s, GO_ON);
    settle(s);
}

static void testtold(Test *t)  // what is said of a throw, as it stops and once it's over
{
    static struct { Str command; Str did; Str taker; Str over; } const all[] = {
        {"catches-O0.wasm 1", "threw A {a=1}, which will end in std::terminate, from catches.cpp:379",
         "quiet calls std::terminate, from line 379", "It called std::terminate"},
        {"jumps-O0.wasm 1", "called longjmp with 9, whose setjmp is gone", "none",
         "It called longjmp with 9, whose setjmp is gone"},
        {"kinds-O0.wasm 2", "rethrew A {a=1}, which nothing will catch", "none",
         "It rethrew A {a=1}, which nothing caught"},
        {"kinds-O2.wasm 7", "threw A {a=1}, which gets no further than kinds.cpp:207",
         "armed ends at line 207", "Exited with 0"},
        {"kinds-O2.wasm b", "threw A {a=1}, which will end in std::terminate, from kinds.cpp:288",
         "hush calls std::terminate, from line 288", "It called std::terminate"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena    a = t->perm;
        Session *s = start(all[i].command);
        throwsrun(s, all[i].command, THROWS_UNCAUGHT);
        expect(t, all[i].command, s->stop.did, all[i].did);
        expect(t, all[i].command, throwstaker(&a, s), all[i].taker);
        for (i32 k = 0; k<4 && sessionstate(s)==AT_STOPPED; k++) {
            sessiongo(s, GO_ON);
            settle(s);
        }
        expect(t, all[i].command, s->result, all[i].over);
        sessionclose(s, 1000);
    }

    // Optimized, where who called it is inlined in who has the handler
    Arena    a = t->perm;
    Session *s = start("kinds-O2.wasm 5");
    throwsrun(s, "kinds-O2.wasm 5", THROWS_ALL);
    expect(t, "told.inline", throwstaker(&a, s), "around takes it at line 234, catch (A)");
    sessionclose(s, 1000);

    // Who catches it isn't known: it stops there, but not each time, unless
    // it's another run
    s = start("pads.wasm");
    for (i32 i = 0; i < 2; i++) {
        throwsrun(s, "pads.wasm", THROWS_UNCAUGHT);
        expect(t, "told.unsure", s->stop.did,
               "threw one(i32 65532), and it isn't known what will catch that");
        sessiongo(s, GO_ON);
        settle(s);
        expect(t, "told.unsure.once", s->stop.did,
               "threw one(i32 4), and it isn't known what will catch that");
        sessiongo(s, GO_ON);
        settle(s);
        expect(t, "told.unsure.over", s->result, "It threw one(i32 4), which nothing caught");
    }
    sessionclose(s, 1000);

    s = start("jumps-O0.wasm");
    throwsrun(s, "jumps-O0.wasm", THROWS_ALL);
    expect(t, "told.back", s->stop.did, "called longjmp with 5, back to jumps.c:92, setjmp");
    sessionthrows(s, THROWS_UNCAUGHT);
    sessionclose(s, 1000);

    // One that can't even begin has nothing of the run before it
    s = start("faults-O0.wasm 16");
    throwsrun(s, "faults-O0.wasm 16", THROWS_NONE);
    expect(t, "told.fault", s->stop.did, "trapped: memory access out of bounds, copying 40 bytes "
                                         "from 0xffffff9c to 0x10000");
    throwsrun(s, "badseg.wasm", THROWS_NONE);
    expect(t, "told.begin", s->result, "It trapped: memory access out of bounds");
    sessionclose(s, 1000);

    // Without names, a function has the name that it's exported by, if any
    s = start("nameless.wasm");
    throwsrun(s, "nameless.wasm", THROWS_ALL);
    expect(t, "told.nameless", takehead(s->stop.did, 20), "threw one(i32 65532)");
    expect(t, "told.nameless.first", s->stop.names[0], "function 0");
    expect(t, "told.nameless.last", s->stop.names[s->stop.names.len-1], "_start");
    sessionclose(s, 1000);

    // A release that catches it itself runs through
    s = start("onetry.wasm");
    throwsrun(s, "onetry.wasm", THROWS_UNCAUGHT);
    expect(t, "told.release", s->result, "Exited with 1");
    sessionclose(s, 1000);
}

static void testways(Test *t)  // what is told of what was thrown, whatever happens then
{
    Arena    a = t->perm;
    Session *s = start("ways.wasm 2");  // on its way out, another is caught
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "ways.closes", s->stop.did,
           "threw std::logic_error \"the real reason\", which nothing will catch");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "ways.closes.over", s->result,
           "It threw std::logic_error \"the real reason\", which nothing caught");
    expect(t, "ways.closes.list", throwslist(&a, s),
           "std::logic_error \"the real reason\" x1|std::runtime_error \"disk full\" x1");

    sessioncommand(s, s->cmd.folder, "ways.wasm 3");  // a destructor ends the program
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "ways.leaves", s->stop.did,
           "threw std::runtime_error \"x\", which gets no further than ways.cpp:45");
    expect(t, "ways.leaves.list", throwslast(&a, s), "std::runtime_error \"x\" | ends at ways.cpp:45");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "ways.leaves.over", s->result, "Exited with 3");

    sessioncommand(s, s->cmd.folder, "ways.wasm 1 1000 600");  // more than it keeps
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "ways.many", istr(&a, s->thrown->n), "1000");
    expect(t, "ways.many.kept", istr(&a, s->thrown->len), "512");
    expect(t, "ways.many.lost", istr(&a, s->thrown->lost), "488");
    expect(t, "ways.many.last", takehead(throwslast(&a, s), 7), "int 399");

    // Another run's list has none of these, also while it says nothing
    sessioncommand(s, s->cmd.folder, "ways.wasm 0");
    sessiongo(s, GO_ON);
    settle(s, 100);
    expect(t, "ways.silent", statename(s), "running");
    expect(t, "ways.silent.list", throwslist(&a, s), "");
    expect(t, "ways.silent.lost", istr(&a, s->thrown->lost), "0");
    sessionend(s);
    settle(s);

    // It's ended in a call that takes a while, right as it was to be looked at
    // for something thrown: that's told all the same, and so are the next run's
    for (i32 again = 0; again < 2; again++) {
        sessioncommand(s, s->cmd.folder, "ways.wasm 4 64");
        sessiongo(s, GO_ON);
        settle(s, 100);
        for (f64 end = msnow()+5000; !throwsuntold(s) && msnow()<end;) {
            nap(1);
        }
        again ? sessionrestart(s) : sessionend(s);
        settle(s, 1000);
        expect(t, "ways.slow", statename(s), again ? Str("running") : Str("ready"));
        for (f64 end = msnow()+5000; again && s->thrown->n<4 && msnow()<end;) {
            await(s, 50);
        }
        guestlock(s->mod->guest);
        i64 n = s->mod->run.thrown->n;
        guestunlock(s->mod->guest);
        expect(t, "ways.slow.told", istr(&a, s->thrown->n>0 && n-s->thrown->n<4), "1");
    }
    sessionclose(s, 5000);
}

static void testunsaved(Test *t)  // settings that can't be
{
    Arena a = t->perm;
    char  path[1<<10];
    snprintf(path, sizeof(path), "%s/afile", scratch);
    os_writefile(&os_, a, strof(path), "not a folder");
    char const *was = scratch;
    scratch = path;
    Session *s = start("hello.wasm");
    scratch = was;
    expect(t, "unsaved.again", s->notice, "");  // it may be only for a moment
    for (f64 end = msnow()+5000; !s->notice.len && msnow()<end;) {
        nap(20);
        sessiontick(s, os_ticks(s->os));
    }
    expect(t, "unsaved.told", takehead(s->notice, 41), "Breakpoints and commands can't be saved, ");
    expect(t, "unsaved.ready", statename(s), "ready");
    s->notice = {};
    toggle(s, "hello.c", "main");
    expect(t, "unsaved.once", s->notice, "");
    expect(t, "unsaved.break", istr(&a, s->breaks.len), "1");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "unsaved.stop", statename(s), "stopped");
    sessionclose(s, 1000);
}

static void testbare(Test *t)  // no debug info at all
{
    Arena    a = t->perm;
    Session *s = start("bare.wasm");
    expect(t, "bare.why", istr(&a, s->mod->nolines.len>0 && !s->mod->dbg.places.len), "1");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "bare.first", istr(&a, s->stop.once && s->stop.frames.len>0), "1");
    i64 at = s->mod->dbg.frames[0].frame.offset;
    sessiongo(s, GO_OVER);
    settle(s);
    i64 now = s->mod->dbg.frames[0].frame.offset;
    expect(t, "bare.step", istr(&a, s->stop.halt==HALT_STEP && now>at && now<at+16), "1");
    VarRows *v = sessionvars(s, VARS_LOCALS);
    expect(t, "bare.locals", istr(&a, v->rows.len>0), "1");

    // At an import's call, it's the caller that has a place
    sessionend(s);
    settle(s);
    sessioncommand(s, s->cmd.folder, "bare32.wasm useask 5");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "bare.import", asked(s), "note");
    expect(t, "bare.import.name", s->stop.names[0], "env.note");
    expect(t, "bare.import.first", istr(&a, s->stop.first), "1");
    expect(t, "bare.import.at", istr(&a, sessionframe(s)->at>0), "1");
    sessionclose(s, 1000);
}

static void testrows(Test *t)
{
    static Str names[] = {"session-O0.wasm", "session-O2.wasm", "bare.wasm", "free64.wasm"};
    for (iz i = 0; i < countof(names); i++) {
        Arena    a   = t->perm;
        Session *s   = start(names[i]);
        Module  *m   = s->mod;
        i64      bad = 0;
        iz       k   = 0;
        for (iz r = 0; r < m->rows.len; r++) {
            CodeRow *row = &m->rows[r];
            if (row->kind == CODE_INSN) {
                bad += k>=m->code.ninsts || row->at!=(u32)m->code.offsets[k];
                bad += coderow(m, row->at)!=r;
                k++;
            } else if (row->kind == CODE_QUOTE) {
                bad += m->dbg.src.rows[row->ref].at!=row->at || m->rows[r+1].kind!=CODE_INSN;
            }
        }
        expect(t, names[i], istr(&a, bad + (k!=m->code.ninsts)), "0");
        // What a line's code is, by its instructions one after another
        bad = 0;
        for (iz p = 0; p < m->dbg.places.len; p += 7) {
            DbgPlace *l = &m->dbg.places[p];
            Arena     b = a;
            Slice<CodeRange> in = coderanges(m, &b, l->file, l->line);
            for (iz r = 0; r < m->rows.len; r++) {
                if (m->rows[r].kind == CODE_INSN) {
                    LineRow *e = codeline(m, m->rows[r].at);
                    b32 want = e && e->file==l->file && e->line==l->line;
                    bad += want != incode(in, m->rows[r].at);
                }
            }
        }
        expect(t, "rows.ranges", istr(&a, bad), "0");
        sessionclose(s, 1000);
    }
}

int main(int argc, char **argv)
{
    static struct { char const *name; void (*test)(Test *); } all[] = {
        {"words",     testwords},
        {"numbers",   testnumbers},
        {"console",   testconsole},
        {"colors",    testcolors},
        {"catches",   testcatches},
        {"texts",     testtexts},
        {"program",   testprogram},
        {"input",     testinput},
        {"arguments", testarguments},
        {"exports",   testexports},
        {"imports",   testimports},
        {"errors",    testerrors},
        {"edits",     testedits},
        {"folders",   testfolders},
        {"cases",     testcases},
        {"edited",    testedited},
        {"first",     testfirst},
        {"floods",    testfloods},
        {"asks",      testasks},
        {"marks",     testmarks},
        {"globals",   testglobals},
        {"watches",   testwatches},
        {"views",     testviews},
        {"calls",     testcalls},
        {"asked",     testasked},
        {"again",     testagain},
        {"goals",     testgoals},
        {"moves",     testmoves},
        {"hurry",     testhurry},
        {"held",      testheld},
        {"amid",      testamid},
        {"library",   testlibrary},
        {"functions", testfunctions},
        {"style",     teststyle},
        {"traps",     testtraps},
        {"throws",    testthrows},
        {"told",      testtold},
        {"ways",      testways},
        {"unsaved",   testunsaved},
        {"bare",      testbare},
        {"rows",      testrows},
    };
    if (argc < 3) {
        return 2;
    }
    guests  = argv[1];
    scratch = argv[2];
    os_eventinit(&os_.changed);
    Test t = {};
    t.perm = newarena(os_reserve((iz)1<<32));
    t.room = newarena(os_reserve((iz)1<<32));
    for (iz i = 0; i < countof(all); i++) {
        b32 is = argc == 3;
        for (i32 k = 3; k < argc; k++) {
            is |= !strcmp(argv[k], all[i].name);
        }
        if (is) {
            i32 n = t.run, f = t.failed;
            all[i].test(&t);
            printf("%-10s %5d checks, %d failed\n", all[i].name, t.run-n, t.failed-f);
            fflush(stdout);
        }
    }
    printf("%d checks, %d failed\n", t.run, t.failed);
    return !!t.failed;
}
