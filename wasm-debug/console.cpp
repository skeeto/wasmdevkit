// console.cpp: what the program wrote, and was given, as lines
//
// Text is kept by the lines that a view shows, with who wrote what in runs
// beside it. When there is too much of either, the first part goes, so that
// CON_KEEP bytes are left, or half of CON_LINES. A terminal's controls are
// only taken so far that a program's output can be read: a carriage return
// begins the line again, as progress bars have it, and escape sequences,
// colors for the most part, are dropped.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    CON_KEEP  = (iz)16 << 20,
    CON_CAP   = 2*CON_KEEP,  // bytes of text at most,
    CON_LINES = (iz)2 << 20, //   and lines, and runs
    CON_WIDE  = 4096,        // bytes of a line, which is then broken
};

enum : i32 { CON_IN, CON_OUT, CON_ERR, CON_COUNT };  // as a stream's number

struct ConLine {
    iz beg;
    iz end;
};

struct ConRun {  // from beg to the next
    iz  beg;
    i32 stream;
};

struct Console {
    Region        *mem[3];
    Arena          a[3];      // the text's, the lines' and the runs'
    u8            *text;
    iz             len;
    Slice<ConLine> lines;     // there is always one, the last, to go on with
    Slice<ConRun>  runs;
    b32            again;     // a carriage return came: what's next begins it again
    i32            esc[CON_COUNT];  // ESC_*, of each stream
    i64            cleared;   // how many times it was,
    i64            dropped;   //   and how many of the first lines are gone
};

static void conclear(Console *c)
{
    for (iz i = 0; i < countof(c->mem); i++) {
        c->mem[i] = c->mem[i] ? c->mem[i] : os_reserve((iz)1<<32);
        regiondecommit(c->mem[i], 0);
        c->a[i] = newarena(c->mem[i]);
    }
    c->text  = allocbytes(&c->a[0], CON_CAP);
    c->len   = 0;
    c->lines = push(&c->a[1], Slice<ConLine>{}, ConLine{});
    c->runs  = {};
    c->again = 0;
    c->cleared++;
    for (iz i = 0; i < countof(c->esc); i++) {
        c->esc[i] = 0;
    }
}

static iz conrun(Console *c, iz at)  // the run of the byte there
{
    iz lo = 0;
    iz hi = c->runs.len;
    while (lo < hi) {
        iz mid = lo + (hi - lo)/2;
        if (c->runs[mid].beg <= at) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo ? lo-1 : 0;
}

// Let go of the first lines, so that at most half is left of what there may
// be. A line has few of either: CON_WIDE.
static void contrim(Console *c)
{
    iz n = c->lines.len>CON_LINES/2 ? c->lines.len-CON_LINES/2 : 0;
    for (; n<c->lines.len-1 && (c->len-c->lines[n].beg>CON_KEEP ||
                                c->runs.len-conrun(c, c->lines[n].beg)>CON_LINES/2); n++) {}
    iz cut = c->lines[n].beg;
    __builtin_memmove(c->text, c->text+cut, (uz)(c->len-cut));
    c->len -= cut;
    for (iz i = n; i < c->lines.len; i++) {
        c->lines[i-n] = {c->lines[i].beg-cut, c->lines[i].end-cut};
    }
    c->lines.len -= n;
    c->dropped   += n;
    iz k = conrun(c, cut);
    for (iz i = k; i < c->runs.len; i++) {
        c->runs[i-k]     = c->runs[i];
        c->runs[i-k].beg = c->runs[i].beg>cut ? c->runs[i].beg-cut : 0;
    }
    c->runs.len -= k;
}

static void conbreak(Console *c)  // begin another line
{
    c->lines = push(&c->a[1], c->lines, ConLine{c->len, c->len});
    c->again = 0;
}

enum : i32 {     // how far it is in an escape sequence
    ESC_NONE,
    ESC_BEGUN,   // past its ESC
    ESC_CSI,     // to end with a letter
    ESC_OSC,     // to end with BEL, or ESC and a backslash
    ESC_OSCEND,  // past that ESC
};

static b32 conescape(i32 *esc, u8 b)  // whether a byte is part of one
{
    i32 was = *esc;
    if (b == 0x1b) {
        *esc = was==ESC_OSC ? ESC_OSCEND : ESC_BEGUN;
        return 1;
    }
    switch (was) {
    case ESC_BEGUN:
        *esc = b=='['           ? ESC_CSI
             : b==']'           ? ESC_OSC
             : b>=0x20 && b<0x30 ? ESC_BEGUN : ESC_NONE;
        break;
    case ESC_CSI:    *esc = b>=0x40 && b<0x7f ? ESC_NONE : ESC_CSI; break;
    case ESC_OSC:    *esc = b==7              ? ESC_NONE : ESC_OSC; break;
    case ESC_OSCEND: *esc = ESC_NONE;                               break;
    }
    return was != ESC_NONE;
}

// Take as much of a text at once as is nothing but the last line's, by the
// same writer: how many bytes, 0 if that isn't so simple.
static iz conplain(Console *c, i32 stream, Str s)
{
    ConLine *line = &c->lines[c->lines.len-1];
    iz       most = CON_WIDE - (line->end - line->beg);
    most = most<CON_CAP-2-c->len ? most : CON_CAP-2-c->len;
    most = most<s.len            ? most : s.len;
    if (c->again || !c->runs.len || c->runs[c->runs.len-1].stream!=stream) {
        return 0;
    }
    iz n = 0;
    for (; n<most && s.data[n]>=0x20 && s.data[n]!=0x7f; n++) {}
    if (n > 0) {
        copybytes(c->text+c->len, s.data, n);
        c->len    += n;
        line->end  = c->len;
    }
    return n>0 ? n : 0;
}

static void conput(Console *c, i32 stream, Str s)
{
    for (iz i = 0; i < s.len; i++) {
        u8 b = s.data[i];
        if (c->len>CON_CAP-2 || c->lines.len>=CON_LINES || c->runs.len>=CON_LINES) {
            contrim(c);
        }
        if (conescape(&c->esc[stream], b)) {
            continue;
        } else if (b == '\n') {
            conbreak(c);
            continue;
        } else if (b == '\r') {
            c->again = 1;
            continue;
        }
        b32      odd  = b<0x20 && b!='\t';  // a control character's place
        ConLine *line = &c->lines[c->lines.len-1];
        iz       some = conplain(c, stream, cuthead(s, i));
        if (some) {
            i += some - 1;
            continue;
        } else if (c->again) {
            c->again = 0;
            c->len   = line->end = line->beg;
            for (; c->runs.len && c->runs[c->runs.len-1].beg>=c->len; c->runs.len--) {}
        }
        // Broken between characters, though one of many bytes isn't UTF-8
        iz wide = line->end - line->beg;
        if (wide>=CON_WIDE && ((b&0xc0)!=0x80 || wide>=CON_WIDE+4)) {
            conbreak(c);
            line = &c->lines[c->lines.len-1];
        }
        if (!c->runs.len || c->runs[c->runs.len-1].stream!=stream) {
            c->runs = push(&c->a[2], c->runs, ConRun{c->len, stream});
        }
        c->text[c->len++] = odd ? 0xc2 : b;
        if (odd) {
            c->text[c->len++] = 0xb7;
        }
        line->end = c->len;
    }
}

static Str conline(Console *c, iz i)
{
    ConLine t = c->lines[i];
    return {c->text+t.beg, t.end-t.beg};
}
