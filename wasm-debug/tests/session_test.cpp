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
#include <stdlib.h>
#include <sys/stat.h>
#if _WIN32
#  include <direct.h>
#  define mkdir(path, mode) _mkdir(path)
#  define chdir _chdir
extern "C" __declspec(dllimport) void *__stdcall CreateThread(
    void *, uz, unsigned long (__stdcall *)(void *), void *, unsigned long, void *) noexcept;
#else
#  include <unistd.h>
#endif

struct Os {
    Bell bell;
    Str  folder;
};

#include "platform.cpp"
#include "highlight.cpp"
#include "module.cpp"
#include "console.cpp"
#include "command.cpp"
#include "session.cpp"

static char const *guests;
static char const *scratch;
static Os          os_;


// The platform, by C's library

static char *cpath(Arena *a, Str s)
{
    char *r = alloc<char>(a, s.len+1);
    copybytes(r, s.data, s.len);
    return r;
}

static Stamp os_stamp(Os *, Arena a, Str path)
{
    struct stat st = {};
    Stamp       r  = {-1, 0};
    if (!stat(cpath(&a, path), &st) && (st.st_mode&S_IFMT)==S_IFREG) {
        r.size = st.st_size;
        r.time = (i64)st.st_mtime;
    }
    return r;
}

static Str os_readfile(Os *, Arena *a, Str path)
{
    static char name[1<<12];
    snprintf(name, sizeof(name), "%.*s", (int)path.len, (char *)path.data);
    FILE *f = fopen(name, "rb");
    if (!f) {
        return {};
    }
    fclose(f);
    Str r = readfile(a, name);
    r.data = r.data ? r.data : allocbytes(a, 1);
    return r;
}

static b32 os_writefile(Os *, Arena a, Str path, Str data)
{
    char *name = cpath(&a, path);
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

static Str os_folder(Os *os, Arena *)
{
    return os->folder;
}

static b32 os_gofolder(Os *os, Arena a, Str path)
{
    static Arena keep = newarena(os_reserve((iz)1<<30));
    os->folder = clone(&keep, path);
    return !chdir(cpath(&a, path));
}

static Str os_env(Os *, Arena *a, Str name)
{
    return name=="XDG_CONFIG_HOME" ? clone(a, Str{(u8 *)scratch, (iz)strlen(scratch)}) : Str{};
}

static i64 os_ticks(Os *)
{
    return (i64)(msnow()*1000);
}

static void os_wake(Os *os)
{
    ring(&os->bell);
}

struct Threading {
    void (*fn)(void *);
    void  *arg;
};
static Threading threading;

#if _WIN32
static unsigned long __stdcall threadrun(void *p)
{
    Threading t = *(Threading *)p;
    t.fn(t.arg);
    return 0;
}

static void os_thread(Os *, void (*fn)(void *), void *arg)
{
    threading = {fn, arg};  // one at a time
    CloseHandle(CreateThread(0, 0, threadrun, &threading, 0, 0));
}
#else
static void *threadrun(void *p)
{
    Threading t = *(Threading *)p;
    t.fn(t.arg);
    return 0;
}

static void os_thread(Os *, void (*fn)(void *), void *arg)
{
    pthread_t th;
    threading = {fn, arg};
    pthread_create(&th, 0, threadrun, &threading);
    pthread_detach(th);
}
#endif


// The window's part

static Str str(char const *s)
{
    return {(u8 *)s, (iz)strlen(s)};
}

// Go on until it isn't at any of these states, or for so long.
static i32 settle(Session *s, i32 ms = 10000)
{
    f64 end = msnow() + ms;
    for (;;) {
        sessionlook(s);
        i32 at = sessionstate(s);
        i64 now = os_ticks(s->os);
        sessiontick(s, now);
        b32 busy = at==AT_LOADING || at==AT_RUNNING || at==AT_ENDING;
        if (!busy || msnow()>end) {
            return at;
        }
        hear(&s->os->bell, s->due ? 10 : 50);
    }
}

static i32 settleinput(Session *s)  // or until it waits for input
{
    f64 end = msnow() + 10000;
    while (msnow() < end) {
        sessionlook(s);
        i32 at = sessionstate(s);
        if (at==AT_STOPPED || at==AT_READY || sessionguest(s).waits==WAIT_INPUT) {
            return at;
        }
        hear(&s->os->bell, 50);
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
    DbgFrame *f = sessionlooks(s);
    if (!f) {
        return s->notice.len ? s->notice : s->result.len ? s->result : statename(s);
    }
    Buf b(a);
    if (f->file >= 0) {
        print(&b, basename(s->mod->dbg.src.files[f->file].path));
        print(&b, ":");
        print(&b, (i64)f->line);
        print(&b, " ");
    }
    print(&b, f->name);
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
    return !r.len ? Str("(none)") : r[0].why.len ? r[0].why : r[0].value;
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
            breaktoggle(s, f, i+more);
            return;
        }
    }
    printf("no line with %.*s\n", (int)text.len, (char *)text.data);
}

static Session *start(Str command)  // in the guests' folder
{
    os_.folder = str(guests);
    Session *s = newsession(&os_);
    sessioncommand(s, command);
    sessionready(s);
    settle(s);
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
    os_writefile(&os_, a, str(p), s);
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
        {"p.wasm >out",                {}, {}, "This isn't a shell, but for < and a file. To "
                                               "pass it on, quote this: >"},
        {"",                           {}, {}, {}},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena a = t->perm;
        Words w = commandwords(&a, all[i].text);
        Buf   b(&a);
        for (iz k = 0; k<w.words.len && !w.err.len; k++) {
            print(&b, k ? Str("|") : Str{});
            print(&b, w.words[k]);
        }
        expect(t, all[i].text, finish(&b), all[i].words);
        expect(t, "words.input", w.input, all[i].input);
        expect(t, "words.err", w.err, all[i].err);
        // Written again, they are the same
        Buf c(&a);
        for (iz k = 0; k<w.words.len && !w.err.len; k++) {
            print(&c, k ? Str(" ") : Str{});
            printword(&c, w.words[k]);
        }
        Words again = commandwords(&a, finish(&c));
        Buf   d(&a);
        for (iz k = 0; k<again.words.len && !w.err.len; k++) {
            print(&d, k ? Str("|") : Str{});
            print(&d, again.words[k]);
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
        big[i] = i%50==49 ? '\n' : (u8)('a' + i%26);
    }
    for (i32 i = 0; i < 100; i++) {
        conput(&c, i%2 ? CON_ERR : CON_OUT, {big, countof(big)});
    }
    b32 kept = c.len>=CON_KEEP-100 && c.len<=CON_CAP;
    expect(t, "console.kept", istr(&a, kept), "1");
    Str last = conline(&c, c.lines.len-2);
    expect(t, "console.last", istr(&a, last.len), "49");
    expect(t, "console.last.run", istr(&a, c.runs[conrun(&c, c.lines[c.lines.len-2].beg)].stream), "2");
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

static void testprogram(Test *t)
{
    Arena    a = t->perm;
    Session *s = start("session-O0.wasm");
    expect(t, "program.ready", statename(s), "ready");
    DbgPlace *front = sessionfront(s);
    expect(t, "program.front", istr(&a, front ? front->line : 0), "53");
    toggle(s, "session.cpp", "int r = n * by;");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "program.break", place(&a, s), "session.cpp:11 scale");
    expect(t, "program.value", variable(&a, s, "by"), "3");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "program.on", variable(&a, s, "by"), "5");
    VarRows *v = sessionvars(s);
    expect(t, "program.rows", istr(&a, v->rows.len), "3");
    expect(t, "program.unchanged", istr(&a, v->changed[0] + v->changed[1]), "0");
    sessiongo(s, GO_OVER);
    settle(s);
    expect(t, "program.over", place(&a, s), "session.cpp:12 scale");
    v = sessionvars(s);
    expect(t, "program.changed",
           istr(&a, v->rows.len==3 && v->changed[2] && !v->changed[0] && !v->changed[1]), "1");
    sessionframe(s, 1);
    expect(t, "program.up", place(&a, s), "session.cpp:18 mix");
    expect(t, "program.up.value", variable(&a, s, "v.y"), "1");
    v = sessionvars(s);
    expect(t, "program.up.rows", v->rows.len ? v->rows[0].name : Str{}, "v");
    sessionexpand(s, "v", 50);
    v = sessionvars(s);
    expect(t, "program.open", v->rows.len>1 ? v->rows[1].path : Str{}, "v.x");
    sessionexpand(s, "v", 0);
    v = sessionvars(s);
    expect(t, "program.close", v->rows.len>1 ? v->rows[1].name : Str{}, "a");
    sessiongo(s, GO_OUT);
    settle(s);
    expect(t, "program.out", place(&a, s), "session.cpp:18 mix");
    toggle(s, "session.cpp", "int r = n * by;");
    expect(t, "program.gone", istr(&a, s->breaks.len), "0");
    sessiongoto(s, filenamed(s, "session.cpp"), 57, 0);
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
    sessionstop(s);
    settle(s);
    expect(t, "program.stop", place(&a, s), "Stopped");
    sessionrestart(s);
    settleinput(s);
    expect(t, "program.restart", statename(s), "running");
    sessionstop(s);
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
    os_writefile(&os_, t->room, str(path), finish(&big));
    Str cmd = concat(&a, concat(&a, "echo.wasm <\"", str(path)), "\"");
    sessioncommand(s, cmd);
    sessiongo(s, GO_ON);
    settle(s, 60000);
    expect(t, "input.file", place(&a, s), "Exited with 30000");
    sessioncommand(s, "echo.wasm <nosuch.txt");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "input.nofile", takehead(s->notice, 18), "This can't be read");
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
    sessioncommand(s, "-d nowhere hello.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "arguments.mount", s->notice, "It couldn't begin: cannot mount nowhere");
    sessioncommand(s, "-q hello.wasm");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "arguments.option", s->notice, "No such option: -q");
    sessioncommand(s, "");
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "arguments.none", s->notice, "No FILE.wasm to run");
    sessionclose(s, 1000);
}

static void testexports(Test *t)
{
    static struct { Str command; Str end; } all[] = {
        {"free32.wasm addi32 2 -3",       "addi32 returned -1"},
        {"free32.wasm addi64 0x100 1",    "addi64 returned 257 (0x101)"},
        {"free32.wasm mulf32 0.5 3",      "mulf32 returned 1.5"},
        {"free32.wasm spin2",             "It exports no function spin2, but addi32, addi64, "
                                          "mulf32, divf64, mixed, count, fail, spin, useask, "
                                          "sizeofptr, poke."},
        {"free32.wasm addi32 2",          "addi32 takes 2 arguments: i32, i32."},
        {"free32.wasm mulf32 a 1",        "Argument 1 is to be an f32, which this isn't: a"},
        {"free32.wasm",                   "This module has no _start. To call one of its exports, "
                                          "name it after the module, and then what it's to be given."},
        {"free64.wasm sizeofptr",         "sizeofptr returned 8"},
        {"bytes32.wasm length hello",     "length returned 5"},
        {"bytes32.wasm length \"a b\"",   "length returned 3"},
        {"bytes32.wasm length \"\"",      "length returned 0"},
        {"bytes32.wasm sum [100000] 100000", "sum returned 0"},
        {"bytes32.wasm sum abc 3",        "sum returned 294 (0x126)"},
        {"bytes32.wasm fill [6] secret 6", "fill returned 0"},
        {"bytes32.wasm length @mnt/input.txt", "length returned 20"},
        {"bytes32.wasm length @nosuch",   "This can't be read: "},
        {"bytes64.wasm length hello",     "length returned 5"},
        {"bytes64.wasm sum [100000] 100000", "sum returned 0"},
        {"bytes32.wasm both 1.5 2.25 -4", "both returned -0.25"},
        {"reactor.wasm check 40",         "check returned 42"},
        {"free32.wasm fail 0",            "integer divide by zero"},
    };
    Session *s = start("free32.wasm");
    for (iz i = 0; i < countof(all); i++) {
        Arena a = t->perm;
        sessioncommand(s, all[i].command);
        sessiongo(s, GO_ON);
        settle(s);
        if (sessionstate(s) == AT_STOPPED) {
            expect(t, "exports.fault", s->stop.fault, "division by zero");
            sessiongo(s, GO_ON);
            settle(s);
        }
        Str got = s->notice.len ? s->notice : s->result;
        b32 is  = find(got, all[i].end)>=0;
        expect(t, all[i].command, is ? all[i].end : got, all[i].end);
        (void)a;
    }
    // Its first line
    Arena a = t->perm;
    sessioncommand(s, "bytes32.wasm sum abc 3");
    sessiongo(s, GO_INTO);
    settle(s);
    expect(t, "exports.first", place(&a, s), "bytes.c:15 sum");
    expect(t, "exports.arg", variable(&a, s, "n"), "3");
    expect(t, "exports.bytes", variable(&a, s, "p[1]"), "98 'b'");
    sessionclose(s, 1000);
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
    expect(t, "imports.name", framename(s, &a, 0), "env.note");
    expect(t, "imports.name.up", framename(s, &a, 1), "useask");
    expect(t, "imports.front", istr(&a, sessionfront(s)->line), "31");
    sessionanswer(s, 0, 0, 1);  // note, always
    settle(s);
    st = sessionguest(s);
    expect(t, "imports.ask", fromswashm(swashm_importinfo(s->mod->dbg.module, st.import).name), "ask");
    swashm_Val v = numberval(SWASHM_I32, 37);
    sessionanswer(s, &v, 1, 0);
    settle(s);
    expect(t, "imports.end", place(&a, s), "useask returned 42");
    sessionrestart(s);
    settle(s);
    st = sessionguest(s);
    expect(t, "imports.again", fromswashm(swashm_importinfo(s->mod->dbg.module, st.import).name), "ask");
    sessionclose(s, 1000);
}

static void testerrors(Test *t)
{
    static struct { char const *name; Str bytes; Str say; } all[] = {
        {"text.wasm",      "not a module", "It isn't a WebAssembly module."},
        {"empty.wasm",     "", "It isn't a WebAssembly module."},
        {"component.wasm", "\0asm\x0d\0\1\0", "It's a component."},
        {"cut.wasm",       "\0asm\1\0\0\0\x0a\x7f", "Swashm says: "},
    };
    Session *s = start("hello.wasm");
    expect(t, "errors.first", statename(s), "ready");
    for (iz i = 0; i < countof(all); i++) {
        Arena a = t->perm;
        Str path = concat(&a, concat(&a, str(scratch), "/"), str(all[i].name));
        os_writefile(&os_, t->room, path, all[i].bytes);
        sessionchoose(s, path);
        settle(s);
        b32 is = find(s->notice, all[i].say) >= 0;
        expect(t, str(all[i].name), is ? all[i].say : s->notice, all[i].say);
        expect(t, "errors.still", statename(s), "ready");  // the last one
    }
    sessioncommand(s, "nosuch.wasm");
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
        sessionchoose(s, concat(&a, concat(&a, str(guests), "/"), others[i][0]));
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
    sessionchoose(s, str(path));
    settle(s);
    expect(t, "edits.ready", statename(s), "ready");
    breaksclear(s);  // of an earlier test
    sessioncommand(s, "edit.wasm one two");
    toggle(s, "edit.c", "total += triple(i);");
    toggle(s, "edit.c", "int r = n * 3;");
    toggle(s, "edit.c", "static int triple");
    toggle(s, "edit.c", "first build");
    expect(t, "edits.breaks", istr(&a, s->breaks.len), "3");
    expect(t, "edits.settled", istr(&a, s->breaks[2].stop), "0");
    breakoff(s, &s->breaks[1], 1);
    sessiongo(s, GO_ON);
    settle(s);
    expect(t, "edits.first", place(&a, s), "edit.c:14 main");
    breaktoggleat(s, s->mod->dbg.frames[0].frame.offset);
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
    sessionchoose(s, str(path));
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

// No debug info at all
static void testbare(Test *t)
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
    VarRows *v = sessionvars(s);
    expect(t, "bare.locals", istr(&a, v->rows.len>0), "1");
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
        {"program",   testprogram},
        {"input",     testinput},
        {"arguments", testarguments},
        {"exports",   testexports},
        {"imports",   testimports},
        {"errors",    testerrors},
        {"edits",     testedits},
        {"bare",      testbare},
        {"rows",      testrows},
    };
    if (argc < 3) {
        return 2;
    }
    guests   = argv[1];
    scratch  = argv[2];
    os_.bell = newbell();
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
