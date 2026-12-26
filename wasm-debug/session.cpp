// session.cpp: what the window is about, though not how it looks
//
// One program at a time: its command, its module, its run, and what the user
// has set, which goes on from one build of it to the next. The window calls
// this for all that it does, and draws what is here.
//
// All of it is the window's thread's. The guest's and the one that loads
// modules only ask for sessionlook, by os_wake. Where something takes a
// while, ending a guest or loading a module, what is still to be done after
// that is in Session.todo, and sessiongoon does it, a part at a time.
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

struct Break {
    i32 id;
    b32 off;
    Str path;  // its source's, as the debug info has it, or null: then it's
    i64 at;    //   on the instruction at this offset
    i32 line;  // where the user has it. It follows edits
    Str text;  // that line's, as dbgtext has it
    // In this build
    i32 file;  // in LineInfo.files, or -1
    i32 stop;  // the line that it stops at, or 0
};

struct Stop {
    i64             n;       // which of all, 0 before the first
    i32             halt;    // HALT_*, HALT_NONE if it isn't stopped
    Slice<DbgFrame> frames;
    iz              frame;   // the one that the user looks at
    b32             once;    // it's at Session.once
    Str             fault;   // what happened, if it's a trap
};

struct Goal {                // a place to run to
    Str path;                // a source's, as a Break has it,
    i32 line;
    i64 at;                  // or an instruction
    u64 build;               // of this module
};

struct VarRows {             // of the frame that is looked at
    i64          stop;       // which stop, which frame, and with what
    iz           frame;      //   open, for these to be made anew
    i32          opened;
    Slice<DwRow> rows;
    b32         *changed;    // since the stop before
};

struct Loader {
    Os     *os;
    Str     path;
    Module *done;            // atomic
};

struct Session {
    Os            *os;
    Arena          perm;
    Region        *work;     // scratch, for one thing at a time,
    Region        *views[2]; //   and for a look at a frame
    Str            settings; // that folder, or null

    // The command
    Str            folder;   // where it's run
    Region        *cmdmem;
    Command        cmd;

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
    i32            tries;    // to end it
    i64            due;      // when to go on with that, or 0
    i32            phase;
    i32            how;      // GO_*, as it last went on
    b32            pausing;
    i32            ended;    // END_* of the last
    Region        *endmem;
    Str            result;   // how it ended
    DbgPoint       once;     // a breakpoint until the next stop, of id BREAK_ONCE

    // Its stop
    Stop           stop;
    Region        *stopmem;
    i64            shows;    // for a view to tell that it's to go there
    VarRows        vars;
    Slice<DwOpen>  open;
    i32            opened;   // counts the changes of that
    Region        *varmem[2];    // rows, by turns: those of the stop before too
    Arena          vararena[2];
    Map<Str>      *varwas[2];
    i32            varturn;
    i64            varstop;

    Slice<Break>   breaks;
    i32            breakids;
    Slice<Str>     recent;   // modules' paths, the last one first

    // Its input
    Region        *feedmem;
    Str            feed;     // what it's to be given,
    iz             fed;      //   how much of that it was,
    b32            feedend;  //   and whether there will be no more
    b32            fedend;
    Console        con;
};

static void sessiongoon(Session *s);

static Str clonepath(Arena *a, Str s)  // for one that may be null
{
    return s.data ? clone(a, s) : Str{};
}

static void sessiontell(Session *s, Str text)
{
    s->notice = clone(&s->perm, text);
}

static GuestStatus sessionguest(Session *s)
{
    return s->mod ? gueststatus(s->mod->guest) : GuestStatus{};
}

static i32 sessionstate(Session *s)
{
    i32 state = s->mod ? sessionguest(s).state : (i32)GUEST_LOADED;
    return s->loading                              ? AT_LOADING
         : !s->mod                                 ? AT_NOTHING
         : s->todo&TODO_END                        ? AT_ENDING
         : state==GUEST_STOPPED && s->stop.halt    ? AT_STOPPED
         : state==GUEST_RUNNING || state==GUEST_STOPPED ? AT_RUNNING : AT_READY;
}


// Settings
//
// Each module has a file of its own, by its path: the command, the folder
// that's run in, and the breakpoints. It's written as any of those changes,
// so that whatever ends this program costs nothing.

static Str settingsfile(Session *s, Arena *a, Str module)
{
    Str low = clone(a, module);
    for (iz i = 0; i < low.len; i++) {
        low[i] = lowercase(low[i]);
    }
    Buf b(a, s->settings.len + module.len + 64);
    print(&b, s->settings);
    print(&b, "/modules/");
    print(&b, basename(module));
    print(&b, "-");
    printhex(&b, hash(low), 16);
    print(&b, ".ini");
    return finish(&b);
}

static void printpair(Buf *b, Str key, Str value)
{
    print(b, key);
    print(b, "=");
    print(b, value);
    print(b, "\n");
}

static void sessionsave(Session *s)
{
    if (!s->mod || !s->settings.len) {
        return;
    }
    Arena a = newarena(s->work);
    Buf   b(&a);
    printpair(&b, "module", s->mod->path);
    printpair(&b, "folder", s->lastfolder);
    printpair(&b, "command", s->lasttext);
    for (iz i = 0; i < s->breaks.len; i++) {
        Break *k = &s->breaks[i];
        if (k->path.data) {
            printpair(&b, "break", k->path);
            print(&b, "line=");
            print(&b, (i64)k->line);
            print(&b, "\n");
            printpair(&b, "text", k->text);
        } else {
            print(&b, "at=");
            print(&b, k->at);
            print(&b, "\nbuild=");
            printhex(&b, s->mod->hash, 16);
            print(&b, "\n");
        }
        print(&b, k->off ? Str("off=1\n") : Str{});
    }
    os_writefile(s->os, a, settingsfile(s, &a, s->mod->path), finish(&b));
}

struct Saved {
    Str          folder;
    Str          command;
    Slice<Break> breaks;
};

// What was saved of a module. Breakpoints on instructions are only those of
// the same build.
static Saved sessionsaved(Session *s, Arena *a, Str module, u64 build)
{
    Saved r = {};
    Str   t = s->settings.len ? os_readfile(s->os, a, settingsfile(s, a, module)) : Str{};
    b32 skip = 0;
    while (t.len) {
        Cut line = cut(t, '\n');
        Cut pair = cut(line.head, '=');
        Str v    = pair.tail;
        t = line.tail;
        Break *k = r.breaks.len && !skip ? &r.breaks[r.breaks.len-1] : 0;
        if (pair.head == "folder") {
            r.folder = v;
        } else if (pair.head == "command") {
            r.command = v;
        } else if (pair.head == "break") {
            Break b = {};
            b.path   = clone(&s->perm, v);
            r.breaks = push(a, r.breaks, b);
            skip     = 0;
        } else if (pair.head == "at") {
            Break b = {};
            b.at     = parseint(v).val;
            r.breaks = push(a, r.breaks, b);
            skip     = 0;
        } else if (pair.head=="build" && k) {
            Buf b(a, 16);
            printhex(&b, build, 16);
            skip = finish(&b) != v;
            r.breaks.len -= skip;
        } else if (pair.head=="line" && k) {
            k->line = (i32)parseint(v).val;
        } else if (pair.head=="text" && k) {
            k->text = clone(&s->perm, v);
        } else if (pair.head=="off" && k) {
            k->off = 1;
        }
    }
    return r;
}


// Breakpoints

static void breakpoints(Session *s)  // tell the guest
{
    Arena           a = newarena(s->work);
    Slice<DbgPoint> r = {};
    if (!s->mod) {
        return;
    }
    for (iz i = 0; i<s->breaks.len && r.len<RUN_POINTS-1; i++) {
        Break *b = &s->breaks[i];
        if (b->stop || b->at) {
            r = push(&a, r, DbgPoint{b->file, b->stop, b->at, b->off, b->id});
        }
    }
    if (s->once.id) {
        r = push(&a, r, s->once);
    }
    runpoints(&s->mod->run, r);
}

// The line of a file that is most like a text that no line has any more,
// near where that was, or 0: an edit leaves the beginning and the end of a
// line, for the most part.
static i32 breaklike(Source *src, i32 line, Str text)
{
    i32 best = 0;
    i64 most = 0;
    for (i32 i = line-200; i<line+200 && text.len>3; i++) {
        Str is  = dbgtext(sourceline(src, i));
        iz  len = is.len<text.len ? is.len : text.len;
        iz  max = is.len>text.len ? is.len : text.len;
        iz  beg = 0;
        iz  end = 0;
        for (; beg<len && is[beg]==text[beg]; beg++) {}
        for (; end<len-beg && is[is.len-1-end]==text[text.len-1-end]; end++) {}
        i64 far  = i<line ? line-i : i-line;
        i64 like = max ? (beg+end)*1000/max*1000 - far : 0;
        if (like>=600000 && like>most) {
            most = like;
            best = i;
        }
    }
    return best;
}

// Find where a breakpoint goes in this build: with edited, that isn't the
// one that it was set in. Then it's at the nearest line of the same text, or
// if that is gone, at one like it, or else of the same number.
static void breakplace(Session *s, Break *b, b32 edited)
{
    Module *m = s->mod;
    b->file = b->path.data ? linesource(&m->dbg.src, b->path) : -1;
    b->stop = 0;
    if (b->file < 0) {
        return;
    }
    Source *src = modulesource(s->os, m, newarena(s->work), b->file);
    if (edited && src->text.data) {
        i32 line = dbgfollow(src->text, b->line, b->text);
        line     = line ? line : breaklike(src, b->line, b->text);
        b->line  = line ? line : b->line;
        if (line) {
            b->text = clone(&s->perm, dbgtext(sourceline(src, line)));
        }
    }
    b->stop = dbgsettle(m->dbg.scopes, m->dbg.places, b->file, b->line, b->text);
}

static i32 breakline(Break *b)  // where it shows
{
    return b->stop ? b->stop : b->line;
}

static Break *breakat(Session *s, i32 file, i32 line, i64 at)
{
    for (iz i = 0; i < s->breaks.len; i++) {
        Break *b = &s->breaks[i];
        if (at ? b->at==at : b->path.data && b->file==file && breakline(b)==line) {
            return b;
        }
    }
    return 0;
}

static void breakschanged(Session *s)
{
    breakpoints(s);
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

// Take the breakpoint on a line away, or set one, there or on the next line
// that has code.
static void breaktoggle(Session *s, i32 file, i32 line)
{
    Module *m = s->mod;
    Break  *b = m ? breakat(s, file, line, 0) : 0;
    if (b) {
        breakremove(s, b);
    } else if (m && file>=0) {
        Source *src = modulesource(s->os, m, newarena(s->work), file);
        Break   n   = {};
        n.path = clone(&s->perm, m->dbg.src.files[file].path);
        n.line = line;
        n.text = clone(&s->perm, dbgtext(sourceline(src, line)));
        breakplace(s, &n, 0);
        if (n.stop && n.stop!=line) {
            n.line = n.stop;
            n.text = clone(&s->perm, dbgtext(sourceline(src, n.stop)));
        }
        if (!breakat(s, file, n.line, 0)) {
            breakadd(s, n);
        }
    }
}

static void breaktoggleat(Session *s, i64 at)  // of an instruction
{
    Break *b = breakat(s, -1, 0, at);
    if (b) {
        breakremove(s, b);
    } else if (s->mod && swashm_debugsite(s->mod->dbg.module, (iz)at)==at) {
        Break n = {};
        n.at   = at;
        n.file = -1;
        breakadd(s, n);
    }
}

static void breakoff(Session *s, Break *b, b32 off)
{
    b->off = off;
    breakschanged(s);
}

static void breaksclear(Session *s)
{
    s->breaks.len = 0;
    breakschanged(s);
}


// Input

static void sessionfeed(Session *s)  // as much of it as there is room for
{
    Guest *g = s->mod ? s->mod->guest : 0;
    while (g && s->fed<s->feed.len) {
        Str some = cuthead(s->feed, s->fed);
        some = takehead(some, some.len<(1<<15) ? some.len : 1<<15);
        if (!guestwrite(g, {some.data, some.len}, 0)) {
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
    return s->phase>PHASE_NONE && s->phase<PHASE_OVER && !s->feedend;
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

static Str trapwords(i32 trap)
{
    switch (trap) {
    case SWASHM_TRAP_UNREACHABLE:   return "unreachable";
    case SWASHM_TRAP_MEMORY:        return "out of bounds memory access";
    case SWASHM_TRAP_TABLE:         return "out of bounds table access";
    case SWASHM_TRAP_UNDEFINED:     return "call of a function pointer that is to nothing";
    case SWASHM_TRAP_UNINITIALIZED: return "call of a null function pointer";
    case SWASHM_TRAP_SIGNATURE:     return "call of a function pointer of another type";
    case SWASHM_TRAP_DIVZERO:       return "division by zero";
    case SWASHM_TRAP_OVERFLOW:      return "integer overflow";
    case SWASHM_TRAP_CONVERSION:    return "conversion of what isn't in an integer's range";
    case SWASHM_TRAP_NULLFUNC:      return "null function reference";
    case SWASHM_TRAP_CAST:          return "failed cast";
    case SWASHM_TRAP_ARRAY:         return "out of bounds array access";
    }
    return "null reference";
}

// The frame to show first: the innermost of the user's own, but the innermost
// of all if it's at an instruction that they chose.
static iz sessionfirst(Session *s, i64 onceat)
{
    Dbg *d     = &s->mod->dbg;
    b32  exact = d->halt==HALT_STEP && s->how>=GO_OVER1 && s->how<=GO_OUT1;
    for (iz i = 0; i<s->breaks.len && d->halt==HALT_BREAK; i++) {
        exact |= s->breaks[i].id==d->haltpoint && s->breaks[i].at;
    }
    exact |= s->stop.once && onceat;
    iz i = 0;
    for (; i<s->stop.frames.len && !s->stop.frames[i].own; i++) {}
    return exact || i==s->stop.frames.len ? 0 : i;
}

static void sessionstopped(Session *s, GuestStatus *st)
{
    Dbg   *d = &s->mod->dbg;
    Arena  a = newarena(s->stopmem);
    s->stop.n++;
    s->stop.halt   = d->halt;
    s->stop.once   = d->halt==HALT_BREAK && d->haltpoint==BREAK_ONCE;
    s->stop.frames = dbgframes(d, &a);
    s->stop.frame  = sessionfirst(s, s->once.at);
    s->stop.fault  = {};
    s->pausing     = 0;
    swashm_DebugEvent *e = st->event;
    if (e && e->event==SWASHM_EV_FAULT) {
        s->stop.fault = e->status==SWASHM_EXHAUSTED ? Str("the call stack is full")
                      : e->status==SWASHM_OOM       ? Str("out of memory")
                      : e->message.len ? clone(&a, fromswashm(e->message)) : trapwords(e->trap);
    }
    if (s->once.id) {
        s->once = {};
        breakpoints(s);
    }
    s->shows++;
}

static void sessionframe(Session *s, iz i)  // look at another
{
    if (i>=0 && i<s->stop.frames.len) {
        s->stop.frame = i;
        s->shows++;
    }
}

// The name of a frame's function. A host's has only the one that it's
// imported by, if the frame after it calls that directly.
static Str framename(Session *s, Arena *a, iz i)
{
    DbgFrame                 *f    = &s->stop.frames[i];
    Slice<swashm_DebugFrame>  all  = s->mod->dbg.frames;
    Str                       wasm = s->mod->dbg.wasm;
    Buf                       b(a, 128);
    if (f->name.len) {
        return f->name;
    } else if (all[f->frame].frame.funcidx >= 0) {
        print(&b, "function ");
        print(&b, (i64)all[f->frame].frame.funcidx);
        return finish(&b);
    }
    DwCur c = {wasm, f->frame+1<all.len ? (iz)all[f->frame+1].frame.offset : -1};
    u64 op = dwint(&c, 1);
    u64 to = op==0x10 || op==WASM_TAILCALL ? dwuleb(&c) : (u64)-1;
    for (iz k = 0; k<swashm_importcount(s->mod->dbg.module) && !c.bad; k++) {
        swashm_Port p = swashm_importinfo(s->mod->dbg.module, k);
        if (p.type.kind==SWASHM_EXTERN_FUNC && !to--) {
            print(&b, fromswashm(p.module));
            print(&b, ".");
            print(&b, fromswashm(p.name));
            return finish(&b);
        }
    }
    return "a function of the host";
}

static DbgFrame *sessionlooks(Session *s)  // the one it is, or null
{
    b32 is = s->stop.halt && s->stop.frame<s->stop.frames.len;
    return is ? &s->stop.frames[s->stop.frame] : 0;
}

static void sessionunstop(Session *s)  // it goes on
{
    s->stop.halt       = HALT_NONE;
    s->stop.frames.len = 0;
    s->stop.frame      = 0;
}


// Values

// The variables of a frame, or what a path is there.
static Slice<DwRow> frameeval(Session *s, Arena *perm, DbgFrame *f, Str path,
                              Slice<DwOpen> open)
{
    // Swashm needs this much to find a function's operands again
    Dbg  *d    = &s->mod->dbg;
    iz    size = swashm_debugfunc(d->module, d->frames[f->frame].frame.funcidx).size;
    iz    need = (SWASHM_LOAD_PERM_PER_BYTE_DEBUG + SWASHM_LOAD_SCRATCH_PER_BYTE)*size +
                 SWASHM_LOAD_SCRATCH_FIXED + (1<<16);
    Arena a    = newarena(s->work);
    Arena b    = newarena(s->views[0]);
    Arena c    = newarena(s->views[1]);
    b = carve(&b, need);
    if (f->call >= 0) {
        DwView v = frameview(d, &a, b, f);
        return path.data ? dwlistpath(&v, perm, c, path, open) : dwlistvars(&v, perm, c, open);
    } else if (d->frames[f->frame].frame.funcidx >= 0) {
        WasmView v = framewasm(d, sessionguest(s).store, &a, newarena(s->views[0]), f);
        return path.data ? wasmlistpath(&v, perm, c, path, open) : wasmlistvars(&v, perm, c, open);
    }
    return {};
}

// What a path is, in the frame that is looked at: its row, and those within
// if it's among those that are open.
static Slice<DwRow> sessioneval(Session *s, Arena *perm, Str path)
{
    DbgFrame *f = sessionlooks(s);
    return f && sessionstate(s)==AT_STOPPED ? frameeval(s, perm, f, path, {}) : Slice<DwRow>{};
}

// The variables of the frame that is looked at. They stay as they are until
// the next stop, another frame, or a change of what is open.
static VarRows *sessionvars(Session *s)
{
    VarRows  *v = &s->vars;
    DbgFrame *f = sessionlooks(s);
    if (!f || sessionstate(s)!=AT_STOPPED) {
        return v;
    } else if (v->stop==s->stop.n && v->frame==s->stop.frame && v->opened==s->opened) {
        return v;
    }
    if (s->varstop != s->stop.n) {
        s->varturn = !s->varturn;
        s->varstop = s->stop.n;
        s->varwas[s->varturn]   = 0;
        s->vararena[s->varturn] = newarena(s->varmem[s->varturn]);
    }
    Arena     *a   = &s->vararena[s->varturn];
    Map<Str> **now = &s->varwas[s->varturn];
    Map<Str> **was = &s->varwas[!s->varturn];
    v->stop    = s->stop.n;
    v->frame   = s->stop.frame;
    v->opened  = s->opened;
    v->rows    = frameeval(s, a, f, {}, s->open);
    v->changed = alloc<b32>(a, v->rows.len);
    for (iz i = 0; i < v->rows.len; i++) {
        DwRow *r = &v->rows[i];
        if (!r->path.data) {
            continue;
        }
        Buf key(a, 64);  // of this function's
        print(&key, (i64)f->call);
        print(&key, " ");
        print(&key, (i64)s->mod->dbg.frames[f->frame].frame.funcidx);
        print(&key, " ");
        print(&key, r->path);
        Str  is  = r->why.len ? r->why : r->value;
        Str *had = upsert(was, finish(&key), (Arena *)0);
        v->changed[i] = had && *had!=is;
        *upsert(now, finish(&key), a) = is;
    }
    return v;
}

// Open a path of the variables, to show so many rows of it, or close it (0).
static void sessionexpand(Session *s, Str path, iz most)
{
    iz i = 0;
    for (; i<s->open.len && s->open[i].path!=path; i++) {}
    s->opened++;
    if (i<s->open.len && most) {
        s->open[i].most = most;
    } else if (i < s->open.len) {
        s->open[i] = s->open[s->open.len-1];
        s->open.len--;
    } else if (most) {
        s->open = push(&s->perm, s->open, DwOpen{clone(&s->perm, path), most});
    }
}


// Running

static void sessionresult(Session *s, Str text)
{
    Arena a   = newarena(s->endmem);
    s->result = clone(&a, text);
}

// Say how a run ended.
static void sessionended(Session *s, GuestStatus *st)
{
    Arena a = newarena(s->work);
    Buf   b(&a);
    Str   name = s->phase==PHASE_CALL && s->cmd.conf.nargs>1 && guestentry(s->mod->guest)<0
               ? fromswashm(s->cmd.conf.args[1]) : Str{};
    Str   why  = st->message.len ? fromswashm(st->message) : fromswashm(st->result.message);
    s->phase = PHASE_OVER;
    s->ended = st->why;
    s->once  = {};
    sessionunstop(s);
    switch (st->why) {
    case END_RETURN:
        if (name.len) {
            print(&b, name);
            print(&b, st->nresults ? Str(" returned ") : Str(" returned"));
            printvals(&b, st->results, st->nresults, 1);
            break;
        }  // fallthrough
    case END_EXIT:
        if (guestentry(s->mod->guest)<0 && st->why==END_RETURN) {
            print(&b, "Nothing was called");
            sessiontell(s, "This module has no _start. To call one of its exports, name it after "
                           "the module, and then what it's to be given.");
        } else {
            print(&b, "Exited with ");
            print(&b, (i64)st->exitcode);
        }
        break;
    case END_KILLED:
        print(&b, "Stopped");
        break;
    default:
        print(&b, st->why==END_LINK ? Str("It couldn't begin: ") : Str("Ended by a fault: "));
        print(&b, why.len ? why : fromswashm(swashm_statusname(st->result.status)));
    }
    sessionresult(s, finish(&b));
    if (st->why == END_LINK) {
        sessiontell(s, finish(&b));
    }
}

// The offset where a function's first line begins, or its first instruction.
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

// The place to show of a module before it runs: where its main begins, or
// the export that the command names, or else any code of the user's own.
static DbgPlace *sessionfront(Session *s)
{
    Module *m    = s->mod;
    b32     call = guestentry(m->guest)<0 && s->cmd.conf.nargs>1;
    i64     at   = m->main;
    if (at<0 && call) {
        at = functionfirst(m, moduleexport(m, fromswashm(s->cmd.conf.args[1])));
    }
    DbgPlace *p = at>0 ? dbgplaceat(m->dbg.places, at) : 0;
    return p ? p : m->dbg.places.len ? &m->dbg.places[0] : 0;
}

// Where a program without its main's debug info begins, for the user.
static i64 programfirst(Module *m)
{
    static Str names[] = {"__main_argc_argv", "__original_main", "main"};
    for (iz k = 0; k < countof(names); k++) {
        swashm_Module *sm = m->dbg.module;
        for (i32 i = swashm_debuginfo(sm).nfuncimports; swashm_debugfunc(sm, i).funcidx>=0; i++) {
            if (fromswashm(swashm_debugfunc(sm, i).name) == names[k]) {
                return functionfirst(m, i);
            }
        }
    }
    return functionfirst(m, moduleexport(m, "_start"));
}

static void sessiononce(Session *s, i64 at)  // stop there, once
{
    s->once    = {};
    s->once.at = at;
    s->once.id = at>0 ? (i32)BREAK_ONCE : 0;
    breakpoints(s);
}

// Stop at the goal, once. Its line may be another in this build.
static void sessiontogoal(Session *s)
{
    Module *m = s->mod;
    Goal    g = s->goal;
    s->goal = {};
    s->once = {};
    if (g.path.data) {
        Break b = {};
        b.path = g.path;
        b.line = g.line;
        breakplace(s, &b, 0);
        s->once.file = b.file;
        s->once.line = b.stop;
        s->once.id   = b.stop ? (i32)BREAK_ONCE : 0;
    } else if (g.at && g.build==m->hash) {
        s->once.at = g.at;
        s->once.id = BREAK_ONCE;
    }
    breakpoints(s);
}

// Call the export that the command names, now that there's an instance.
static void sessioncall(Session *s)
{
    Module      *m    = s->mod;
    GuestStatus  st   = gueststatus(m->guest);
    Arena        a    = newarena(s->work);
    swashm_Str   name = s->cmd.conf.args[1];
    iz           exp  = swashm_exportindex(m->dbg.module, name);
    swashm_Port  port = exp<0 ? swashm_Port{} : swashm_exportinfo(m->dbg.module, exp);
    if (port.type.kind != SWASHM_EXTERN_FUNC) {
        Buf b(&a);
        print(&b, "It exports no function ");
        print(&b, fromswashm(name));
        iz n = 0;
        for (iz i = 0; i<swashm_exportcount(m->dbg.module) && n<12; i++) {
            swashm_Port p = swashm_exportinfo(m->dbg.module, i);
            if (p.type.kind == SWASHM_EXTERN_FUNC) {
                print(&b, n++ ? Str(", ") : Str(", but "));
                print(&b, fromswashm(p.name));
            }
        }
        print(&b, n==12 ? Str(", ...") : Str("."));
        s->phase = PHASE_OVER;
        sessiontell(s, finish(&b));
        return;
    }

    swashm_Extern mem = {};
    mem.kind      = SWASHM_EXTERN_MEMORY;
    mem.as.memory = swashm_memoryof(st.instance, 0);
    b32 wide = mem.as.memory && swashm_externtype(mem).flags&SWASHM_ADDR64;
    ExportArgs e = exportargs(s->os, &a, s->folder, s->cmd.conf.args+2, s->cmd.conf.nargs-2,
                              &port, wide);
    if (e.need && !e.err.len) {
        i64 pages = (e.need + 0xffff) >> 16;
        b32 some  = !!mem.as.memory;
        i64 had   = some ? swashm_memgrow(mem.as.memory, (u64)pages) : -1;
        e.err = !some ? Str("It has no memory to put these arguments in.")
              : had<0 ? Str("Its memory can't grow enough for these arguments.") : Str{};
        for (i32 i = 0; i<e.n && !e.err.len; i++) {
            Str to = fromswashm(swashm_membytes(mem.as.memory));
            if (e.bytes[i].data) {
                i64 at = had*65536 + e.offs[i];
                copybytes(to.data+at, e.bytes[i].data, e.bytes[i].len);
                e.vals[i] = numberval(e.vals[i].type, (u64)at);
            }
        }
    }
    if (e.err.len) {
        s->phase = PHASE_OVER;
        sessiontell(s, e.err);
        return;
    }
    if (s->entry) {
        sessiononce(s, functionfirst(m, moduleexport(m, fromswashm(name))));
    }
    s->entry = 0;
    s->phase = PHASE_CALL;
    if (!runcall(&m->run, exp, e.vals, e.n)) {
        s->phase = PHASE_OVER;
        sessiontell(s, "It can't be called.");
    }
}

// Run the command, whose module is there and has no instance.
static void sessionbegin(Session *s)
{
    Module *m = s->mod;
    conclear(&s->con);
    s->feed    = {};
    s->fed     = 0;
    s->feedend = s->fedend = 0;
    s->ended   = 0;
    s->pausing = 0;
    s->result  = {};
    if (s->cmd.input.data) {
        Arena a = newarena(s->feedmem);
        s->feed    = os_readfile(s->os, &a, s->cmd.input);
        s->feedend = 1;
        if (!s->feed.data) {
            Arena t = newarena(s->work);
            sessiontell(s, concat(&t, "This can't be read: ", s->cmd.input));
            return;
        }
    }

    i64         start = guestentry(m->guest);
    GuestConfig c     = runconfig(&m->run);
    GuestConfig from  = s->cmd.conf;
    from.nargs    = start<0 ? 1 : from.nargs;
    from.stubs    = STUB_STOP;
    from.onbegin  = c.onbegin;
    from.oncall   = c.oncall;
    from.onevent  = c.onevent;
    from.onhost   = c.onhost;
    from.onend    = c.onend;
    from.onchange = c.onchange;
    from.ctx      = c.ctx;
    if (!guestconfig(m->guest, &from)) {
        sessiontell(s, "The arguments and variables are too long.");
        return;
    }
    if (s->entry && start>=0) {
        sessiononce(s, m->main>=0 ? m->main : programfirst(m));
        s->entry = 0;
    } else {
        sessiontogoal(s);
    }
    os_gofolder(s->os, newarena(s->work), s->folder);
    s->phase = start<0 ? PHASE_MAKE : PHASE_CALL;
    if (!runcall(&m->run, start, 0, 0)) {
        s->phase = PHASE_NONE;
        sessiontell(s, "There is no thread for it to run on.");
        return;
    }
    sessionfeed(s);
}

static void sessionkeep(Session *s)  // its command, if it's this module's
{
    if (s->mod && !s->cmd.err.len && equalfold(s->cmd.path, s->mod->path)) {
        s->lastfolder = clone(&s->perm, s->folder);
        s->lasttext   = clone(&s->perm, s->cmd.text);
        sessionsave(s);
    }
}

static void loaderrun(void *arg)  // on its own thread
{
    Loader *l = (Loader *)arg;
    __atomic_store_n(&l->done, moduleload(l->os, l->path), __ATOMIC_RELEASE);
    os_wake(l->os);
}

static void guestchanged(void *ctx)  // on the guest's thread
{
    os_wake(((Session *)ctx)->os);
}

static void sessionremember(Session *s, Str path)  // among the recent ones
{
    Slice<Str> r = push(&s->perm, Slice<Str>{}, clone(&s->perm, path));
    for (iz i = 0; i<s->recent.len && r.len<10; i++) {
        if (!equalfold(s->recent[i], path)) {
            r = push(&s->perm, r, s->recent[i]);
        }
    }
    s->recent = r;
}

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
        sessiontell(s, finish(&b));
        moduleclose(m, 0);
        s->todo = 0;
        return;
    }
    m->run.onchange = guestchanged;
    m->run.ctx      = s;
    s->mod          = m;
    s->phase        = PHASE_NONE;
    s->vars         = {};
    s->loads++;
    sessionunstop(s);
    b32 other  = !old || !equalfold(old->path, m->path);
    b32 edited = other || old->hash!=m->hash;
    if (other) {
        Arena a = newarena(s->work);
        s->breaks = {};
        s->result = {};
        Slice<Break> saved = sessionsaved(s, &a, m->path, m->hash).breaks;
        for (iz i = 0; i < saved.len; i++) {
            saved[i].id = ++s->breakids;
            s->breaks   = push(&s->perm, s->breaks, saved[i]);
        }
        sessionremember(s, m->path);
        s->lastfolder = s->folder;
        s->lasttext   = s->cmd.text;
    }
    if (old) {
        moduleclose(old, 0);
    }
    iz n = 0;
    for (iz i = 0; i < s->breaks.len; i++) {
        Break *b = &s->breaks[i];
        if (b->at && edited && !other) {
            sessiontell(s, "Another build of the module is loaded. The breakpoints on "
                           "instructions of the last one are gone.");
            continue;
        }
        breakplace(s, b, edited);
        s->breaks[n++] = *b;
    }
    s->breaks.len = n;
    breakpoints(s);
    sessionkeep(s);
}

// The command's module is to be loaded, unless it's there as it is now.
static void sessionload(Session *s, b32 again)
{
    Arena a = newarena(s->work);
    if (s->mod && equalfold(s->mod->path, s->cmd.path) && !again) {
        Stamp now = os_stamp(s->os, a, s->cmd.path);
        if (now.time==s->mod->stamp.time && now.size==s->mod->stamp.size) {
            return;
        }
    }
    os_gofolder(s->os, a, s->folder);
    s->loading     = 1;
    s->loader.os   = s->os;
    s->loader.path = clone(&s->perm, s->cmd.path);
    s->loader.done = 0;
    os_thread(s->os, loaderrun, &s->loader);
}

static void sessiondrain(Session *s)  // what it wrote
{
    static u8 buf[1<<16];
    int stream = 0;
    for (iz n; (n = guestread(s->mod->guest, buf, countof(buf), &stream));) {
        conput(&s->con, stream, {buf, n});
    }
}

// Go on with what is to be done, as far as that is possible now.
static void sessiongoon(Session *s)
{
    s->due = 0;
    if (s->loading) {
        return;
    }
    if (s->todo&TODO_END && s->mod) {
        i32 state = sessionguest(s).state;
        if (state!=GUEST_LOADED && !runkill(&s->mod->run, 20)) {
            if (++s->tries < 100) {
                s->due = os_ticks(s->os) + 20000;
                return;
            }
            // It never comes back from a system call: go on without it
            moduleclose(s->mod, 0);
            s->mod   = 0;
            s->todo |= TODO_LOAD | TODO_AGAIN;
        } else {
            sessiondrain(s);
        }
        if (state!=GUEST_LOADED && s->phase!=PHASE_OVER) {
            s->phase = PHASE_OVER;
            s->ended = END_KILLED;
            sessionresult(s, "Stopped");
        }
        s->once = {};
        sessionunstop(s);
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
        sessionbegin(s);
    }
}

static void sessiondo(Session *s, i32 todo)
{
    s->notice = {};
    s->tries  = 0;
    s->todo   = todo;
    if (todo&(TODO_LOAD|TODO_START) && s->cmd.err.len) {
        sessiontell(s, s->cmd.err);
        s->todo &= TODO_END;
    }
    sessiongoon(s);
}


// What the user does

static void sessioncommand(Session *s, Str text)  // edit it
{
    if (text!=s->cmd.text || !s->cmd.text.data) {
        text = clone(&s->perm, text);  // it may be the last one's
        Arena a = newarena(s->cmdmem);
        s->cmd  = commandparse(&a, s->folder, text);
        sessionkeep(s);
    }
}

// Load the command's module, but don't run it yet.
static void sessionready(Session *s)
{
    sessiondo(s, TODO_END | TODO_LOAD);
}

// Choose a module: its command is the last that it was run with here.
static void sessionchoose(Session *s, Str path)
{
    Arena a    = newarena(s->work);
    Str   full = normpath(&a, s->folder, path, 1);
    Saved was  = sessionsaved(s, &a, full, 0);
    Str   dir  = parentof(full);
    s->folder  = clone(&s->perm, was.folder.len ? was.folder : dir.len>2 ? dir : concat(&a, dir, "/"));
    Str text   = was.command;
    if (!text.len) {
        Buf b(&a);
        printword(&b, basename(full));
        text = finish(&b);
    }
    sessioncommand(s, clone(&s->perm, text));
    sessionready(s);
}

static void sessionrestart(Session *s, b32 entry = 0)
{
    s->goal  = entry ? Goal{} : s->goal;
    s->entry = entry;
    sessiondo(s, TODO_END | TODO_LOAD | TODO_START);
}

static void sessionstop(Session *s)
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

static void sessionlook(Session *s);

// Go on from a stop (GO_*), or if it doesn't run, begin: for a step, up to
// the first line.
static void sessiongo(Session *s, i32 how, i32 file = 0, i32 line = 0)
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
    Dbg *d = &s->mod->dbg;
    if (!d->places.len && how>=GO_OVER && how<=GO_OUT) {
        how += GO_OVER1 - GO_OVER;  // no line is known
    }
    s->notice = {};
    s->how    = how;
    sessionunstop(s);
    rungo(&s->mod->run, how, file, line);
    sessionlook(s);  // as it may be at another stop at once
}

// Run to a line, or to an instruction (at), and stop there once.
static void sessiongoto(Session *s, i32 file, i32 line, i64 at)
{
    Module *m     = s->mod;
    i32     state = sessionstate(s);
    if (!m || (state!=AT_STOPPED && state!=AT_READY)) {
        return;
    }
    s->goal = {};
    if (at) {
        s->goal.at    = at;
        s->goal.build = m->hash;
    } else {
        s->goal.path = clone(&s->perm, m->dbg.src.files[file].path);
        s->goal.line = line;
    }
    if (state == AT_READY) {
        sessionrestart(s);
        return;
    }
    sessiontogoal(s);
    if (!s->once.id) {
        sessiontell(s, "There is no code on that line, nor soon after it.");
        return;
    }
    sessiongo(s, GO_ON);
}

// Give the import that it's stopped at its results, and go on.
static void sessionanswer(Session *s, swashm_Val *vals, i32 n, b32 always)
{
    GuestStatus st = sessionguest(s);
    if (st.state==GUEST_STOPPED && st.why==STOP_IMPORT) {
        guestanswer(s->mod->guest, st.import, vals, n, always);
        sessiongo(s, GO_ON);
    }
}


// What happened

// Look at what the guest and the loader did, at each os_wake.
static void sessionlook(Session *s)
{
    Module *m = __atomic_exchange_n(&s->loader.done, (Module *)0, __ATOMIC_ACQUIRE);
    if (m) {
        sessionloaded(s, m);
        sessiongoon(s);
    }
    if (!s->mod) {
        return;
    }
    sessiondrain(s);
    if (s->todo & TODO_END) {
        return;  // it's as good as over
    }
    GuestStatus st = runlook(&s->mod->run);
    if (st.waits == WAIT_INPUT) {
        sessionfeed(s);
    }
    if (st.state==GUEST_STOPPED && !s->stop.halt) {
        sessionstopped(s, &st);
    } else if (st.state==GUEST_IDLE && s->phase==PHASE_MAKE && st.why==END_RETURN &&
               s->cmd.conf.nargs>1) {
        sessioncall(s);
    } else if (st.state==GUEST_IDLE && s->phase!=PHASE_OVER && s->phase!=PHASE_NONE) {
        sessionended(s, &st);
    }
}

static void sessiontick(Session *s, i64 now)  // as Session.due comes
{
    if (s->due && now>=s->due) {
        sessiongoon(s);
    }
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

static Session *newsession(Os *os)
{
    Arena    perm = newarena(os_reserve((iz)1<<34));
    Session *s    = alloc<Session>(&perm);
    s->os        = os;
    s->work      = os_reserve((iz)1<<34);
    s->views[0]  = os_reserve((iz)1<<36);
    s->views[1]  = os_reserve((iz)1<<34);
    s->cmdmem    = os_reserve((iz)1<<30);
    s->stopmem   = os_reserve((iz)1<<30);
    s->endmem    = os_reserve((iz)1<<30);
    s->feedmem   = os_reserve((iz)1<<34);
    s->varmem[0] = os_reserve((iz)1<<30);
    s->varmem[1] = os_reserve((iz)1<<30);
    s->settings  = settingsfolder(os, &perm);
    s->folder    = os_folder(os, &perm);
    s->perm      = perm;
    conclear(&s->con);
    sessionexpand(s, "$", DW_LEVEL);  // Wasm's locals without a name
    return s;
}

// End it all, but for a guest that a system call holds, for no longer than
// so many ms.
static void sessionclose(Session *s, i32 ms)
{
    if (s->mod) {
        moduleclose(s->mod, ms);
        s->mod = 0;
    }
}
