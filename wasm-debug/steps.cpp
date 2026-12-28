// steps.cpp: a guest's breakpoints, steps and stops, by its source's lines
//
// From Prospero's plugin.cpp (plugstepmark to pluggo), for one guest, with
// steps by instruction as well, and pauses that a step outlives.
//
// This alone decides where a guest stops and how it goes on, and here alone
// is the step under way. It has two layers. DbgStep is the step by line,
// which is asked at the sites where it may end. Below it, one of Swashm's
// own steps takes the guest from each of those to the next (dbgarm). As
// Swashm forgets its step at whatever site it stops, this keeps a copy, so
// that a breakpoint that is declined, or a pause, changes nothing of where
// the step ends (dbgends, dbgrearm). By instruction there is only that one.
//
// A Dbg has no lock. The guest's thread and the window's have it in turn, as
// guest.cpp hands it over: the guest's thread as long as the guest runs, the
// window's otherwise. Its first part, the module's, stays the same, so that
// any thread may read it at any time, but for vars.work.
//
// This is free and unencumbered software released into the public domain.

enum : i64 {
    DBG_FRAMES = 1024,         // a stop's frames kept, the innermost
    DBG_STACK  = 256,          // operands read of a frame
};

enum : i32 {              // an instance's marks, past Swashm's
    MARK_POINT = 1 << 2,  // a breakpoint on a line
    MARK_STEP  = 1 << 3,  // where a step may end, or learns where it is
    MARK_ADDR  = 1 << 4,  // a breakpoint on an instruction
};

enum : i32 {      // why the guest stopped
    HALT_NONE,
    HALT_BREAK,   // at a breakpoint
    HALT_STEP,    // its step ended
    HALT_PAUSE,   // as asked, wherever it was: its step may still go on
    HALT_TRAP,    // it trapped, and only ends
    HALT_THROW,   // it threw something, which has yet to unwind (Dbg.thrown)
    HALT_IMPORT,  // it called what nothing defines
};

enum : i32 {   // how it goes on
    GO_ON,
    GO_OVER,   // by line
    GO_INTO,
    GO_OUT,
    GO_OVER1,  // by instruction
    GO_INTO1,
    GO_OUT1,
    GO_ASWAS,  // as before a pause that was only to change its breakpoints
};

enum : i32 {         // which throws stop it
    THROWS_UNCAUGHT,  // of what nothing will catch, or maybe nothing
    THROWS_ALL,
    THROWS_NONE,
    THROWS_COUNT,
};

struct DbgPoint {
    i32 file;  // in LineInfo.files
    i32 line;  // that it stops at, 0 for nowhere
    i64 at;    // or an instruction's offset, else 0
    b32 off;
    i32 id;    // the user's
    i32 call;  // which of the calls inlined there that is the beginning of, in
};             //   DwInfo.calls and one, or 0 for the innermost

struct DbgSpot {  // where something is, for as long as the module is there
    i64 at;       // its offset, or 0 for nowhere
    i32 file;     // in LineInfo.files, or -1,
    i32 line;     // and 0
    Str func;     // which function it's in
};

struct Brief {    // a short text, which is copied with what it is in
    i32 len;
    u8  data[252];
};

// Something thrown, as the user is told of it. It's a value of its own, for
// one thread to pass to the other.
struct Thrown {
    i32     kind;    // EXN_*
    i32     will;    // WILL_*
    b32     again;   // it was thrown before: by "throw;", or rethrow_exception
    DbgSpot from;    // the user's own line that threw it, if any did,
    DbgSpot to;      //   and where it will be caught, or end:
    i32     frame;   //   in which of Wasm's, as it is thrown, or -1
    Brief   type;    // of C++'s. Of a tag of another kind, its name,
    Brief   what;    // what it says or holds
    Brief   taken;   // the type of the clause that takes it, or empty for ...
    i32     clause;  //   and which of its try's that is, from 0,
    i32     tryline; //   whose block ends there, or 0 (placecatch)
    i32     trycol;
};

struct DbgTag {      // a tag that something was thrown with,
    swashm_Tag *tag;
    u32         index;  // and its index in the module
};

struct DbgWay {      // of a longjmp, the calls with a setjmp of their own that
    u64 id;          // pass it on, each by a throw
    i32 n;
    i64 at[32];
};

struct Dbg;
static b32 dbgthrew(Dbg *, swashm_DebugEvent *);  // thrown.cpp's

// Whether a breakpoint that the guest came to is to stop it, for its
// condition or its count. On the guest's thread, with its frames in d.
typedef b32 DbgWhen(void *ctx, Dbg *d, DbgPoint *);

struct Dbg {
    Region           *work;      // scratch, for whichever thread has this
    ExnCode          *exn;       // what is known of the module's code, for throws
    i32               sp;        // which global has C's stack pointer, or -1

    // The module's
    swashm_Module    *module;
    Str               wasm;
    LineCode          code;
    LineInfo          src;
    DwInfo            vars;
    Slice<DbgPlace>   places;
    Slice<DbgScope>   scopes;
    ViewRules        *rules;     // how values of some types show, or null

    // What stops the guest
    Slice<DbgPoint>   points;    // by dbgpoints
    u64               lines[64]; // which lines those may be on, a bit for a hash
    DbgWhen          *when;      // null: each one does
    void             *whenctx;
    i32               throws;    // THROWS_*

    // Its run
    swashm_Exec      *exec;
    swashm_Instance  *inst;      // once its sites are marked
    b32               starting;  // it has run no code yet
    iz                depth;     // its frames, at this event or stop,
    b32               hosted;    // the innermost a host function's

    i32               how;       // Swashm's step under way, SWASHM_STEP_*,
    i32               want;      // the marks of the sites where it may end,
    iz                deepest;   // and the most frames there may be there

    DbgStep           step;      // the step by line, if it is for one
    i64               stepsites[2];
    b32               stepleft;

    // Its stop
    i32               halt;      // HALT_*, HALT_NONE as it runs
    i32               haltcall;  // which of the calls there, its first frame's
    i32               haltpoint; // HALT_BREAK: the breakpoint's id
    i32               haltmarks; // the site's marks as it came to that
    Slice<swashm_DebugFrame> frames;  // the innermost DBG_FRAMES

    // What it threw
    i64               nthrown;
    Thrown            thrown;    // the last of those
    u64               told;      // the one that it stopped at, as nothing will catch it
    DbgWay            way;
    i64               unsure[16]; // where some were thrown of which that isn't known
    i32               nunsure;
    DbgTag            tags[16];
    i32               ntags;
};


// Swashm's step

// Have the guest go on by a step of Swashm's (SWASHM_STEP_*) from where it
// is: to the next site with these marks, in any frame (INTO), in this one or
// those it returns to (OVER), or in those alone (OUT). A host function has
// no sites, and returns to the frame before it.
static void dbgarm(Dbg *d, i32 how, i32 want)
{
    b32 less = how==SWASHM_STEP_OUT || d->hosted;
    d->how     = how;
    d->want    = want;
    d->deepest = how==SWASHM_STEP_INTO ? (iz)I64MAX : d->depth - less;
    swashm_debugstep(d->exec, how, want);
}

// Whether that ends at the site at hand, by the marks there.
static b32 dbgends(Dbg *d, i32 marks)
{
    return d->how && (marks & d->want)==d->want && d->depth<=d->deepest;
}

// Go on with it from a site where it doesn't, and where Swashm forgot it. It
// is out of a deeper frame, one after another, until it is where it may end;
// and from one less deep into any, since it may end in one called from here.
static void dbgrearm(Dbg *d)
{
    i32 how = d->how;
    if (how >= SWASHM_STEP_OVER) {
        how = d->depth>d->deepest ? SWASHM_STEP_OUT
            : d->depth<d->deepest ? SWASHM_STEP_INTO : SWASHM_STEP_OVER;
    }
    swashm_debugstep(d->exec, how, d->want);
}


// Marks

// Mark the sites where a step may stop or learn that its frame is gone
// that are no places, or unmark them. A breakpoint on an instruction there
// keeps its marks.
//
// So are the places of the function it is in, but for a step into those
// of the calls inlined there that it is to go over: a hook at each would
// slow them down.
static void dbgstepmark(Dbg *d, b32 on)
{
    swashm_Instance *inst = d->inst;
    for (i32 i = 0; i<countof(d->stepsites) && inst; i++) {
        iz at = (iz)d->stepsites[i];
        if (at) {
            i32 had = swashm_debugmark(inst, at, -1);
            i32 off = MARK_STEP | (dbgplaceat(d->places, at) ? 0 : (i32)SWASHM_MARK_STMT);
            swashm_debugmark(inst, at, on ? had | SWASHM_MARK_STMT | MARK_STEP : had & ~off);
        }
    }
    iz        f   = d->stepsites[0] && inst ? linefunc(&d->src, (iz)d->stepsites[0]) : -1;
    DbgPlace *l   = f<0 ? 0 : dbgplacefrom(d->places, d->src.funcs[f].beg);
    DbgPlace *end = d->places.data + d->places.len;
    for (; l && l<end && l->at<d->src.funcs[f].end;) {
        u32 at   = l->at;
        b32 some = 0;
        for (; l<end && l->at==at; l++) {
            b32 in = dwwithin(&d->vars, l->call, d->step.in.call);
            some |= !in || (l->call==d->step.in.call && !d->stepleft);
        }
        i32 had = swashm_debugmark(inst, at, -1);
        i32 to  = on && some ? had | MARK_STEP : had & ~MARK_STEP;
        if (to!=had && at!=d->stepsites[0] && at!=d->stepsites[1]) {
            swashm_debugmark(inst, at, to);
        }
    }
}

static u32 dbglinehash(i32 file, i32 line)  // of 12 bits
{
    return ((u32)file*31 + (u32)line)*0x9e3779b1 >> 20;
}

static b32 dbgbreaks(Dbg *d, DbgPlace *l)  // whether a breakpoint is on a place's line
{
    u32 h     = dbglinehash(l->file, l->line);
    b32 maybe = l->flags&PLACE_BREAK && d->lines[h/64]>>(h%64) & 1;
    for (iz k = 0; k<d->points.len && maybe; k++) {
        DbgPoint *b = &d->points[k];
        if (!b->off && !b->at && b->line==l->line && b->file==l->file) {
            return 1;
        }
    }
    return 0;
}

// Mark the instance's sites, for breakpoints and steps: before it runs, and
// each time that those change (dbgpoints).
static void dbgmark(Dbg *d)
{
    if (!d->inst) {
        return;
    }
    for (iz i = 0; i < countof(d->lines); i++) {
        d->lines[i] = 0;
    }
    for (iz i = 0; i < d->points.len; i++) {
        u32 h = dbglinehash(d->points[i].file, d->points[i].line);
        d->lines[h/64] |= (u64)(!d->points[i].at) << (h%64);
    }
    for (iz i = 0; i < d->places.len;) {
        u32 at = d->places[i].at;
        b32 is = 0;
        for (; i<d->places.len && d->places[i].at==at; i++) {
            is |= dbgbreaks(d, &d->places[i]);
        }
        i32 more = is ? MARK_POINT | (i32)SWASHM_MARK_BREAK : 0;
        swashm_debugmark(d->inst, at, SWASHM_MARK_STMT | more);
    }
    for (iz i = 0; i < d->points.len; i++) {
        iz at = (iz)d->points[i].at;
        if (at && !d->points[i].off) {
            i32 had = swashm_debugmark(d->inst, at, -1);
            swashm_debugmark(d->inst, at, had | MARK_ADDR | SWASHM_MARK_BREAK);
        }
    }
    if (d->step.how) {
        dbgstepmark(d, 1);
    }
}

// Give the guest other breakpoints, in other memory than those that it has,
// which may be amid a step. This takes the marks of those on instructions
// away, as no other mark is made anew there.
static void dbgpoints(Dbg *d, Slice<DbgPoint> points)
{
    for (iz i = 0; i<d->points.len && d->inst; i++) {
        iz  at  = (iz)d->points[i].at;
        i32 had = at ? swashm_debugmark(d->inst, at, -1) : -1;
        if (had >= 0) {
            had &= ~(i32)MARK_ADDR;
            had &= had & MARK_POINT ? -1 : ~(i32)SWASHM_MARK_BREAK;
            swashm_debugmark(d->inst, at, had);
        }
    }
    d->points = points;
    dbgmark(d);
}


// Stops

static void dbgstepend(Dbg *d)  // the step under way is over
{
    if (d->step.how) {
        dbgstepmark(d, 0);
        d->step = {};
        d->stepsites[0] = d->stepsites[1] = 0;
        d->stepleft = 0;
    }
    dbgarm(d, SWASHM_STEP_NONE, 0);
}

// Take down where the guest is: its frames, and which of the calls there.
static void dbglook(Dbg *d, i32 call = DBG_INNER)
{
    d->depth      = swashm_debugframes(d->exec, d->frames.data, d->frames.cap);
    d->frames.len = d->depth<d->frames.cap ? d->depth : d->frames.cap;
    d->hosted     = d->frames.len && d->frames[0].frame.funcidx<0;
    i64 at        = d->frames.len ? d->frames[0].frame.offset : -1;
    d->haltcall   = call!=DBG_INNER ? call : at<0 ? -1 : dwcallat(&d->vars, (iz)at);
}

// The guest stops for the user. The step under way is over, but for a
// pause, after which it may go on.
static void dbghalt(Dbg *d, i32 kind, i32 call = DBG_INNER)
{
    d->halt = kind;
    dbglook(d, call);
    if (kind != HALT_PAUSE) {
        dbgstepend(d);
    }
}


// Steps by line

// The nearest frame, from one out, in code of the user's own, or -1.
static iz dbgownframe(Dbg *d, swashm_DebugFrame *f, iz n, iz i)
{
    for (; i<n && !dbgmine(&d->src, &d->vars, d->places, f[i].frame.offset); i++) {}
    return i<n ? i : -1;
}

// A frame at a depth, amid the line of an offset in it, for one of the
// calls there (dbgamid).
static DbgLine dbgframeline(Dbg *d, swashm_DebugFrame *f, iz depth, i64 at, i32 call = DBG_INNER)
{
    DbgLine r = dbgamid(&d->src, &d->vars, d->places, (iz)at, call);
    r.depth = depth;
    r.func  = f->frame.funcidx;
    return r;
}

// Have the step under way go on (SWASHM_STEP_*) from the site at hand.
static void dbgstepgo(Dbg *d, i32 how)
{
    b32 few = d->step.how && d->step.how!=SWASHM_STEP_INTO;
    if (few && !d->stepleft && d->step.up.depth && d->step.how==SWASHM_STEP_OUT &&
            d->step.in.at==I64MAX && !d->step.in.was) {
        d->stepleft = 1;  // its line is done, so the rest of the call is nothing to it
        dbgstepmark(d, 1);
    }
    dbgarm(d, how, few ? (i32)MARK_STEP : (i32)SWASHM_MARK_STMT);
}

// A step (SWASHM_STEP_*) from a line of the first of these frames, one of
// the user's own. Returns how it goes on (dbgmove).
static i32 dbgstepin(Dbg *d, i32 how, b32 rest, swashm_DebugFrame *f, iz n, DbgLine in)
{
    iz c = dbgownframe(d, f, n, 1);
    d->step = {};
    d->step.how  = how;
    d->step.rest = rest;
    d->step.in   = in;
    d->step.in.was = dbgturning(&d->src, d->places, in) ? in.at : 0;
    d->step.up   = dbgcaller(&d->src, &d->vars, in);
    d->step.out  = c<0 ? DbgLine{} : dbgframeline(d, f+c, in.depth-c, f[c].frame.offset);
    d->stepsites[0] = swashm_debugfunc(d->module, in.func).start;
    d->stepsites[1] = c<0 ? 0 : dbgreturned(&d->src, d->module, d->places, d->step.out.at);
    d->stepleft = 0;
    dbgstepmark(d, 1);
    return how==SWASHM_STEP_OUT ? (i32)SWASHM_STEP_OVER : how;
}

// A step that is back in a caller, at a site in one of the calls there,
// goes on in that, from the line of its call. If that caller has called
// another inline since, the step is in the caller still. Returns how, as
// dbgstepin.
static i32 dbgstepup(Dbg *d, i32 how, i64 at, i32 call)
{
    swashm_DebugFrame *f     = d->frames.data;  // no stop's, as it runs
    iz                 depth = swashm_debugframes(d->exec, f, d->frames.cap);
    iz                 n     = depth<d->frames.cap ? depth : d->frames.cap;
    DbgStep           *t     = &d->step;
    b32                out   = depth==t->out.depth && f->frame.funcidx==t->out.func;
    DbgLine            in    = {};
    if (out) {
        b32 back = dwwithin(&d->vars, t->out.call, call);
        in = dbgframeline(d, f, depth, t->out.at, back ? call : t->out.call);
    } else {
        b32 up = depth == t->up.depth;
        in = dbgframeline(d, f, depth, up ? t->up.at : at, up ? call : (i32)DBG_INNER);
    }
    dbgstepmark(d, 0);
    return dbgstepin(d, how, t->rest, f, n, in);
}

// What a step does as it comes back to a caller where no line begins, as
// dbgmove: it stops in the middle of the call's line, or if the call was
// the last of that goes on from it, to the next.
static i32 dbgstepback(Dbg *d, i64 at, i32 call)
{
    DbgLine now = dbgamid(&d->src, &d->vars, d->places, (iz)at, d->step.out.call);
    if (now.line && now.line==d->step.out.line && now.file==d->step.out.file) {
        return SWASHM_STEP_NONE;
    }
    i32 how = d->step.how;
    return dbgstepup(d, how==SWASHM_STEP_OUT ? (i32)SWASHM_STEP_OVER : how, at, call);
}


// Events

// Whether a breakpoint stops the guest here: at a place, or without one at
// the instruction. Each that is here is asked, since it may count.
static b32 dbghit(Dbg *d, i64 at, DbgPlace *l)
{
    b32 r = 0;
    if (d->when) {
        dbglook(d, l ? l->call : (i32)DBG_INNER);
    }
    for (iz i = 0; i < d->points.len; i++) {
        DbgPoint *b  = &d->points[i];
        b32       is = l ? !b->at && b->line==l->line && b->file==l->file : b->at==at;
        if (is && !b->off && (!d->when || d->when(d->whenctx, d, b))) {
            d->haltpoint = r ? d->haltpoint : b->id;
            r = 1;
        }
    }
    return r;
}

// Which of the calls at an instruction its breakpoint stopped the guest in.
static i32 dbghitcall(Dbg *d, i64 at)
{
    for (iz i = 0; i < d->points.len; i++) {
        DbgPoint *b = &d->points[i];
        if (b->at==at && b->id==d->haltpoint && b->call) {
            return b->call - 1;
        }
    }
    return DBG_INNER;
}

// What the guest does at a site it came to.
struct DbgCome {
    i32 kind;  // HALT_* if it stops, and which of the calls there it is in
    i32 call;
    i32 how;   // else how a step goes on, SWASHM_STEP_*
};

// That, by its marks and the first of its places at hand, null if it is
// none. A line that calls another function inline is come to first, then
// the first of that one's own. Without ask it is only for breakpoints.
static DbgCome dbgcome(Dbg *d, i32 func, i64 at, i32 marks, DbgPlace *place, b32 ask)
{
    DbgStep *t     = &d->step;
    iz       depth = d->depth;
    DbgCome  r     = {};
    do {
        r.call = place ? place->call : dwcallat(&d->vars, (iz)at);
        b32 back = dbgback(t, &d->vars, depth, func, r.call);
        b32 amid = depth==t->out.depth && !back;
        if (ask && (amid || (t->rest && back))) {
            i32 how = !t->rest && t->how==SWASHM_STEP_OUT ? (i32)SWASHM_STEP_OVER : t->how;
            dbgstepup(d, how, at, r.call);
            t->back = amid && !t->rest;
        }
        b32 more = dbgmore(t, depth, func, place);
        b32 here = place && !more && marks&MARK_POINT && dbgbreaks(d, place);
        r.kind = here && dbghit(d, at, place) ? HALT_BREAK : HALT_NONE;
        if (!r.kind && t->how && ask) {
            r.how  = dbgmove(t, &d->vars, depth, func, r.call, place, more);
            r.how  = r.how || place ? r.how : dbgstepback(d, at, r.call);
            r.kind = r.how ? HALT_NONE : HALT_STEP;
        }
        place = place ? dbgdeeper(d->places, place) : 0;
    } while (!r.kind && place);
    return r;
}

// The same with what a breakpoint on the instruction does, or a step by it.
// If the guest doesn't stop, its step goes on. The step under way is only
// asked where it ends by Swashm's: of any other site, where there may be a
// breakpoint that was declined, it is told nothing, to end where it would
// have without that.
static DbgCome dbgarrive(Dbg *d, swashm_Frame *f, i32 marks, b32 ends)
{
    DbgCome r = {};
    r.call = DBG_INNER;
    if (marks&MARK_ADDR && dbghit(d, f->offset, 0)) {
        r.kind = HALT_BREAK;
        r.call = dbghitcall(d, f->offset);
        return r;
    }
    b32 ask = ends && d->step.how;
    if (ask || marks&MARK_POINT) {
        DbgStep was = d->step;
        dbgsited(&d->step, d->depth, f->funcidx,
                 f->offset == swashm_debugfunc(d->module, f->funcidx).start);
        r = dbgcome(d, f->funcidx, f->offset, marks, dbgplaceat(d->places, f->offset), ask);
        d->step = ask ? d->step : was;
    }
    if (!r.kind && ends && !ask) {
        r.kind = HALT_STEP;
        r.call = DBG_INNER;
    } else if (!r.kind && ask) {
        dbgstepgo(d, r.how);
    } else if (!r.kind) {
        dbgrearm(d);
    }
    return r;
}

// Before the guest runs any code, its exec's hook set.
static void dbgbegin(Dbg *d, swashm_Exec *x)
{
    d->exec     = x;
    d->inst     = 0;
    d->starting = 1;
    d->step     = {};
    d->halt     = HALT_NONE;
    d->nthrown  = 0;
    d->nunsure  = 0;
    d->ntags    = 0;
    d->stepsites[0] = d->stepsites[1] = 0;
    d->stepleft = 0;
    dbgarm(d, SWASHM_STEP_INTO, 0);  // to mark it before a start function runs
}

// Its instance is made, or an export of that is about to be called.
static void dbgcalling(Dbg *d, swashm_Instance *inst)
{
    if (d->starting) {
        d->starting = 0;
        d->inst     = inst;
        dbgmark(d);
    }
    d->step = {};
    d->told = 0;
    d->way  = {};
    dbgarm(d, SWASHM_STEP_NONE, SWASHM_MARK_STMT);
}

// That call is over, however it ended, and its step with it.
static void dbgended(Dbg *d)
{
    d->halt       = HALT_NONE;
    d->frames.len = 0;
    dbgstepend(d);
}

// Its instance is gone, and the exec.
static void dbgdropped(Dbg *d)
{
    d->exec       = 0;
    d->inst       = 0;
    d->halt       = HALT_NONE;
    d->frames.len = 0;
}

// The debug hook's event, on the guest's thread: HALT_* if it stops. With
// pause it was asked to, and does if this is a site.
static i32 dbgevent(Dbg *d, swashm_DebugEvent *e, b32 pause)
{
    swashm_DebugFrame f = {};
    d->depth  = swashm_debugframes(e->exec, &f, 1);
    d->hosted = d->depth && f.frame.funcidx<0;
    if (e->event == SWASHM_EV_FAULT) {
        dbghalt(d, HALT_TRAP);
        return d->halt;
    } else if (e->event == SWASHM_EV_THROW) {
        if (dbgthrew(d, e)) {
            dbghalt(d, HALT_THROW);
            return d->halt;
        } else if (d->step.how) {  // any frame may catch it, not only those the step knows
            dbgarm(d, d->how, SWASHM_MARK_STMT);
        }  // while one by instruction goes on as it is, to where it lands
        return HALT_NONE;
    } else if (e->event == SWASHM_EV_OUTOFFUEL) {
        return HALT_NONE;
    }

    i32 marks = e->marks;
    if (d->starting) {  // in its start function
        dbgcalling(d, f.frame.instance);
        marks = swashm_debugmark(d->inst, f.frame.offset, -1);
    }
    DbgCome r = dbgarrive(d, &f.frame, marks, dbgends(d, marks));
    if (!r.kind && pause) {
        r.kind = HALT_PAUSE;
        r.call = DBG_INNER;
    }
    if (r.kind) {
        d->haltmarks = marks;
        dbghalt(d, r.kind, r.call);
    }
    return r.kind;
}

// It stopped in a host function, not by an event (HALT_PAUSE, HALT_IMPORT).
static void dbghost(Dbg *d, i32 kind)
{
    d->haltmarks = 0;
    dbghalt(d, kind);
}


// Going on, on the window's thread

// Begin a step (SWASHM_STEP_*) from the stop: from the nearest frame of
// the user's own, else into the first it comes to. With rest it only goes
// on, past what is left of the lines it is amid. If it stopped at the line
// of an inlined call, it may stop at once, at the first in that.
static DbgCome dbgstepbegin(Dbg *d, Arena scratch, i32 how, b32 rest)
{
    iz                 n = d->depth;
    swashm_DebugFrame *f = alloc<swashm_DebugFrame>(&scratch, n);
    swashm_debugframes(d->exec, f, n);
    iz      b = dbgownframe(d, f, n, 0);
    DbgCome r = {};
    r.how   = rest ? (i32)SWASHM_STEP_NONE : SWASHM_STEP_INTO;
    d->step = {};
    if (b >= 0) {
        i64       at = f[b].frame.offset;
        DbgPlace *l  = b ? 0 : dbgplaceat(d->places, at);
        for (; l && l->call!=d->haltcall; l = dbgdeeper(d->places, l)) {}
        DbgLine in = dbgframeline(d, f+b, n-b, at, l ? l->call : (i32)DBG_INNER);
        r.how = dbgstepin(d, how, rest, f+b, n-b, in);
        l     = l ? dbgdeeper(d->places, l) : 0;
        if (l) {
            i32 marks = swashm_debugmark(d->inst, (iz)at, -1);
            r = dbgcome(d, f->frame.funcidx, at, marks, l, 1);
        }
    } else {
        d->step.how = r.how;
    }
    if (!r.kind) {
        dbgstepgo(d, r.how);
    }
    return r;
}

// How the guest is to go on from its stop (GO_*), which it then may, unless
// this gives a HALT_*: then it is at another stop at once, without running.
static i32 dbggo(Dbg *d, Arena scratch, i32 how)
{
    i32 was = d->halt;
    d->halt = HALT_NONE;
    if (!was || was==HALT_TRAP) {
        return HALT_NONE;  // it isn't stopped, or only ends
    } else if (how==GO_ASWAS && was==HALT_PAUSE) {
        // Its step is as dbgevent left it. But a breakpoint may have been
        // set right here, where Swashm won't stop again
        i64     at    = d->hosted || !d->frames.len ? -1 : d->frames[0].frame.offset;
        i32     marks = at<0 ? -1 : swashm_debugmark(d->inst, (iz)at, -1);
        i32     fresh = marks<0 ? 0 : marks & ~d->haltmarks & (MARK_POINT|MARK_ADDR);
        DbgCome r     = {};
        if (fresh) {
            r = dbgarrive(d, &d->frames[0].frame, fresh, 0);
        }
        if (r.kind) {
            dbghalt(d, r.kind, r.call);
        }
        return r.kind;
    }

    dbgstepend(d);
    if (how>=GO_OVER1 && how<=GO_OUT1) {
        dbgarm(d, how==GO_OVER1 ? SWASHM_STEP_OVER
                : how==GO_INTO1 ? SWASHM_STEP_INTO : SWASHM_STEP_OUT, 0);
        return HALT_NONE;
    }
    i32 step = how==GO_OVER ? SWASHM_STEP_OVER
             : how==GO_INTO ? SWASHM_STEP_INTO : SWASHM_STEP_OUT;
    DbgCome r = dbgstepbegin(d, scratch, step, step==SWASHM_STEP_OUT && how!=GO_OUT);
    if (r.kind) {
        dbghalt(d, r.kind, r.call);
    } else if (was==HALT_THROW && d->step.how) {
        dbgarm(d, d->how, SWASHM_MARK_STMT);  // as at a throw (dbgevent)
    }
    return r.kind;
}
