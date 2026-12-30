// session.cpp: what the window is about, though not how it looks
//
// One program at a time: its command, its module, its run, and what the user
// has set, which goes on from one build of it to the next. The window calls
// this for all that it does, and draws what is here.
//
// All of it is the window's thread's. The guest's and the one that loads
// modules only ask for sessionpoll, by os_wake. Where something takes a
// while, ending a guest or loading a module, what is still to be done after
// that is in Session.todo, and sessionadvance does it, a part at a time.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {   // Session.todo, in this order
    TODO_END   = 1<<0,  // end what runs
    TODO_LOAD  = 1<<1,  // load the command's module, if it's another or was changed
    TODO_AGAIN = 1<<2,  //   or is the same
    TODO_START = 1<<3,  // run it
};

enum : i32 {   // sessionstate
    AT_NOTHING,         // there is no module
    AT_LOADING,
    AT_READY,           // it doesn't run
    AT_RUNNING,
    AT_STOPPED,
    AT_ENDING,          // it's in a system call that takes its time
};

enum : i32 {   // Session.phase, of its run
    PHASE_NONE,
    PHASE_MAKE,         // its instance, before the export is called
    PHASE_CALL,
    PHASE_OVER,
};

enum : i32 { BREAK_ONCE = -1 };  // DbgPoint.id of Session.once

enum : i32 {           // to save settings
    SAVE_TRIES = 4,
    SAVE_US    = 500000,
};

enum : i32 {           // to end a guest that is in a system call
    END_MS    = 20,    // to wait for it at a time, and between
    END_TRIES = 100,
};

enum : i64 { DRAIN_US = 5000 };     // to take output for, at a time
enum : iz  { FEED     = 1<<15 };    // bytes of input to give at a time, no more than INCAP
enum : iz  { RECENT   = 10 };       // modules that are remembered

struct Spot {        // a place in the code
    i32 file;        // in LineInfo.files, or -1,
    i32 line;        //   and a line of that, or 0
    i64 at;          // or an instruction's offset, else 0
};

struct Near {        // the lines around one, as hashes, 0 for one that says little
    u32 of[4];
};

struct Break {
    i32 id;
    b32 off;
    Str func;  // the function whose calls it stops, or null: then it's on a line
    Str path;  // its source's, as the debug info has it, or null: then it's
    i64 at;    //   on the instruction at this offset
    i32 line;  // where the user has it. It follows edits
    Str text;  // that line's, as dbgtext has it,
    Near near; //   and those around it
    // In this build
    i32 file;  // in LineInfo.files, or -1
    i32 stop;  // the line that it stops at, or 0
    Slice<DbgPoint> points;  // of a function, whose file and line are above
};

struct Answer {      // of an import that nothing defines, at each call, unasked
    i32 id;          // as a Break has it
    Str module;      // the import's
    Str name;
    Str values;      // as the user typed them, by spaces
};

// The last stop. Its frames stay known as the program goes on, for the panes
// to have something to show meanwhile, but not once that ended.
struct Stop {
    i64             n;       // which of all, 0 before the first
    i32             halt;    // HALT_*, HALT_NONE if it isn't stopped,
    i64             since;   //   but went on then (os_ticks)
    Slice<DbgFrame> frames;
    Slice<Str>      names;   // of those (framename),
    Slice<u64>      ids;     //   and which calls they are (frameids)
    iz              more;    // of Wasm's frames, beyond them
    iz              first;   // the one to show first,
    iz              frame;   //   and the one that the user looks at
    b32             once;    // it's at Session.once
    Str             did;     // HALT_THROW, HALT_TRAP: what it did, after "It"
    iz              taker;   // HALT_THROW: the frame that will catch that, or -1,
    Str             takes;   //   and how
};

struct Goal {                // a place to run to, or none
    Break b;                 // as a breakpoint there is,
    u64   build;             //   in the module of this hash
};

struct Watch {               // an expression that is to show at each stop
    i32 id;                  // DwRow.entry, another once its text is
    Str text;
};

enum : i32 { VARS_LOCALS, VARS_GLOBALS, VARS_WATCHES, VARS_COUNT };

enum : u64 { SEEN_LAST };    // Seen.id of the watches at the last stop, in any call

struct Seen {                // what the user saw last
    i32       kind;          // VARS_*
    u64       id;            // the call that it's of (frameids), or the unit, from 1
    Map<Str> *values;
};

struct VarRows {             // of the frame that is looked at
    i64           stop;      // which stop, which frame, and what was changed
    iz            frame;     //   then, for these to be made anew
    i64           edits;
    Slice<DwRow>  rows;
    b32          *changed;   // since the user saw them at another stop
    Slice<DwOpen> open;
};

struct Retry {               // of a file that another program may have open
    i64 due;                 // when to try again to write it, or 0
    i32 failed;              // how often it couldn't be since it was
};

struct Loader {              // a module that is being loaded
    Os     *os;
    Str     path;
    Str     folder;          // the command that it's for, as Session.job is
    Str     text;            //   another's if the user has asked for that since
    Module *done;            // atomic
};

struct Session {
    Os            *os;
    Arena          perm;
    Region        *work;     // scratch, for one thing at a time,
    Region        *views[2]; //   and for a look at a frame
    Str            settings; // that folder, or null
    Retry          save;
    Retry          read;     // the module's, which is there but can't be read:
    b32            unread;   //   it isn't to be written until it was

    // The command, as the user has it now, and as it was when they last had
    // it loaded or run
    Region        *cmdmem;
    Command        cmd;
    i64            commands; // counts them, for a view to tell a new one
    Region        *jobmem;
    Command        job;

    // The module
    Module        *mod;
    Str            lastfolder;   // the last command that ran it, for its
    Str            lasttext;     //   settings
    i64            loads;    // for a view to tell a new one
    b32            loading;
    Loader         loader;

    // What is to be told to the user, until the next thing they do
    Str            notice;

    // The run
    i32            todo;
    b32            entry;    // TODO_START: to stop at the first line,
    Goal           goal;     //   or at a place
    b32            asks;     // it waits for the user's choice of an export, if there
    i64            asked;    //   is one to make, and counts that, for a view to tell
    i64            callnone; // Session.loads, if they have none to call
    i32            tries;    // to end it
    i64            due;      // when to go on with that, or 0
    b32            more;     // there is more that it wrote, to be taken
    i32            phase;
    i32            how;      // GO_*, as it last went on
    b32            pausing;
    Region        *endmem;
    Str            result;   // how it ended
    DbgPoint       once;     // a breakpoint until the next stop, of id BREAK_ONCE

    // Its stop
    Stop           stop;
    Region        *stopmem;
    i64            shows;    // for a view to tell that it's to go there
    VarRows        vars[VARS_COUNT];
    i64            edits;    // counts the changes of what shows how
    b32            viewsdue; // the user's rules are to be looked at, at the next stop
    Region        *varmem[2];    // for all that, by turns
    Arena          vararena;
    i32            varturn;
    i64            varstop;
    Slice<Seen>    seenwas;      // at stops before this one,
    Slice<Seen>    seen;         //   and at this

    Slice<Watch>   watches;
    b32            hex;      // whole numbers show in hexadecimal
    Slice<Break>   breaks;
    Slice<Answer>  answers;
    b32            unsent;   // the guest has yet to be told those
    i32            breakids; // of all three
    Slice<Str>     recent;   // modules' paths, the last one first

    // What it threw, in this run or in the last one
    RunSeen       *thrown;
    i32            throws;   // which of that stops it: THROWS_*
    b32            chosen;   //   the user chose that of this module

    // Its input
    Region        *feedmem;
    Str            feed;     // what it's to be given,
    iz             fed;      //   how much of that it was,
    b32            feedend;  //   and whether there will be no more
    b32            fedend;
    Console        con;
};

static void sessiontell(Session *s, Str text)
{
    s->notice = clone(&s->perm, text);
}

static GuestStatus sessionguest(Session *s)
{
    return s->mod ? gueststatus(s->mod->guest) : GuestStatus{};
}

static b32 sessionruns(Session *s)  // from its start to its end, stopped or not
{
    return s->phase==PHASE_MAKE || s->phase==PHASE_CALL;
}

// Its state, but as sessionpoll has seen it: until then a guest that stopped
// or ended is running still.
static i32 sessionstate(Session *s)
{
    i32 state = s->mod ? sessionguest(s).state : (i32)GUEST_LOADED;
    return s->loading                           ? AT_LOADING
         : !s->mod                              ? AT_NOTHING
         : s->todo&TODO_END                     ? AT_ENDING
         : state==GUEST_STOPPED && s->stop.halt ? AT_STOPPED
         : state!=GUEST_LOADED && sessionruns(s) ? AT_RUNNING : AT_READY;
}


// Settings
//
// Each module has a file of its own, by its path: the command, the folder
// that's run in, the breakpoints, the watches, and what its imports return.
// It's written as any of those changes, so that whatever ends this program
// costs nothing.

static Str settingsfile(Session *s, Arena *a, Str module)
{
    Str key = clone(a, module);
    for (iz i = 0; FOLDPATHS && i < key.len; i++) {
        key[i] = lowercase(key[i]);
    }
    Buf b(a, s->settings.len + module.len + 64);
    print(&b, s->settings);
    print(&b, "/modules/");
    print(&b, basename(module));
    print(&b, "-");
    printhex(&b, hash(key), 16);
    print(&b, ".ini");
    return finish(&b);
}

// Add a line to a settings file. A value may have line breaks: they are
// written as \n and \r, and a backslash twice (unescape).
static void printpair(Buf *b, Str key, Str value)
{
    print(b, key);
    print(b, "=");
    for (iz i = 0; i < value.len; i++) {
        u8 c = value[i];
        print(b, c=='\n' ? Str("\\n") : c=='\r' ? Str("\\r") : c=='\\' ? Str("\\\\")
                                                               : Str{&value[i], 1});
    }
    print(b, "\n");
}

static Str unescape(Arena *a, Str s)
{
    Buf b(a, s.len+1);
    for (iz i = 0; i < s.len; i++) {
        u8 next = i+1<s.len && s[i]=='\\' ? s[i+1] : 0;
        i += next=='n' || next=='r' || next=='\\';
        putbyte(&b, next=='n' ? '\n' : next=='r' ? '\r' : s[i]);
    }
    return finish(&b);
}

static void printpair(Buf *b, Str key, i64 value)
{
    print(b, key);
    print(b, "=");
    print(b, value);
    print(b, "\n");
}

struct Pair {   // a line of a settings file, and what is after that
    Str key;
    Str value;
    Str rest;
};

static Pair cutpair(Arena *a, Str text)
{
    Cut line = cut(text, '\n');
    Cut pair = cut(line.head, '=');
    return {pair.head, unescape(a, pair.tail), line.tail};
}

static b32 retried(Retry *r, b32 ok, i64 now)  // 0 as it's given up
{
    r->failed = ok ? 0 : r->failed+1;
    r->due    = ok || r->failed>=SAVE_TRIES ? 0 : now+SAVE_US;
    return r->failed != SAVE_TRIES;
}

// What a settings file has for Session.throws.
static Str const throwsnames[THROWS_COUNT] = {"uncaught", "all", "none"};

static void sessionsave(Session *s)
{
    if (!s->mod || !s->settings.len || s->unread) {
        return;
    }
    Arena a = newarena(s->work);
    Buf   b(&a);
    printpair(&b, "module", s->mod->path);
    printpair(&b, "folder", s->lastfolder);
    printpair(&b, "command", s->lasttext);
    for (iz i = 0; i < s->breaks.len; i++) {
        Break *k = &s->breaks[i];
        if (k->func.data) {
            printpair(&b, "function", k->func);
        } else if (k->path.data) {
            printpair(&b, "break", k->path);
            printpair(&b, "line",  (i64)k->line);
            printpair(&b, "text",  k->text);
            print(&b, "near=");
            for (iz n = 0; n < countof(k->near.of); n++) {
                printhex(&b, k->near.of[n], 8);
            }
            print(&b, "\n");
        } else {
            printpair(&b, "at", k->at);
            print(&b, "build=");
            printhex(&b, s->mod->hash, 16);
            print(&b, "\n");
        }
        print(&b, k->off ? Str("off=1\n") : Str{});
    }
    for (iz i = 0; i < s->watches.len; i++) {
        printpair(&b, "watch", s->watches[i].text);
    }
    for (iz i = 0; i < s->answers.len; i++) {
        printpair(&b, "import",  s->answers[i].module);
        printpair(&b, "name",    s->answers[i].name);
        printpair(&b, "returns", s->answers[i].values);
    }
    if (s->throws) {
        printpair(&b, "throws", throwsnames[s->throws]);
    }
    Str path = settingsfile(s, &a, s->mod->path);  // before a is scratch
    b32 ok   = os_writefile(s->os, a, path, finish(&b));
    if (!retried(&s->save, ok, os_ticks(s->os))) {
        sessiontell(s, concat(&a, "Breakpoints and commands can't be saved, as this folder can't "
                                  "be written to: ", s->settings));
    }
}

struct Saved {
    Str           folder;
    Str           command;
    Slice<Break>  breaks;
    Slice<Watch>  watches;
    Slice<Answer> answers;
    i32           throws;
    b32           unread;  // the file is there, but can't be read now
};

// What was saved of a module. Breakpoints on instructions are only those of
// the same build.
static Saved sessionsaved(Session *s, Arena *a, Str module, u64 build)
{
    Saved r    = {};
    Str   file = s->settings.len ? settingsfile(s, a, module) : Str{};
    Str   t    = file.len ? os_readfile(s->os, a, file) : Str{};
    b32   skip = 0;
    r.unread = file.len && !t.data && os_stamp(s->os, *a, file).size>=0;
    while (t.len) {
        Pair p = cutpair(a, t);
        Str  v = p.value;
        t = p.rest;
        Break *k = r.breaks.len && !skip ? &r.breaks[r.breaks.len-1] : 0;
        if (p.key == "folder") {
            r.folder = v;
        } else if (p.key == "command") {
            r.command = v;
        } else if (p.key == "break") {
            Break b = {};
            b.path   = clone(&s->perm, v);
            r.breaks = push(a, r.breaks, b);
            skip     = 0;
        } else if (p.key=="function" && v.len) {
            Break b = {};
            b.func   = clone(&s->perm, v);
            r.breaks = push(a, r.breaks, b);
            skip     = 0;
        } else if (p.key == "at") {
            Break b = {};
            b.at     = parseint(v).val;
            r.breaks = push(a, r.breaks, b);
            skip     = 0;
        } else if (p.key=="build" && k) {
            Buf b(a, 16);
            printhex(&b, build, 16);
            skip = finish(&b) != v;
            r.breaks.len -= skip;
        } else if (p.key=="line" && k) {
            i64 line = parseint(v).val;
            k->line = line>0 && line<1<<30 ? (i32)line : 0;
        } else if (p.key=="text" && k) {
            k->text = clone(&s->perm, v);
        } else if (p.key=="near" && k) {
            for (iz n = 0; n<countof(k->near.of) && v.len>=8; n++) {
                k->near.of[n] = (u32)parsewhole(concat(a, "0x", takehead(v, 8)), 32).bits;
                v = cuthead(v, 8);
            }
        } else if (p.key=="off" && k) {
            k->off = 1;
        } else if (p.key=="watch" && v.len) {
            r.watches = push(a, r.watches, Watch{0, clone(&s->perm, v)});
        } else if (p.key == "import") {
            r.answers = push(a, r.answers, Answer{0, clone(&s->perm, v), {}, {}});
        } else if (p.key=="name" && r.answers.len) {
            r.answers[r.answers.len-1].name = clone(&s->perm, v);
        } else if (p.key=="returns" && r.answers.len) {
            r.answers[r.answers.len-1].values = clone(&s->perm, v);
        }
        for (i32 i = 0; i<THROWS_COUNT && p.key=="throws"; i++) {
            r.throws = v==throwsnames[i] ? i : r.throws;
        }
    }
    return r;
}


// Breakpoints

// Whether a breakpoint is on instructions, so that it stops in whatever call
// those are of: on one, or on a line of a library's (linepoints).
static b32 byinstructions(Session *s, i32 file, i64 at)
{
    return at || (file>=0 && !s->mod->dbg.src.files[file].own);
}

// The points that a breakpoint on a line is to the guest: that line, or for
// a library's, which has no places, instructions.
static Slice<DbgPoint> linepoints(Session *s, Arena *a, Slice<DbgPoint> r, DbgPoint p)
{
    if (p.at || !byinstructions(s, p.file, p.at)) {
        return push(a, r, p);
    }
    Slice<u32> at = linestarts(s->mod, a, p.file, p.line);
    for (iz i = 0; i < at.len; i++) {
        r = push(a, r, DbgPoint{-1, 0, at[i], p.off, p.id, 0});
    }
    return r;
}

static void breaksend(Session *s)  // tell the guest
{
    Arena           a = newarena(s->work);
    Slice<DbgPoint> r = {};
    if (!s->mod) {
        return;
    } else if (s->once.id) {
        r = linepoints(s, &a, r, s->once);
    }
    for (iz i = 0; i < s->breaks.len; i++) {
        Break *b = &s->breaks[i];
        for (iz k = 0; k<b->points.len && r.len<=RUN_POINTS; k++) {
            DbgPoint p = b->points[k];
            p.off = b->off;
            p.id  = b->id;
            r = push(&a, r, p);
        }
        if (b->stop || b->at) {
            r = linepoints(s, &a, r, DbgPoint{b->file, b->stop, b->at, b->off, b->id, 0});
        }
    }
    if (r.len > RUN_POINTS) {
        sessiontell(s, "There are too many breakpoints for all of them to work.");
    }
    runpoints(&s->mod->run, r);
}

static Near linesnear(Source *src, i32 line)
{
    static i32 const by[] = {-2, -1, 1, 2};
    Near r = {};
    for (iz i = 0; i < countof(by); i++) {
        Str is = dbgtext(sourceline(src, line+by[i]));
        r.of[i] = is.len>3 ? (u32)(hash(is)>>32) | 1 : 0;
    }
    return r;
}

// Have a breakpoint remember the text of its line, and the lines around that,
// which tell it from others of the same text.
static void breakremember(Session *s, Break *b, Source *src)
{
    b->text = clone(&s->perm, dbgtext(sourceline(src, b->line)));
    b->near = linesnear(src, b->line);
}

// How much of a line's beginning and end are another's, of a thousand: an
// edit leaves those, for the most part.
static i64 linelike(Str a, Str b)
{
    iz len = a.len<b.len ? a.len : b.len;
    iz max = a.len>b.len ? a.len : b.len;
    iz beg = 0;
    iz end = 0;
    for (; beg<len && a[beg]==b[beg]; beg++) {}
    for (; end<len-beg && a[a.len-1-end]==b[b.len-1-end]; end++) {}
    return max ? (beg+end)*1000/max : 0;
}

// Where a line of a source went in another version of it: some line from one
// to another, or none if they cross.
struct LineSpan {
    i32 lo;
    i32 hi;
};

// It's between the lines before and after it that both versions have, in the
// longest series of those.
static LineSpan linemoved(Source *was, Source *is, i32 line, Arena scratch)
{
    enum : iz { MOST = 1<<22 };  // pairs of lines to compare
    i32 n   = sourcelines(was);
    i32 m   = sourcelines(is);
    i32 beg = 0;                 // lines that are the same at the start,
    i32 end = 0;                 //   and at the end
    for (; beg<n && beg<m && sourceline(was, beg+1)==sourceline(is, beg+1); beg++) {}
    for (; end<n-beg && end<m-beg && sourceline(was, n-end)==sourceline(is, m-end); end++) {}
    iz rows = n - beg - end;
    iz cols = m - beg - end;
    if (line <= beg) {
        return {line, line};
    } else if (line > n-end) {
        return {line+m-n, line+m-n};
    } else if (rows*cols > MOST) {
        return {beg+1, m-end};
    }

    u64 *a = alloc<u64>(&scratch, rows);
    u64 *b = alloc<u64>(&scratch, cols);
    for (iz i = 0; i < rows; i++) a[i] = hash(sourceline(was, beg+1+(i32)i));
    for (iz i = 0; i < cols; i++) b[i] = hash(sourceline(is,  beg+1+(i32)i));
    iz   wide = cols + 1;
    i32 *len  = alloc<i32>(&scratch, (rows+1)*wide);  // the longest from each pair on
    for (iz i = rows-1; i >= 0; i--) {
        i32 *at = len + i*wide;
        for (iz k = cols-1; k >= 0; k--) {
            i32 skip = at[k+1]>at[k+wide] ? at[k+1] : at[k+wide];
            at[k] = a[i]==b[k] ? at[k+wide+1]+1 : skip;
        }
    }
    iz to = line - beg - 1;
    iz lo = 0;
    iz i  = 0;
    iz k  = 0;
    for (; i<rows && k<cols && i<=to;) {
        if (a[i]==b[k]) {
            if (i == to) {
                return {beg+1+(i32)k, beg+1+(i32)k};
            }
            i++;
            lo = ++k;
        } else if (len[(i+1)*wide+k] >= len[i*wide+k+1]) {
            i++;
        } else {
            k++;
        }
    }
    for (; i<rows && k<cols && a[i]!=b[k];) {
        b32 down = len[(i+1)*wide+k] >= len[i*wide+k+1];
        i += down;
        k += !down;
    }
    return {beg+1+(i32)lo, i<rows && k<cols ? beg+(i32)k : beg+(i32)cols};
}

// Where a breakpoint is in a file that was edited: at the line that is as
// it was, or if there is none, most like it, with the same ones around it.
// The nearest of those. 0 if nowhere: it takes 60% of the line's text, or
// three of the four around it, whatever became of the line. And if none of
// those around it is there, no other line may have its text.
static i32 breakfollow(Source *src, Break *b, LineSpan in)
{
    enum : i64 { SAME = 1000, NEAR = 250, ENOUGH = 600, FAR = (i64)1<<32 };
    i32 best  = 0;
    i64 most  = 0;
    b32 alone = 0;  // the best has none of those around it
    i32 twins = 0;  // lines of the same text
    b32 knows = 0;  // any of those around it
    for (iz k = 0; k < countof(b->near.of); k++) {
        knows |= b->near.of[k] != 0;
    }
    for (i32 i = in.lo; i <= in.hi; i++) {
        Near near = linesnear(src, i);
        Str  is   = dbgtext(sourceline(src, i));
        i64  like = is==b->text ? 2*SAME : is.len>3 ? linelike(is, b->text) : 0;
        b32  some = 0;
        for (iz k = 0; k < countof(near.of); k++) {
            b32 same = near.of[k] && near.of[k]==b->near.of[k];
            some |= same;
            like += same ? (i64)NEAR : 0;
        }
        twins += is == b->text;
        i64 far  = i<b->line ? b->line-i : i-b->line;
        i64 rank = like*FAR - far;
        if (like>=ENOUGH && rank>most) {
            most  = rank;
            best  = i;
            alone = !some;
        }
    }
    return knows && alone && twins!=1 ? 0 : best;
}

// The first line of a library's source from one on that has code, no more
// than two lines from it, or 0.
static i32 libraryline(Source *src, i32 line)
{
    for (i32 i = line; i<=line+2 && i<=sourcelines(src); i++) {
        if (i>0 && src->code[i]) {
            return i;
        }
    }
    return 0;
}

// Find where the calls of a breakpoint's function begin in this build.
static void breakfind(Session *s, Break *b)
{
    Module *m = s->mod;
    FnName *f = fnfind(&m->funcs, b->func);
    b->file   = f ? f->file : -1;
    b->line   = f ? f->line : 0;
    b->points = {};
    if (f) {
        b->points = fnpoints(&m->dbg, &m->funcs, f, &s->perm, newarena(s->work));
    }
}

// Find where a breakpoint goes in this build: with edited, that isn't the
// one that it was set in, whose source was may be, if it's still there.
static void breakplace(Session *s, Break *b, b32 edited, Source *was = 0)
{
    Module *m = s->mod;
    if (b->func.data) {
        breakfind(s, b);
        return;
    }
    b->file = b->path.data ? linesource(&m->dbg.src, b->path) : -1;
    b->stop = 0;
    if (b->file < 0) {
        return;
    }
    Source *src = modulesource(s->os, m, newarena(s->work), b->file);
    if (edited && src->text.data && b->text.len) {
        LineSpan in = {1, sourcelines(src)};
        if (was && dbgtext(sourceline(was, b->line))==b->text) {
            in = linemoved(was, src, b->line, newarena(s->work));
        }
        i32 line = breakfollow(src, b, in);
        if (!line) {
            return;  // its line is gone, but may come back
        }
        b->line = line;
        breakremember(s, b, src);
    }
    b->stop = m->dbg.src.files[b->file].own
            ? dbgsettle(m->dbg.scopes, m->dbg.places, b->file, b->line, b->text)
            : libraryline(src, b->line);
}

static i32 breakline(Break *b)  // where it shows
{
    return b->stop ? b->stop : b->line;
}

static b32 breakstops(Break *b)  // whether there is code for it to stop at
{
    return b->at || b->stop || b->points.len;
}

static Break *breakat(Session *s, Spot to)
{
    for (iz i = 0; i < s->breaks.len; i++) {
        Break *b = &s->breaks[i];
        if (to.at ? b->at==to.at
                  : b->path.data && b->file==to.file && breakline(b)==to.line) {
            return b;
        }
    }
    return 0;
}

static void breakschanged(Session *s)
{
    breaksend(s);
    sessionsave(s);
}

static void breakremove(Session *s, Break *b)
{
    iz i = b - s->breaks.data;
    for (; i+1 < s->breaks.len; i++) {
        s->breaks[i] = s->breaks[i+1];
    }
    s->breaks.len--;
    breakschanged(s);
}

static void breakadd(Session *s, Break b)
{
    b.id      = ++s->breakids;
    s->breaks = push(&s->perm, s->breaks, b);
    breakschanged(s);
}

// A breakpoint as one at a place is: on the instruction there, or the next
// where the guest can stop, or on the line, which may have no code.
static Break breakof(Session *s, Spot to)
{
    Module *m = s->mod;
    Break   r = {};
    r.file = -1;
    if (to.at) {
        i64 site = swashm_debugsite(m->dbg.module, (iz)to.at);
        r.at = site>0 ? site : 0;
        return r;
    }
    r.path = clone(&s->perm, m->dbg.src.files[to.file].path);
    r.line = to.line;
    breakremember(s, &r, modulesource(s->os, m, newarena(s->work), to.file));
    breakplace(s, &r, 0);
    return r;
}

// Take the breakpoint at a place away, or set one: there, or on the next
// line or instruction that can have one.
static void breaktoggle(Session *s, Spot to)
{
    Break *b = s->mod ? breakat(s, to) : 0;
    if (!b && s->mod && (to.at || to.file>=0)) {
        Break n = breakof(s, to);
        if (n.stop && n.stop!=n.line) {
            n = breakof(s, {to.file, n.stop, 0});
        }
        b = breakat(s, {n.file, n.line, n.at});
        if (!b && (n.at || n.path.data)) {
            breakadd(s, n);
            return;
        }
    }
    if (b) {
        breakremove(s, b);
    }
}

static void breakset(Session *s, Break *b, b32 on)
{
    b->off = !on;
    breakschanged(s);
}

// Stop at each call of the function of a name, as the module's table has it.
// The breakpoint's id: there is one at most for each function.
static i32 breakfunction(Session *s, Str name)
{
    for (iz i = 0; i < s->breaks.len; i++) {
        if (s->breaks[i].func.data && s->breaks[i].func==name) {
            breakset(s, &s->breaks[i], 1);
            return s->breaks[i].id;
        }
    }
    Break b = {};
    b.func = clone(&s->perm, name);
    breakplace(s, &b, 0);
    breakadd(s, b);
    return s->breakids;
}

static void breaksclear(Session *s)
{
    s->breaks.len = 0;
    breakschanged(s);
}


// Answers

struct Results {
    swashm_Val vals[8];
    i32        n;       // of them, or 0 for zeros, if there are more than fit
    b32        ok;      // else one isn't a number of its type
};

// What an import returns by the words that the user has for it.
static Results resultsof(Module *m, iz import, Str words)
{
    Results          r   = {};
    swashm_Signature sig = swashm_importinfo(m->dbg.module, import).type.sig;
    r.ok = 1;
    r.n  = sig.nresults<=countof(r.vals) ? (i32)sig.nresults : 0;
    for (i32 i = 0; i < r.n; i++) {
        Cut         c = cut(words, ' ');
        swashm_Type t = sig.results[i];
        Number      v = parsenumber(c.head, t);
        words     = c.tail;
        r.vals[i] = numberval(t, v.bits);
        r.ok     &= v.ok || !isnumber(t);  // what isn't one is null, or zero
    }
    return r;
}

// Tell the guest what imports return unasked. If it's running, it waits for
// the next stop.
static void answersend(Session *s)
{
    swashm_Module *m = s->mod->dbg.module;
    s->unsent = sessionguest(s).state == GUEST_RUNNING;
    for (iz i = 0; i<swashm_importcount(m) && !s->unsent; i++) {
        swashm_Port p = swashm_importinfo(m, i);
        Results     r = {};
        for (iz k = 0; k<s->answers.len && p.type.kind==SWASHM_EXTERN_FUNC; k++) {
            Answer *a = &s->answers[k];
            if (a->module==fromswashm(p.module) && a->name==fromswashm(p.name)) {
                r = resultsof(s->mod, i, a->values);
            }
        }
        if (p.type.kind == SWASHM_EXTERN_FUNC) {
            guestanswer(s->mod->guest, i, r.vals, r.ok ? r.n : 0, r.ok);
        }
    }
}

static void answerremove(Session *s, i32 id)
{
    iz n = 0;
    for (iz i = 0; i < s->answers.len; i++) {
        s->answers[n] = s->answers[i];
        n += s->answers[i].id != id;
    }
    s->answers.len = n;
    answersend(s);
    sessionsave(s);
}


// Input

static void sessionfeed(Session *s)  // as much of it as there is room for
{
    Guest *g = s->mod ? s->mod->guest : 0;
    while (g && s->fed<s->feed.len) {
        Str some = cuthead(s->feed, s->fed);
        some = takehead(some, some.len<FEED ? some.len : FEED);
        if (!guestwrite(g, toswashm(some), 0)) {
            return;
        }
        s->fed += some.len;
    }
    if (g && s->feedend && !s->fedend) {
        s->fedend = guestwrite(g, {}, 1);
    }
}

static b32 sessiontakes(Session *s)  // whether there may be more input
{
    return sessionruns(s) && !s->feedend;
}

static void sessioninput(Session *s, Str text)
{
    if (sessiontakes(s)) {
        Arena a = newarena(s->feedmem);
        a.beg += s->feed.len;  // it's all there is in it
        s->feed = concat(&a, s->feed.data ? s->feed : Str{(u8 *)s->feedmem->base, 0}, text);
        conput(&s->con, CON_IN, text);
        sessionfeed(s);
    }
}

static void sessioneof(Session *s)
{
    if (sessiontakes(s)) {
        s->feedend = 1;
        sessionfeed(s);
    }
}


// Stops

// The frame to show first: the innermost of the user's own, but the innermost
// of all if it's at an instruction that they chose.
static iz sessionfirst(Session *s)
{
    Dbg *d     = &s->mod->dbg;
    b32  exact = d->halt==HALT_STEP && s->how>=GO_OVER1 && s->how<=GO_OUT1;
    for (iz i = 0; i<s->breaks.len && d->halt==HALT_BREAK; i++) {
        Break *b = &s->breaks[i];
        exact |= b->id==d->haltpoint && (b->func.data || byinstructions(s, b->file, b->at));
    }
    exact |= s->stop.once && byinstructions(s, s->once.file, s->once.at);
    exact |= dbgmerged(d);  // its caller has a line, but isn't where it trapped
    iz own = -1;
    for (iz i = 0; i<s->stop.frames.len && !exact; i++) {
        DbgFrame *f = &s->stop.frames[i];
        if (f->own && f->line) {
            return i;
        }
        own = f->own && own<0 ? i : own;  // code that the compiler made has no line
    }
    iz any = 0;  // past a host function's, which is nowhere
    for (; any<s->stop.frames.len && s->stop.frames[any].at<=0; any++) {}
    return own>=0 ? own : any<s->stop.frames.len ? any : 0;
}

// Which call each frame is: the same one at two stops has the same of these,
// by those that it was called by and from where. Another call from the same
// place has it too, if there was no stop between.
static u64 *frameids(Session *s, Arena *a)
{
    Slice<DbgFrame>           f   = s->stop.frames;
    Slice<swashm_DebugFrame>  all = s->mod->dbg.frames;
    u64                      *r   = alloc<u64>(a, f.len);
    u64                       id  = (u64)(s->mod->dbg.depth - all.len);  // of those not kept
    for (iz i = f.len-1; i >= 0; i--) {
        b32 first = i+1==f.len || f[i+1].frame!=f[i].frame;  // of Wasm's frame
        iz  from  = first && f[i].frame+1<all.len ? f[i].frame+1 : -1;
        u64 is[]  = {(u64)all[f[i].frame].frame.funcidx, (u64)f[i].call,
                     from<0 ? 0 : (u64)all[from].frame.offset};
        for (iz k = 0; k < countof(is); k++) {
            id  = (id ^ is[k]) * 1111111111111111111u;
            id ^= id >> 32;
        }
        r[i] = id;
    }
    return r;
}

// Let go of the variables of calls that are over, but not of what is no
// call's own.
static Slice<Seen> seenlive(Slice<Seen> r, Slice<u64> ids)
{
    iz n = 0;
    for (iz i = 0; i < r.len; i++) {
        b32 is = r[i].kind==VARS_GLOBALS || r[i].id==SEEN_LAST;
        for (iz k = 0; k<ids.len && !is; k++) {
            is = ids[k] == r[i].id;
        }
        r[n] = r[i];
        n   += is;
    }
    r.len = n;
    return r;
}

static void printimport(Buf *b, Str module, Str name)
{
    print(b, module);
    print(b, ".");
    print(b, name);
}

static void printimport(Buf *b, swashm_Port p)
{
    printimport(b, fromswashm(p.module), fromswashm(p.name));
}

// The name of a frame's function: its own, else one that it's exported by. A
// host's has only the one that it's imported by, if the frame after it calls
// that directly.
static Str framename(Session *s, Arena *a, iz i)
{
    DbgFrame                 *f    = &s->stop.frames[i];
    Slice<swashm_DebugFrame>  all  = s->mod->dbg.frames;
    Str                       wasm = s->mod->dbg.wasm;
    Buf                       b(a, 128);
    if (f->name.len) {
        return f->name;
    } else if (!i && s->stop.halt==HALT_IMPORT) {
        printimport(&b, swashm_importinfo(s->mod->dbg.module, sessionguest(s).import));
        return finish(&b);
    } else if (all[f->frame].frame.funcidx >= 0) {
        Slice<WasmExport> e = s->mod->exports;
        for (iz k = 0; k < e.len; k++) {
            if (e[k].index == all[f->frame].frame.funcidx) {
                return e[k].name;
            }
        }
        print(&b, "function ");
        print(&b, (i64)all[f->frame].frame.funcidx);
        return finish(&b);
    }
    DwCur c = {wasm, f->frame+1<all.len ? (iz)all[f->frame+1].frame.offset : -1};
    u64 op = dwint(&c, 1);
    u64 to = op==WASM_CALL || op==WASM_TAILCALL ? dwuleb(&c) : (u64)-1;
    for (iz k = 0; k<swashm_importcount(s->mod->dbg.module) && !c.bad; k++) {
        swashm_Port p = swashm_importinfo(s->mod->dbg.module, k);
        if (p.type.kind==SWASHM_EXTERN_FUNC && !to--) {
            printimport(&b, p);
            return finish(&b);
        }
    }
    return "a function of the host";
}

// Which of the frames will catch what it threw, or end with it, or -1. Where
// the handler's function was inlined, it's the one that has it.
static iz sessiontaker(Session *s)
{
    Thrown *t  = &s->mod->dbg.thrown;
    b32     is = t->will==WILL_CATCH || t->will==WILL_TERMINATE || t->will==WILL_DIE;
    iz      r  = -1;
    for (iz i = 0; i<s->stop.frames.len && t->frame>=0 && is; i++) {
        b32 in = s->stop.frames[i].frame == t->frame;
        r = in && (r<0 || s->stop.frames[r].name!=t->to.func) ? i : r;
    }
    return r;
}

static Str stopnote(Stop *s, iz frame)  // what a frame of the stack is told to do, if anything
{
    return frame==s->taker ? s->takes : Str{};
}

static void sessionstopped(Session *s, GuestStatus *st)
{
    Dbg   *d = &s->mod->dbg;
    Arena  a = newarena(s->stopmem);
    s->stop.n++;
    s->stop.halt   = d->halt;
    s->stop.once   = d->halt==HALT_BREAK && d->haltpoint==BREAK_ONCE;
    s->stop.frames = dbgframes(d, &a);
    s->stop.ids    = {frameids(s, &a), s->stop.frames.len, s->stop.frames.len};
    s->stop.more   = d->depth - d->frames.len;
    s->stop.names  = {};
    for (iz i = 0; i < s->stop.frames.len; i++) {
        Str name = framename(s, &a, i);
        s->stop.names = push(&a, s->stop.names, name);
    }
    s->seenwas     = seenlive(s->seenwas, s->stop.ids);
    s->seen        = seenlive(s->seen,    s->stop.ids);
    s->stop.first  = sessionfirst(s);
    s->stop.frame  = s->stop.first;
    s->stop.did    = {};
    s->stop.taker  = -1;
    s->stop.takes  = {};
    s->pausing     = 0;
    s->entry      &= d->halt == HALT_IMPORT;  // that is only on the way
    swashm_DebugEvent *e = st->event;
    if (d->halt == HALT_TRAP) {
        s->stop.did = dbgwhy(d, &a, e);
    } else if (d->halt == HALT_THROW) {
        Thrown t = d->thrown;
        placecatch(s->os, s->mod, newarena(s->work), &t);
        Buf did(&a, 512);
        printthrew(&did, &d->src, &t, 0);
        s->stop.did   = finish(&did);
        s->stop.taker = sessiontaker(s);
        Buf how(&a, 256);
        print(&how, t.will==WILL_CATCH ? Str("takes it at ") : t.will==WILL_DIE ? Str() : "calls ");
        printtaker(&how, &d->src, &t, t.to.file);
        s->stop.takes = finish(&how);
    }
    if (dbgmerged(d)) {
        sessiontell(s, "This trap has no line, as clang merged it with others of its function. "
                       "To see its line, build with -fno-sanitize-merge, or have its own "
                       "statement: [[clang::nomerge]] __builtin_trap();");
    }
    if (s->unsent) {
        answersend(s);
    }
    if (s->once.id && d->halt!=HALT_IMPORT) {
        s->once = {};
        breaksend(s);
    }
    s->shows++;
}

static void sessionthrows(Session *s, i32 how)  // which throws are to stop it (THROWS_*)
{
    s->throws = how;
    s->chosen = 1;
    if (s->mod) {
        runthrows(&s->mod->run, how);
    }
    sessionsave(s);
}

static void sessionlook(Session *s, iz i)  // look at another
{
    if (s->stop.halt && i>=0 && i<s->stop.frames.len) {
        s->stop.frame = i;
        s->shows++;
    }
}

// A place as FILE:LINE, or without a source, by its offset if it has one.
static void printplace(Buf *b, Str path, i32 line, i64 at)
{
    if (path.data && line) {
        print(b, basename(path));
        print(b, ":");
        print(b, (i64)line);
    } else if (path.data) {
        print(b, basename(path));  // of code that the compiler made
    } else if (at > 0) {
        print(b, "0x");
        printhex(b, (u64)at, 6);
    }
}

static void printbreak(Buf *b, Break *k)  // what it's on
{
    if (k->func.data) {
        print(b, k->func);
        print(b, find(k->func, "(")<0 ? Str("()") : Str{});  // the linker's names have it
    } else {
        printplace(b, k->path, breakline(k), k->at);
    }
}

static void printframe(Buf *b, Session *s, DbgFrame *f)  // its place
{
    Str path = f->file<0 ? Str{} : s->mod->dbg.src.files[f->file].path;
    printplace(b, path, f->line, f->at);
}

static DbgFrame *sessionframe(Session *s)  // that is looked at, null if it isn't stopped
{
    b32 is = s->stop.halt && s->stop.frame<s->stop.frames.len;
    return is ? &s->stop.frames[s->stop.frame] : 0;
}

static void sessionunstop(Session *s)  // it goes on
{
    s->stop.halt  = HALT_NONE;
    s->stop.since = os_ticks(s->os);
}

static void sessionforget(Session *s)  // or is over, and another will begin
{
    s->stop.halt       = HALT_NONE;
    s->stop.did        = {};
    s->stop.frames.len = 0;
    s->stop.frame      = 0;
}

// Whether the frames of the last stop are to show: while it lasts, and as the
// program goes on from it. Most steps are over in no time.
static b32 sessionshows(Session *s)
{
    i32 state = sessionstate(s);
    return state==AT_STOPPED || (state==AT_RUNNING && s->stop.frames.len);
}


// Values

struct Look {   // at a frame, for as long as the program stays there
    b32      ok;
    b32      own;     // it's by the source, else by Wasm's names
    DwView   dw;
    WasmView wasm;
};

static Look lookat(Session *s, DbgFrame *f)  // in Session.work and .views[0]
{
    Look  r = {};
    Dbg  *d = &s->mod->dbg;
    Arena a = newarena(s->work);
    if (f->call >= 0) {
        // Swashm needs this much to find a function's operands again
        iz size = swashm_debugfunc(d->module, d->frames[f->frame].frame.funcidx).size;
        iz need = (SWASHM_LOAD_PERM_PER_BYTE_DEBUG + SWASHM_LOAD_SCRATCH_PER_BYTE)*size +
                  SWASHM_LOAD_SCRATCH_FIXED + (1<<16);
        Arena b = newarena(s->views[0]);
        r.ok     = r.own = 1;
        r.dw     = frameview(d, &a, carve(&b, need), f);
        r.dw.hex = s->hex;
    } else if (d->frames[f->frame].frame.funcidx >= 0) {
        r.ok       = 1;
        r.wasm     = framewasm(d, sessionguest(s).store, &a, newarena(s->views[0]), f);
        r.wasm.hex = s->hex;
    }
    return r;
}

static i64 *lookwork(Look *k)  // what is left of what may be read
{
    return k->own ? &k->dw.d->work : &k->wasm.work;
}

// What an expression comes to: its row, and those within that are open.
static Slice<DwRow> lookpath(Session *s, Arena *perm, Look *k, Str path, Slice<DwOpen> open)
{
    Arena c = newarena(s->views[1]);
    return !k->ok ? Slice<DwRow>{} : k->own ? dwlistpath(&k->dw, perm, c, path, open)
                                            : wasmlistpath(&k->wasm, perm, c, path, open);
}

// The watches, each with what is open of it. None takes what all the rest
// would need, as a search of a large map may.
static Slice<DwRow> lookwatches(Session *s, Arena *perm, Look *k, Slice<DwOpen> open)
{
    Slice<DwRow> r    = {};
    i64          left = 4*(i64)DW_LOOK;
    for (iz i = 0; i < s->watches.len; i++) {
        Watch *w    = &s->watches[i];
        i64    most = left/2<DW_LOOK ? left/2 : (i64)DW_LOOK;
        *lookwork(k) = most;
        Slice<DwRow> rows = lookpath(s, perm, k, w->text, open);
        left -= most - (*lookwork(k)<0 ? 0 : *lookwork(k));
        if (!rows.len) {
            DwRow none = {};
            none.name = none.path = w->text;
            rows = push(perm, rows, none);
        }
        for (iz n = 0; n < rows.len; n++) {
            rows[n].entry = w->id;
            r = push(perm, r, rows[n]);
        }
    }
    return r;
}

static Slice<DwRow> lookrows(Session *s, Arena *perm, Look *k, i32 kind, Slice<DwOpen> open)
{
    Arena c = newarena(s->views[1]);
    if (kind == VARS_WATCHES) {
        return lookwatches(s, perm, k, open);
    } else if (!k->ok) {
        return {};
    } else if (kind == VARS_GLOBALS) {
        return k->own ? dwlistglobals(&k->dw, perm, c, open)
                      : wasmlistglobals(&k->wasm, perm, c, open);
    }
    return k->own ? dwlistvars(&k->dw, perm, c, open) : wasmlistvars(&k->wasm, perm, c, open);
}

static Str rowvalue(DwRow *r)  // or why there is none
{
    return r->why.len ? r->why : r->value;
}

// What an expression is in the frame that is looked at.
static Slice<DwRow> sessioneval(Session *s, Arena *perm, Str path)
{
    DbgFrame *f = sessionframe(s);
    if (!f || sessionstate(s)!=AT_STOPPED) {
        return {};
    }
    Look k = lookat(s, f);
    return lookpath(s, perm, &k, path, {});
}

static Map<Str> *seencopy(Arena *a, Map<Str> *m)
{
    if (!m) {
        return 0;
    }
    Map<Str> *r = alloc<Map<Str>>(a);
    r->key = clone(a, m->key);
    r->val = clone(a, m->val);
    for (iz i = 0; i < countof(m->child); i++) {
        r->child[i] = seencopy(a, m->child[i]);
    }
    return r;
}

static Seen *seenof(Slice<Seen> r, i32 kind, u64 id)  // or null
{
    for (iz i = 0; i < r.len; i++) {
        if (r[i].id==id && r[i].kind==kind) {
            return &r[i];
        }
    }
    return 0;
}

static Seen *seennow(Session *s, i32 kind, u64 id)  // it's made if there's none
{
    if (!seenof(s->seen, kind, id)) {
        s->seen = push(&s->vararena, s->seen, Seen{kind, id, 0});
    }
    return seenof(s->seen, kind, id);
}

// Another stop: what was seen at the last ones goes on from there, in
// memory of its own.
static void seennext(Session *s)
{
    s->varturn  = !s->varturn;
    s->varstop  = s->stop.n;
    s->vararena = newarena(s->varmem[s->varturn]);
    for (iz i = 0; i < countof(s->vars); i++) {
        s->vars[i].rows  = {};  // those of a pane that is behind may be in there
        s->vars[i].edits = -1;
    }
    Arena      *a = &s->vararena;
    Slice<Seen> r = {};
    for (iz i = 0; i < s->seen.len; i++) {
        r = push(a, r, s->seen[i]);
    }
    for (iz i = 0; i < s->seenwas.len; i++) {
        Seen *was = &s->seenwas[i];
        r = seenof(s->seen, was->kind, was->id) ? r : push(a, r, *was);
    }
    for (iz i = 0; i < r.len; i++) {
        r[i].values = seencopy(a, r[i].values);
    }
    s->seenwas = r;
    s->seen    = {};
}

// A row by what it's of, to know it by at another stop: by the entry of its
// variable, as the name may be another's meanwhile, and by whether it's in
// hexadecimal. Null if there's no telling.
static Str seenkey(Session *s, Arena *a, DwRow *r, Str root)
{
    iz at = root.len ? find(r->path, root) : -1;
    if (at < 0) {
        return {};
    }
    Buf b(a, 32);
    print(&b, s->hex ? Str("x") : Str("d"));
    print(&b, (i64)r->entry);
    print(&b, " ");
    print(&b, r->entry ? takehead(r->path, at) : r->path);
    print(&b, r->entry ? cuthead(r->path, at+root.len) : Str{});
    return finish(&b);
}

// Which rows have another value than when the user saw them last. That is in
// the same call, or for a watch in one that they haven't seen yet, or of what
// is no call's own, at the last stop. Where a watch comes to nothing, it keeps
// what it was before.
static b32 *seenrows(Session *s, VarRows *v, i32 kind, u64 id)
{
    Arena *a    = &s->vararena;
    b32   *r    = alloc<b32>(a, v->rows.len);
    Seen  *here = seenof(s->seenwas, kind, id);
    Seen  *last = kind==VARS_WATCHES ? seenof(s->seenwas, kind, SEEN_LAST) : 0;
    Str    root = {};
    for (iz i = 0; i < v->rows.len; i++) {
        DwRow *row = &v->rows[i];
        root = row->depth ? root : row->path;
        Str key = seenkey(s, a, row, root);
        Str is  = rowvalue(row);
        if (!key.data) {
            continue;
        }
        Seen *was = here && !row->shared ? here : last;
        Str  *had = was ? upsert(&was->values, key, (Arena *)0) : 0;
        if (kind==VARS_WATCHES && row->why.len) {
            is = had ? *had : Str{};
        }
        r[i] = had && *had!=is;
        if (is.data) {
            *upsert(&seennow(s, kind, id)->values, key, a) = is;
        }
        if (is.data && kind==VARS_WATCHES) {
            *upsert(&seennow(s, kind, SEEN_LAST)->values, key, a) = is;
        }
    }
    return r;
}

// The watches without a stop to look at: as they were at the last one, as
// long as that shows, and else alone. The user may add some meanwhile.
static void watchesheld(Session *s, VarRows *v)
{
    b32 keep = sessionshows(s) && v->stop==s->stop.n;
    if (v->edits==s->edits && (keep || !v->stop)) {
        return;
    }
    Slice<DwRow> was  = keep ? v->rows : Slice<DwRow>{};
    b32         *had  = v->changed;
    b32         *is   = alloc<b32>(&s->vararena, was.len+s->watches.len);
    Slice<DwRow> rows = {};
    for (iz i = 0; i < s->watches.len; i++) {
        Watch *w = &s->watches[i];
        iz     n = rows.len;
        for (iz k = 0; k < was.len; k++) {
            if (was[k].entry == w->id) {
                is[rows.len] = had[k];
                rows = push(&s->vararena, rows, was[k]);
            }
        }
        if (rows.len == n) {
            DwRow r = {};
            r.name  = r.path = w->text;
            r.entry = w->id;
            rows    = push(&s->vararena, rows, r);
        }
    }
    v->stop    = keep ? v->stop : 0;
    v->edits   = s->edits;
    v->rows    = rows;
    v->changed = is;
}

// The variables of the frame that is looked at, the globals of its source,
// or the watches there (VARS_*). They stay as they are until the next stop,
// another frame, or a change of what is to show.
static VarRows *sessionvars(Session *s, i32 kind)
{
    VarRows  *v = &s->vars[kind];
    DbgFrame *f = sessionframe(s);
    if (!f || sessionstate(s)!=AT_STOPPED) {
        if (kind == VARS_WATCHES) {
            watchesheld(s, v);
        }
        return v;
    } else if (v->stop==s->stop.n && v->frame==s->stop.frame && v->edits==s->edits) {
        return v;
    } else if (s->varstop != s->stop.n) {
        seennext(s);
    }
    Look k  = lookat(s, f);
    u64  id = s->stop.ids[s->stop.frame];
    if (kind == VARS_GLOBALS) {
        id = k.own && k.dw.unit ? (u64)(k.dw.unit - k.dw.d->units.data) + 1 : 0;
    }
    v->stop    = s->stop.n;
    v->frame   = s->stop.frame;
    v->edits   = s->edits;
    v->rows    = lookrows(s, &s->vararena, &k, kind, v->open);
    v->changed = seenrows(s, v, kind, id);
    return v;
}

// Open a path, to show so many rows of it, or close it (0).
static void sessionexpand(Session *s, i32 kind, Str path, iz most)
{
    Slice<DwOpen> *open = &s->vars[kind].open;
    iz             i    = 0;
    for (; i<open->len && open->data[i].path!=path; i++) {}
    s->edits++;
    if (i<open->len && most) {
        open->data[i].most = most;
    } else if (i < open->len) {
        open->data[i] = open->data[open->len-1];
        open->len--;
    } else if (most) {
        *open = push(&s->perm, *open, DwOpen{clone(&s->perm, path), most});
    }
}

static iz sessionopened(Session *s, i32 kind, Str path)  // the rows of it to show, or 0
{
    Slice<DwOpen> open = s->vars[kind].open;
    iz            r    = 0;
    for (iz i = 0; i < open.len; i++) {
        r = open[i].path==path ? open[i].most : r;
    }
    return r;
}

static void sessionhex(Session *s, b32 on)
{
    s->hex = on;
    s->edits++;
}

// Take the user's rules for values anew, if they edited them. As the program
// runs, which has the module's memory then, that is put off to its next stop.
static void sessionviews(Session *s)
{
    Module *m     = s->mod;
    i32     state = sessionstate(s);
    s->viewsdue = state!=AT_STOPPED && state!=AT_READY;
    if (s->viewsdue) {
        return;
    }
    b32 told = m->viewerr.len && s->notice==m->viewerr;
    if (moduleviews(s->os, m, newarena(s->work))) {
        s->edits++;
        s->seen    = {};  // what the rules before made of values, which says
        s->seenwas = {};  //   nothing of a change
        if (told || m->viewerr.len) {
            sessiontell(s, m->viewerr);
        }
    }
}


// Watches

static Watch *watchof(Session *s, i32 id)  // or null
{
    for (iz i = 0; i < s->watches.len; i++) {
        if (s->watches[i].id == id) {
            return &s->watches[i];
        }
    }
    return 0;
}

static i32 watchnamed(Slice<Watch> all, Str text)  // the id of the one with a text, or 0
{
    for (iz i = 0; i < all.len; i++) {
        if (all[i].text == text) {
            return all[i].id;
        }
    }
    return 0;
}

static i32 watchadd(Session *s, Str text)  // its id, 0 if there's no text
{
    text = trim(text);
    if (!text.len) {
        return 0;
    }
    s->watches = push(&s->perm, s->watches, Watch{++s->breakids, clone(&s->perm, text)});
    s->edits++;
    sessionsave(s);
    return s->breakids;
}

static void watchremove(Session *s, i32 id)
{
    iz n = 0;
    for (iz i = 0; i < s->watches.len; i++) {
        s->watches[n] = s->watches[i];
        n += s->watches[i].id != id;
    }
    if (n < s->watches.len) {
        s->watches.len = n;
        s->edits++;
        sessionsave(s);
    }
}

static void watchset(Session *s, i32 id, Str text)  // empty to remove it
{
    Watch *w = watchof(s, id);
    text = trim(text);
    if (!text.len) {
        watchremove(s, id);
    } else if (w && w->text!=text) {
        *w = {++s->breakids, clone(&s->perm, text)};  // the values so far weren't its
        s->edits++;
        sessionsave(s);
    }
}

static void watchesclear(Session *s)
{
    s->watches.len = 0;
    s->edits++;
    sessionsave(s);
}


// Running

static void sessionkeep(Session *s)  // the user's command, if it's this module's
{
    if (s->mod && !s->cmd.err.len && samepath(s->cmd.path, s->mod->path)) {
        s->lastfolder = clone(&s->perm, s->cmd.folder);
        s->lasttext   = clone(&s->perm, s->cmd.text);
        sessionsave(s);
    }
}

static void sessioncommand(Session *s, Str folder, Str text)  // the user edited it
{
    if (text!=s->cmd.text || folder!=s->cmd.folder) {
        folder = clone(&s->perm, folder);  // they may be the last one's
        text   = clone(&s->perm, text);
        Arena a = newarena(s->cmdmem);
        s->cmd  = commandparse(&a, folder, text);
        s->commands++;
        sessionkeep(s);
    }
}

static void sessionresult(Session *s, Str text)
{
    Arena a   = newarena(s->endmem);
    s->result = clone(&a, text);
}

// Why no function of a module is called: none is named, which is null, or
// exported by that name.
static Str exportwhy(Arena *a, Module *m, Str name)
{
    enum : iz { MOST = 12 };  // names
    swashm_Module *sm = m->dbg.module;
    iz             n  = 0;
    Buf            b(a);
    print(&b, name.data ? Str("It exports no function ")
                        : "This module has no _start. To call an export, add its name and "
                          "arguments to the command");
    print(&b, name);
    for (iz i = 0; i < swashm_exportcount(sm); i++) {
        swashm_Port p = swashm_exportinfo(sm, i);
        if (p.type.kind==SWASHM_EXTERN_FUNC && n++<MOST) {
            print(&b, n>1 ? Str(", ") : Str(". It has "));
            print(&b, fromswashm(p.name));
        }
    }
    print(&b, n>MOST ? Str(", ...") : Str("."));
    return n ? finish(&b)
             : "This module exports no function at all. To have the linker keep one, give it "
               "-Wl,--export=NAME, or the function __attribute((export_name(\"NAME\"))).";
}

// What the run ended by, or null. What was thrown last may be another, by what
// the first destroyed on its way out, which caught that itself.
static RunThrown *thrownout(Session *s)
{
    RunThrown *r = 0;
    for (iz i = 0; i < s->thrown->len; i++) {
        RunThrown *t   = s->thrown->sorted[i];
        b32        out = t->what.will==WILL_LEAVE || t->what.will==WILL_UNKNOWN;
        r = out && (!r || t->n>r->n) ? t : r;
    }
    return r;
}

static Str thrownlast(Session *s, Arena *a)  // as the run ended by that
{
    Buf b(a, 512);
    printthrew(&b, &s->mod->dbg.src, &thrownout(s)->what, 1);
    return finish(&b);
}

// Say how a run ended.
static void sessionover(Session *s, GuestStatus *st)
{
    Arena a = newarena(s->work);
    Buf   b(&a);
    b32   call = s->phase==PHASE_CALL && s->job.conf.nargs>1 && guestentry(s->mod->guest)<0;
    i32   end  = st->result.status;
    Str   why  = st->message.len     ? fromswashm(st->message)
               : end==SWASHM_EXCEPTION && thrownout(s) ? thrownlast(s, &a)
               : end && s->stop.did.len ? s->stop.did
               : faultwords(end, st->result.trap, st->result.message);
    s->phase = PHASE_OVER;
    s->once  = {};
    sessionforget(s);
    switch (st->why) {
    case END_RETURN:
        if (call) {
            print(&b, fromswashm(s->job.conf.args[1]));
            print(&b, st->nresults ? Str(" returned ") : Str(" returned"));
            printvals(&b, st->results, st->nresults, 1);
            break;
        } else if (guestentry(s->mod->guest) < 0) {
            print(&b, "Nothing was called");
            sessiontell(s, exportwhy(&a, s->mod, {}));
            break;
        }  // fallthrough
    case END_EXIT:
        print(&b, "Exited with ");
        print(&b, (i64)(i32)st->exitcode);
        break;
    case END_KILLED:
        print(&b, "Stopped");
        break;
    default:
        print(&b, st->why==END_LINK ? Str("It couldn't begin: ") : Str("It "));
        print(&b, why);
    }
    sessionresult(s, finish(&b));
    if (st->why == END_LINK) {
        sessiontell(s, finish(&b));
    }
}

// The offset to show of a module before it runs: where its main begins, or
// the export that the command names, or else any code of the user's own. 0 if
// there is none.
static i64 sessionfront(Session *s)
{
    Module         *m    = s->mod;
    Slice<DbgPlace> own  = m->dbg.places;
    b32             call = guestentry(m->guest)<0 && s->job.conf.nargs>1;
    i64             at   = m->main;
    if (call) {
        at = functionfirst(m, functionbehind(m, fromswashm(s->job.conf.args[1])));
    }
    return at>0 && (!own.len || dbgplaceat(own, at)) ? at : own.len ? own[0].at : 0;
}

// Stop once at an offset where a function begins: at its first line, though
// the code there may be of a call put inline in that, else the instruction.
static void sessiononce(Session *s, i64 at)
{
    DbgPlace *p = at>0 ? dbgplaceat(s->mod->dbg.places, at) : 0;
    b32       l = p && p->flags&PLACE_BREAK;
    s->once = {};
    s->once.file = l ? p->file : -1;
    s->once.line = l ? p->line : 0;
    s->once.at   = l ? 0 : at;
    s->once.id   = at>0 ? (i32)BREAK_ONCE : 0;
    breaksend(s);
}

// Stop at the goal, if any, once. 0 if there is no code to stop at.
static b32 sessiontogoal(Session *s)
{
    Break b    = s->goal.b;
    b32   some = b.path.data || b.at;
    b32   is   = s->goal.build==s->mod->hash && (b.at || b.stop);
    s->goal = {};
    s->once = {};
    if (is) {
        s->once = {b.file, b.stop, b.at, 0, BREAK_ONCE, 0};
    } else if (some) {
        sessiontell(s, b.at ? Str("That instruction was in another build of the module.")
                            : Str("There is no code on that line, nor soon after it."));
    }
    breaksend(s);
    return is || !some;
}

// Take room in a module's memory for so many bytes of arguments, zeroed: the
// offset, or -1. A few go on its stack, as a caller's own would be, and more
// into pages of their own. The module's allocator may take those for free,
// as it looks at the memory's size, so they are the second choice.
static i64 argumentroom(Module *m, swashm_Instance *inst, swashm_Memory *mem, iz need)
{
    enum : i64 { FEW = 1<<14, SPARE = 1<<12 };  // of the stack, and what is left of it
    i32            i   = globalnamed(m->dbg.module, "__stack_pointer");
    swashm_Global *sp  = i<0 ? 0 : swashm_globalof(inst, i);
    swashm_Val     v   = sp ? swashm_globalget(sp) : swashm_Val{};
    i64            at  = v.type==SWASHM_I32 ? (i64)(u32)v.as.i32
                       : v.type==SWASHM_I64 ? v.as.i64 : 0;
    Str            all = fromswashm(swashm_membytes(mem));
    if (need<=FEW && at>=need+SPARE && at<=all.len) {
        i64 to = (at - need) & ~(i64)15;
        if (!swashm_globalset(sp, numberval(v.type, (u64)to))) {
            __builtin_memset(all.data+to, 0, (uz)need);
            return to;
        }
    }
    i64 had = swashm_memgrow(mem, (u64)((need + 0xffff) >> 16));
    return had<0 ? -1 : had*65536;
}

// Call the export that the command names, now that there's an instance.
static void sessioncall(Session *s)
{
    Module      *m    = s->mod;
    GuestStatus  st   = gueststatus(m->guest);
    Arena        a    = newarena(s->work);
    swashm_Str   name = s->job.conf.args[1];
    iz           exp  = swashm_exportindex(m->dbg.module, name);
    swashm_Port  port = exp<0 ? swashm_Port{} : swashm_exportinfo(m->dbg.module, exp);
    if (exp<0 || port.type.kind!=SWASHM_EXTERN_FUNC) {
        s->phase = PHASE_OVER;
        sessiontell(s, exportwhy(&a, m, fromswashm(name)));
        return;
    }

    swashm_Extern mem = {};
    mem.kind      = SWASHM_EXTERN_MEMORY;
    mem.as.memory = swashm_memoryof(st.instance, 0);
    b32 wide = mem.as.memory && swashm_externtype(mem).flags&SWASHM_ADDR64;
    ExportArgs e = exportargs(s->os, &a, s->job.folder, s->job.conf.args+2,
                              s->job.quoted+2, s->job.conf.nargs-2, &port, wide);
    if (e.need && !e.err.len) {
        i64 to = mem.as.memory ? argumentroom(m, st.instance, mem.as.memory, e.need) : -1;
        e.err = !mem.as.memory ? Str("It has no memory to put these arguments in.")
              : to<0 ? Str("Its memory can't grow enough for these arguments.") : Str{};
        Str all = mem.as.memory ? fromswashm(swashm_membytes(mem.as.memory)) : Str{};
        for (i32 i = 0; i<e.n && !e.err.len; i++) {
            if (e.bytes[i].data) {
                copybytes(all.data+to+e.offs[i], e.bytes[i].data, e.bytes[i].len);
                e.vals[i] = numberval(e.vals[i].type, (u64)(to + e.offs[i]));
            }
        }
    }
    if (e.err.len) {
        s->phase = PHASE_OVER;
        sessiontell(s, e.err);
        return;
    }
    if (s->entry) {
        sessiononce(s, functionfirst(m, functionbehind(m, fromswashm(name))));
    }
    s->entry = 0;
    s->phase = PHASE_CALL;
    if (!runcall(&m->run, exp, e.vals, e.n)) {
        s->phase = PHASE_OVER;
        sessiontell(s, "It can't be called.");
    } else if (s->pausing) {
        runpause(&m->run);  // which the making of the instance didn't come to
    }
}

// Say which globals a module imports: as nothing defines those, they are 0,
// and so is the stack pointer if that is among them. Null for none.
static Str zeroglobals(Session *s, Module *m)
{
    Arena a = newarena(s->work);
    Buf   b(&a);
    for (iz i = 0; i < swashm_importcount(m->dbg.module); i++) {
        swashm_Port p = swashm_importinfo(m->dbg.module, i);
        if (p.type.kind == SWASHM_EXTERN_GLOBAL) {
            print(&b, b.len ? Str(", ") : Str("Nothing defines these globals, so they are 0: "));
            printimport(&b, p);
        }
    }
    return finish(&b);
}

// Whether it's the user who says what a run is to begin with: the module has
// no _start, but functions that can be called.
static b32 sessioncalls(Session *s)
{
    Module *m = s->mod;
    b32     r = 0;
    for (iz i = 0; i<swashm_exportcount(m->dbg.module) && guestentry(m->guest)<0 && !r; i++) {
        swashm_Port p = swashm_exportinfo(m->dbg.module, i);
        r = exportcalls(&p);
    }
    return r;
}

// Run the job, whose module is there and has no instance.
static void sessionbegin(Session *s)
{
    Module *m = s->mod;
    sessionviews(s);
    conclear(&s->con);
    runclear(&m->run, s->thrown);
    s->feed    = {};
    s->fed     = 0;
    s->fedend  = 0;
    s->pausing = 0;
    s->result  = {};
    s->how     = GO_ON;
    s->seen    = {};
    s->seenwas = {};
    s->feedend = s->job.input.data != 0;
    if (s->unsent) {
        answersend(s);
    }

    i64         start = guestentry(m->guest);
    GuestConfig c     = runconfig(&m->run, s->job.conf);
    c.nargs = start<0 ? 1 : c.nargs;
    c.stubs = STUB_STOP;
    if (!guestconfig(m->guest, &c)) {
        sessiontell(s, "The arguments and variables are too long.");
        return;
    }
    if (s->entry && start>=0) {
        sessiononce(s, m->main);
        s->entry = 0;
    } else if (!sessiontogoal(s)) {
        return;
    }
    Str zero = zeroglobals(s, m);
    if (zero.len) {
        sessiontell(s, zero);
    }
    s->phase = start<0 ? PHASE_MAKE : PHASE_CALL;
    if (!runcall(&m->run, start, 0, 0)) {
        s->phase = PHASE_NONE;
        sessiontell(s, "Can't start a thread to run it.");
        return;
    }
    runwait(&m->run);
}

static void loaderrun(void *arg)  // on its own thread
{
    Loader *l  = (Loader *)arg;
    Os     *os = l->os;
    __atomic_store_n(&l->done, moduleload(os, l->path), __ATOMIC_RELEASE);
    os_wake(os);  // and by now l may be the next module's
}

static void guestchanged(void *ctx)  // on the guest's thread
{
    os_wake(((Session *)ctx)->os);
}

static void sessionremember(Session *s, Str path)  // the first of the recent ones
{
    Slice<Str> r = push(&s->perm, Slice<Str>{}, clone(&s->perm, path));
    for (iz i = 0; i<s->recent.len && r.len<RECENT; i++) {
        if (!samepath(s->recent[i], path)) {
            r = push(&s->perm, r, s->recent[i]);
        }
    }
    s->recent = r;
}

static void sessionrecent(Session *s, Str path)  // the last of those, unless it's there
{
    for (iz i = 0; i < s->recent.len; i++) {
        if (samepath(s->recent[i], path)) {
            return;
        }
    }
    if (s->recent.len < RECENT) {
        s->recent = push(&s->perm, s->recent, clone(&s->perm, path));
    }
}

// Whether a module's last command may be its next: it's still that one's, and
// its folder is there.
static b32 usable(Session *s, Arena scratch, Saved *was, Str module)
{
    Command c = commandparse(&scratch, was->folder, was->command);
    return was->folder.len && !c.err.len && samepath(c.path, module) &&
           os_isfolder(s->os, scratch, was->folder);
}

// Take in what was saved of the module: its breakpoints, what its imports
// return, and the command that it last ran by. The user may have set more
// since. If the file can't be read now, it's to be tried again.
static void sessionrestore(Session *s)
{
    Module *m     = s->mod;
    Arena   a     = newarena(s->work);
    Saved   saved = sessionsaved(s, &a, m->path, m->hash);
    s->unread = saved.unread;
    if (!retried(&s->read, !saved.unread, os_ticks(s->os))) {
        sessiontell(s, concat(&a, "The breakpoints and the command of this module can't be read, "
                                  "and won't be saved: ", settingsfile(s, &a, m->path)));
    }
    Slice<Break>  breaks  = {};
    Slice<Watch>  watches = {};
    Slice<Answer> answers = {};
    for (iz i = 0; i < saved.breaks.len; i++) {
        saved.breaks[i].id = ++s->breakids;
        breaks = push(&s->perm, breaks, saved.breaks[i]);
    }
    for (iz i = 0; i < s->breaks.len; i++) {
        breaks = push(&s->perm, breaks, s->breaks[i]);
    }
    for (iz i = 0; i < saved.watches.len; i++) {
        watches = push(&s->perm, watches, Watch{++s->breakids, saved.watches[i].text});
    }
    for (iz i = 0; i < s->watches.len; i++) {
        Watch w = s->watches[i];
        watches = watchnamed(watches, w.text) ? watches : push(&s->perm, watches, w);
    }
    for (iz i = 0; i < saved.answers.len; i++) {
        saved.answers[i].id = ++s->breakids;
        answers = push(&s->perm, answers, saved.answers[i]);
    }
    for (iz i = 0; i < s->answers.len; i++) {
        answers = push(&s->perm, answers, s->answers[i]);
    }
    s->breaks  = breaks;
    s->watches = watches;
    s->answers = answers;
    s->throws  = s->chosen ? s->throws : saved.throws;
    s->edits++;

    // If only the module was named, what is meant is that last command, which
    // may have taken some work
    Loader *l    = &s->loader;
    Words   w    = commandwords(&a, l->text);
    b32     bare = w.words.len==1 && !w.input.data &&
                   s->cmd.text==l->text && s->cmd.folder==l->folder;
    if (bare && usable(s, a, &saved, m->path)) {
        sessioncommand(s, saved.folder, saved.command);
        Arena j = newarena(s->jobmem);
        s->job  = commandparse(&j, s->cmd.folder, s->cmd.text);
    }
}

static Source *sourcewas(Session *s, Module *old, Str path)  // if that has read it, or null
{
    i32     file = old ? linesource(&old->dbg.src, path) : -1;
    Source *r    = file<0 ? 0 : &old->sources[file];
    return r && r->text.data ? r : 0;
}

// Find where all of the breakpoints go in the module that was just loaded,
// and the goal. If it's another build of the last, which is old, those on
// instructions are gone. Two that are on one line now are one.
static void breaksplace(Session *s, b32 edited, Module *old)
{
    iz n = 0;
    for (iz i = 0; i < s->breaks.len; i++) {
        Break b = s->breaks[i];
        if (b.at && old) {
            sessiontell(s, "Another build of the module is loaded. The breakpoints on "
                           "instructions of the last one are gone.");
            continue;
        }
        breakplace(s, &b, edited, sourcewas(s, old, b.path));
        iz k = 0;
        for (; k < n; k++) {
            Break *t = &s->breaks[k];
            if (!b.at && t->path.data && t->file==b.file && b.stop && breakline(t)==b.stop) {
                t->off &= b.off;
                break;
            }
        }
        if (k == n) {
            s->breaks[n++] = b;
        }
    }
    s->breaks.len = n;
    if (s->goal.b.path.data && old && s->goal.build==old->hash) {
        breakplace(s, &s->goal.b, 1, sourcewas(s, old, s->goal.b.path));
        s->goal.build = s->mod->hash;
    }
    breaksend(s);
}

// Take a module in that was loaded for a command (Loader).
static void sessionloaded(Session *s, Module *m)
{
    Module *old = s->mod;
    s->loading  = 0;
    if (m->err.len) {
        Arena a = newarena(s->work);
        Buf   b(&a);
        print(&b, basename(m->path));
        print(&b, " can't be loaded. ");
        print(&b, m->err);
        if (!(s->todo & (TODO_LOAD|TODO_AGAIN))) {  // else they want another now
            sessiontell(s, finish(&b));
            s->todo = 0;
        }
        moduleclose(m, 0);
        return;
    }
    m->run.onchange = guestchanged;
    m->run.ctx      = s;
    s->mod          = m;
    s->phase        = PHASE_NONE;
    runclear(&m->run, s->thrown);
    s->loads++;
    s->edits++;
    for (iz i = 0; i < countof(s->vars); i++) {
        s->vars[i].rows = {};
        s->vars[i].stop = 0;
    }
    sessionforget(s);
    if (m->dbg.src.cut) {
        sessiontell(s, "A function of this module is too large for all of its lines to be found, "
                       "for breakpoints and steps.");
    }
    b32 other  = !old || !samepath(old->path, m->path);
    b32 edited = other || old->hash!=m->hash;
    if (other) {
        s->breaks     = {};
        s->watches    = old ? Slice<Watch>{} : s->watches;  // the user's from before any stay
        s->answers    = {};
        s->throws     = THROWS_UNCAUGHT;
        s->chosen     = 0;
        s->result     = {};
        s->read       = {};
        s->lastfolder = clone(&s->perm, s->loader.folder);
        s->lasttext   = clone(&s->perm, s->loader.text);
        sessionremember(s, m->path);
        sessionrestore(s);
    }
    runthrows(&m->run, s->throws);
    if (!m->rows.len) {
        sessiontell(s, "There isn't enough memory for the module's disassembly.");
    } else if (m->viewerr.len) {
        sessiontell(s, m->viewerr);
    }
    breaksplace(s, edited, edited && !other ? old : 0);
    if (old) {
        moduleclose(old, 0);
    }
    answersend(s);
    sessionkeep(s);
}

// The job's module is to be loaded, unless it's there as it is now.
static void sessionload(Session *s, b32 again)
{
    Arena a = newarena(s->work);
    if (s->mod && samepath(s->mod->path, s->job.path) && !again) {
        Stamp now = os_stamp(s->os, a, s->job.path);
        Stamp was = s->mod->stamp;
        if (now.time==was.time && now.size==was.size && now.size>=0) {
            return;
        }
    }
    s->loading       = 1;
    s->loader.os     = s->os;
    s->loader.path   = clone(&s->perm, s->job.path);
    s->loader.folder = clone(&s->perm, s->job.folder);
    s->loader.text   = clone(&s->perm, s->job.text);
    s->loader.done   = 0;
    Thread *t = os_threadstart(loaderrun, &s->loader);
    if (t) {
        os_threadclose(t);
    } else {
        loaderrun(&s->loader);
    }
}

// Take what it wrote: all that there is, if it doesn't run, else for no more
// than a few milliseconds, as it may write faster than this takes it.
static void sessiondrain(Session *s, b32 runs)
{
    Arena a      = newarena(s->work);
    iz    cap    = 1 << 16;
    u8   *buf    = allocbytes(&a, cap);
    int   stream = 0;
    i64   end    = os_ticks(s->os) + DRAIN_US;
    s->more = 0;
    for (iz n; !s->more && (n = guestread(s->mod->guest, buf, cap, &stream));) {
        conput(&s->con, stream, {buf, n});
        s->more = runs && os_ticks(s->os)>end;
    }
}

// Go on with what is to be done, as far as that is possible now.
static void sessionadvance(Session *s)
{
    s->due = 0;
    if (s->loading) {
        return;
    }
    if (s->todo&TODO_END && s->mod) {
        i32 state = sessionguest(s).state;
        if (state!=GUEST_LOADED && !runkill(&s->mod->run, END_MS)) {
            if (++s->tries < END_TRIES) {
                s->due = os_ticks(s->os) + END_MS*1000;
                return;
            }
            // It doesn't come back from a system call: go on with another
            // instance of the module, whose loading lets go of this one
            s->todo |= TODO_LOAD | TODO_AGAIN;
        } else {
            sessiondrain(s, 0);
            runthrown(&s->mod->run, s->thrown, newarena(s->work));
        }
        if (state!=GUEST_LOADED && s->phase!=PHASE_OVER) {
            s->phase = PHASE_OVER;
            sessionresult(s, "Stopped");
        }
        s->once = {};
    }
    s->todo &= ~(i32)TODO_END;
    if (s->todo & (TODO_LOAD|TODO_AGAIN)) {
        b32 again = s->todo & TODO_AGAIN;
        s->todo &= ~(i32)(TODO_LOAD|TODO_AGAIN);
        sessionload(s, again);
        if (s->loading) {
            return;
        }
    }
    if (s->todo & TODO_START) {
        s->todo = 0;
        if (s->asks && s->callnone!=s->loads && s->job.conf.nargs==1 &&
                s->job.text==s->cmd.text && sessioncalls(s)) {
            s->asked++;  // and for the run then, entry and goal stay
        } else {
            sessionbegin(s);
        }
    }
}

static void sessiondo(Session *s, i32 todo)
{
    s->notice = {};
    if (todo&(TODO_LOAD|TODO_START) && s->cmd.err.len) {
        sessiontell(s, s->cmd.err);  // and what runs goes on
        return;
    }
    s->tries = 0;
    s->todo  = todo;
    if (todo & (TODO_LOAD|TODO_START)) {
        Arena a = newarena(s->jobmem);
        s->job  = commandparse(&a, s->cmd.folder, s->cmd.text);
    }
    if (todo & TODO_END) {
        sessionforget(s);  // from here on the Dbg is the guest's thread's
    }
    sessionadvance(s);
}


// What the user does

// Load the command's module, but don't run it yet.
static void sessionopen(Session *s)
{
    sessiondo(s, TODO_END | TODO_LOAD);
}

// Choose a module: its command is the last that it was run with here. If the
// file isn't one, nothing changes.
static void sessionchoose(Session *s, Str path)
{
    Arena a    = newarena(s->work);
    Str   full = normpath(&a, s->cmd.folder, path, WINPATHS);
    Str   head = os_readfile(s->os, &a, full, 4);
    if (!ismodule(head)) {
        sessiontell(s, concat(&a, basename(full), head.data ? Str(" isn't a WebAssembly module.")
                                                            : " can't be read."));
        return;
    }
    Saved was = sessionsaved(s, &a, full, 0);
    if (usable(s, a, &was, full)) {
        sessioncommand(s, was.folder, was.command);
    } else {
        Str dir  = parentof(full);
        Str name = cuthead(full, dir.len+1);
        dir  = dir.len<=2 ? concat(&a, dir, "/") : dir;                // C: is another than C:/
        name = startswith(name, "-") ? concat(&a, "./", name) : name;  // it's no option
        Buf b(&a);
        printword(&b, name);
        sessioncommand(s, dir, finish(&b));
    }
    sessionopen(s);
}

// Run it from its start, ending the run under way: up to its first line
// (entry), up to a goal, or freely.
static void sessionrestart(Session *s, b32 entry = 0, Goal goal = {})
{
    s->entry = entry;
    s->goal  = goal;
    sessiondo(s, TODO_END | TODO_LOAD | TODO_START);
}

static void sessionend(Session *s)
{
    sessiondo(s, TODO_END);
}

static void sessionpause(Session *s)
{
    if (sessionstate(s) == AT_RUNNING) {
        s->pausing = 1;
        runpause(&s->mod->run);
    }
}

static i32 byinstruction(i32 how)  // GO_*, with a step by line as one by instruction
{
    return how>=GO_OVER && how<=GO_OUT ? how+GO_OVER1-GO_OVER : how;
}

static void sessionpoll(Session *s);

// Go on from a stop (GO_*), or if it doesn't run, begin: for a step, up to
// the first line.
static void sessiongo(Session *s, i32 how)
{
    i32 state = sessionstate(s);
    if (state==AT_READY || state==AT_NOTHING) {
        if (how!=GO_OUT && how!=GO_OUT1) {
            sessionrestart(s, how != GO_ON);
        }
        return;
    } else if (state != AT_STOPPED) {
        return;
    }
    // Steps are by the nearest frame of the user's own. If they look at one
    // of a library's that it called, out of that is back in theirs
    DbgFrame *f = sessionframe(s);
    how = how==GO_OUT && f && !f->own ? (i32)GO_OVER : how;
    s->notice = {};
    s->how    = s->mod->dbg.places.len ? how : byinstruction(how);  // it knows no line
    sessionunstop(s);
    rungo(&s->mod->run, s->how);
    runwait(&s->mod->run);
    sessionpoll(s);
}

static void sessiongoto(Session *s, Spot to)  // run to a place, and stop there once
{
    Module *m     = s->mod;
    i32     state = sessionstate(s);
    if (!m || (state!=AT_STOPPED && state!=AT_READY)) {
        return;
    }
    Goal g = {breakof(s, to), m->hash};
    if (state == AT_READY) {
        sessionrestart(s, 0, g);
        return;
    }
    s->goal = g;
    if (sessiontogoal(s)) {
        sessiongo(s, GO_ON);
    }
}

// The import that it's stopped at, as nothing defines it, or -1.
static i32 sessionasks(Session *s)
{
    GuestStatus st = sessionguest(s);
    b32 is = sessionstate(s)==AT_STOPPED && s->stop.halt==HALT_IMPORT && st.why==STOP_IMPORT;
    return is ? (i32)st.import : -1;
}

// What that is to return as it goes on, in words, and always, at its later
// calls too. 0 if one isn't a number of its type.
static b32 sessionanswer(Session *s, Str words, b32 always)
{
    i32     import = sessionasks(s);
    Results r      = import<0 ? Results{} : resultsof(s->mod, import, words);
    if (!r.ok) {
        return 0;
    }
    if (always) {
        swashm_Port p = swashm_importinfo(s->mod->dbg.module, import);
        Answer      a = {};
        a.id     = ++s->breakids;
        a.module = clone(&s->perm, fromswashm(p.module));
        a.name   = clone(&s->perm, fromswashm(p.name));
        a.values = clone(&s->perm, words);
        s->answers = push(&s->perm, s->answers, a);
        sessionsave(s);
    }
    return guestanswer(s->mod->guest, import, r.vals, r.n, always);
}


// What happened

// Look at what the guest and the loader did, at each os_wake.
static void sessionpoll(Session *s)
{
    Module *m = __atomic_exchange_n(&s->loader.done, (Module *)0, __ATOMIC_ACQUIRE);
    if (m) {
        sessionloaded(s, m);
        sessionadvance(s);
    }
    if (!s->mod) {
        return;
    }
    sessiondrain(s, sessionguest(s).state==GUEST_RUNNING);
    if (s->todo & TODO_END) {
        return;  // it's as good as over
    }
    GuestStatus st = runlook(&s->mod->run);
    runthrown(&s->mod->run, s->thrown, newarena(s->work));
    if (st.state == GUEST_RUNNING) {
        sessionfeed(s);
    } else {
        sessiondrain(s, 0);  // it has stopped since, so this is the last of it
    }
    if (st.state==GUEST_STOPPED && !s->stop.halt) {
        sessionstopped(s, &st);
        if (s->viewsdue) {
            sessionviews(s);
        }
    } else if (st.state==GUEST_IDLE && s->phase==PHASE_MAKE && st.why==END_RETURN &&
               s->job.conf.nargs>1) {
        sessioncall(s);
    } else if (st.state==GUEST_IDLE && sessionruns(s)) {
        sessionover(s, &st);
    }
}

static i64 sessiondue(Session *s, i64 now)  // when to call sessiontick, or 0
{
    i64 due[] = {s->due, s->save.due, s->read.due, s->more ? now : 0};
    i64 r     = 0;
    for (iz i = 0; i < countof(due); i++) {
        r = due[i] && (!r || due[i]<r) ? due[i] : r;
    }
    return r;
}

static b32 sessiontick(Session *s, i64 now)  // 1 if something was due
{
    b32 is = s->due && now>=s->due;
    if (is) {
        sessionadvance(s);
    } else if (s->more) {
        sessionpoll(s);
        is = 1;
    }
    if (s->save.due && now>=s->save.due) {
        sessionsave(s);
        is = 1;
    }
    if (s->read.due && now>=s->read.due) {
        sessionrestore(s);
        breaksplace(s, 1, 0);
        runthrows(&s->mod->run, s->throws);
        answersend(s);
        sessionkeep(s);
        is = 1;
    }
    return is;
}

// The folder where settings are: XDG_CONFIG_HOME's, else in .config of HOME,
// else in APPDATA.
static Str settingsfolder(Os *os, Arena *a)
{
    Str xdg = os_env(os, a, "XDG_CONFIG_HOME");
    if (xdg.len) {
        return concat(a, xdg, "/wasm-debug");
    }
    Str home = os_env(os, a, "HOME");
    if (home.len) {
        return concat(a, home, "/.config/wasm-debug");
    }
    Str data = os_env(os, a, "APPDATA");
    return data.len ? concat(a, data, "/wasm-debug") : Str{};
}

// Of its regions only the address space is taken here, so each has more than
// it can ever use. In the first of views Swashm reads a function once more
// (lookat), which takes many times that one's size.
static Session *newsession(Os *os)
{
    Arena    perm = newarena(os_reserve((iz)1<<34));
    Session *s    = alloc<Session>(&perm);
    s->os        = os;
    s->work      = os_reserve((iz)1<<34);
    s->views[0]  = os_reserve((iz)1<<36);
    s->views[1]  = os_reserve((iz)1<<34);
    s->cmdmem    = os_reserve((iz)1<<30);
    s->jobmem    = os_reserve((iz)1<<30);
    s->stopmem   = os_reserve((iz)1<<30);
    s->endmem    = os_reserve((iz)1<<30);
    s->feedmem   = os_reserve((iz)1<<34);
    s->varmem[0] = os_reserve((iz)1<<30);
    s->varmem[1] = os_reserve((iz)1<<30);
    s->vararena  = newarena(s->varmem[0]);
    s->thrown    = alloc<RunSeen>(&perm);
    Str folder   = os_folder(os, &perm);
    s->settings  = settingsfolder(os, &perm);
    s->settings  = s->settings.len ? normpath(&perm, folder, s->settings, WINPATHS) : Str{};
    s->perm      = perm;
    sessioncommand(s, folder, "");
    conclear(&s->con);
    sessionexpand(s, VARS_LOCALS, "$", DW_LEVEL);  // Wasm's locals without a name
    return s;
}

// End it all. A guest that a system call holds is given up after so many ms.
static void sessionclose(Session *s, i32 ms)
{
    if (s->mod) {
        moduleclose(s->mod, ms);
        s->mod = 0;
    }
}
