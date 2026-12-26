// console.cpp: what the program wrote, and was given, as lines
//
// Text is kept by the lines that a view shows, the last CON_KEEP bytes of
// it at least, with who wrote what in runs beside it. A terminal's controls are only
// taken so far that a program's output can be read: a carriage return
// begins the line again, as progress bars have it, and escape sequences,
// colors for the most part, are dropped.
//
// This is free and unencumbered software released into the public domain.

enum : iz {
    CON_KEEP  = (iz)16 << 20,
    CON_CAP   = 2*CON_KEEP,  // once this is full, or one of the lists has
    CON_LINES = (iz)2 << 20, //   so many, the first part of it goes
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
    i32            esc[CON_COUNT];  // how far it is in an escape sequence, by stream
    i64            changes;   // for a view to tell,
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
    c->changes++;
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

// Whether a byte is part of an escape sequence, by how far that is: 1 past
// its ESC, 2 in a CSI's, 3 in an OSC's, which ends with BEL or ESC \.
static b32 conescape(i32 *esc, u8 b)
{
    i32 was = *esc;
    if (b == 0x1b) {
        *esc = was==3 ? 4 : 1;
    } else if (was == 1) {
        *esc = b=='[' ? 2 : b==']' ? 3 : b>=0x20 && b<0x30 ? 1 : 0;
    } else if (was == 2) {
        *esc = b>=0x40 && b<0x7f ? 0 : 2;
    } else if (was == 3) {
        *esc = b==7 ? 0 : 3;
    } else if (was == 4) {
        *esc = 0;
    }
    return was || b==0x1b;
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
        if (c->again) {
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
    c->changes += s.len > 0;
}

static Str conline(Console *c, iz i)
{
    ConLine t = c->lines[i];
    return {c->text+t.beg, t.end-t.beg};
}
