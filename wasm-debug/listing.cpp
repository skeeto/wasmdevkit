// listing.cpp: a view of rows of text in fixed cells
//
// It has a gutter of marks and labels, a cursor, a selection, and marks
// along its scroll bar. The sources, the disassembly and the console are
// each one.
//
// Rows come from the caller one at a time, as they are drawn, by a
// function, so that a listing may have millions, formatted only where
// it shows. It keeps its own scroll position, in whole pixels as i64,
// and not ImGui's f32, which has no odd pixels past 16M (row 621,000 at
// 27 px). A row revealed is therefore also in place in the same frame.
//
// The cursor is the listing's own. What another view points at here is
// only a mark on rows (MARK_LINK), and the caller may reveal those, but
// only the user, or a stop, moves the cursor (listgoto).
//
// This is free and unencumbered software released into the public domain.

enum : u32 {
    MARK_BREAK  = 1<<0,  // a breakpoint
    MARK_OFF    = 1<<1,  //   switched off
    MARK_LOST   = 1<<2,  //   that stops nothing: there is no code there
    MARK_STOP   = 1<<3,  // execution stopped here
    MARK_CALLER = 1<<4,  // a frame of the stack is here
    MARK_CODE   = 1<<5,  // there is code: a breakpoint may be set
    MARK_LINK   = 1<<6,  // the other view's cursor is on this
};

enum : i32 {
    ROW_CODE,  // a line of source, or an instruction
    ROW_HEAD,  // a function's first
    ROW_NOTE,  // a line of source quoted among its instructions
};

enum : i32 {
    REVEAL_EDGE,    // only if out of view, and then a third of the way down
    REVEAL_LAST,    // at the bottom, always
};

struct ListRow {
    Str          label;  // the gutter's: a line number or an address
    Str          text;
    Slice<HlTok> toks;   // cover text
    i32          kind;
    u32          marks;
};

struct ListMark {
    i64 row;
    u32 color;
};

struct Listing {
    // In, each frame
    ListRow       (*row)(void *ctx, Arena *a, i64 i);
    void           *ctx;
    i64             nrows;
    i32             labelw;     // the labels' width, in cells, or -1 for no gutter
    i32             tabs;       // cells from one tab stop to the next
    Slice<ListMark> ruler;      // drawn along the scroll bar
    Str             find;       // marked where it shows, in any case
    // Kept
    i32             rowh;       // of the last frame, in pixels
    i32             cellw;
    i64             y;          // the scroll position, in pixels
    i64             x;
    i64             cur;        // the cursor: a row, and a byte of its text
    i32             off;
    i32             want;       // 1 + the cell that it's to keep from row to row, or 0
    i64             anchor;     // the selection's other end
    i32             anchoroff;
    i32             widest;     // cells, grown as rows are drawn
    f32             wheel;      // the parts of a pixel not scrolled yet,
    f32             wheelx;     //   and that sideways
    b32             dragging;
    i64             reveal;     // 1 + the row to bring into view, else 0
    i32             how;
    b32             again;      // it was, in a frame that didn't have its size yet
    // Out
    b32             focused;    // it has the keyboard
    b32             moved;      // the user moved the cursor,
    b32             scrolled;   //   or the view, up or down
    i64             toggle;     // 1 + the row whose gutter was clicked, else 0
    b32             menu;       // its menu was asked for, of the cursor's row
    i64             hover;      // 1 + the row under the mouse, else 0
    i32             hoveroff;   // the byte of its text there, else -1
    i64             top;        // the rows wholly in view: [top, end)
    i64             end;
};

static ImVec2 v2(f32 x, f32 y)
{
    ImVec2 r;
    r.x = x;
    r.y = y;
    return r;
}

static i32 cpcells(i32 cp)  // roughly East Asian Width
{
    return cp>=0x1100 && (cp<0x1160 || (cp>=0x2e80 && cp<0xa4d0) ||
           (cp>=0xac00 && cp<0xd7a4) || (cp>=0xf900 && cp<0xfb00) ||
           (cp>=0xfe30 && cp<0xfe70) || (cp>=0xff00 && cp<0xff61) ||
           (cp>=0x1f300 && cp<0x1f650) || (cp>=0x20000 && cp<0x3fffe)) ? 2 : 1;
}

// Text's cells when each byte is one: ASCII without tabs, as most is.
static b32 plaincells(Str s)
{
    for (iz i = 0; i < s.len; i++) {
        if (s.data[i]<' ' || s.data[i]>=0x80) return 0;
    }
    return 1;
}

// The cell after the character at *i, with tab stops so many cells apart.
static i32 cellnext(Str s, iz *i, i32 cell, i32 tabs)
{
    if (s.data[*i] == '\t') {
        ++*i;
        return cell + tabs - cell%tabs;
    }
    return cell + cpcells(utf8decode(s, i));
}

static i32 celloff(Str s, i32 off, i32 tabs)  // a byte's cell
{
    i32 cell = 0;
    for (iz i = 0; i < off && i < s.len;) {
        cell = cellnext(s, &i, cell, tabs);
    }
    return cell;
}

static i32 offcell(Str s, f32 cell, i32 tabs)  // the byte at a cell, to its nearest edge
{
    i32 at = 0;
    for (iz i = 0; i < s.len;) {
        iz  was  = i;
        i32 next = cellnext(s, &i, at, tabs);
        if (cell < (f32)(at+next)/2) {
            return (i32)was;
        }
        at = next;
    }
    return (i32)s.len;
}

static void listreveal(Listing *l, i64 row, i32 how)
{
    l->reveal = row + 1;
    l->how    = how;
}

static void listgoto(Listing *l, i64 row, i32 off)
{
    l->cur  = l->anchor    = row;
    l->off  = l->anchoroff = off;
    l->want = 0;
}

// It has so many rows now, others perhaps: neither end of the selection may
// be past them.
static void listrows(Listing *l, i64 n)
{
    l->nrows = n;
    if (l->cur>=n || l->anchor>=n) {
        listgoto(l, 0, 0);
        l->y = 0;
    }
}

static b32 listselecting(Listing *l)
{
    return l->cur!=l->anchor || l->off!=l->anchoroff;
}

struct ListRange {
    i64 row0;
    i32 off0;
    i64 row1;
    i32 off1;
};

static ListRange listrange(Listing *l)
{
    b32 fwd = l->anchor<l->cur || (l->anchor==l->cur && l->anchoroff<=l->off);
    ListRange r = {l->anchor, l->anchoroff, l->cur, l->off};
    return fwd ? r : ListRange{l->cur, l->off, l->anchor, l->anchoroff};
}

static Str listselected(Arena *perm, Listing *l)
{
    ListRange r = listrange(l);
    Buf b(perm, 256);
    for (i64 i = r.row0; i <= r.row1; i++) {
        // The row's text stays where it is, amid what is copied: what it
        // takes is little beside that, and the arena is only for this
        Str s = l->row(l->ctx, perm, i).text;
        iz  beg = i==r.row0 ? r.off0 : 0;
        iz  end = i==r.row1 ? r.off1 : s.len;
        end = end<s.len ? end : s.len;
        beg = beg<end   ? beg : end;
        print(&b, span(s.data+beg, s.data+end));
        if (i < r.row1) {
            print(&b, "\n");
        }
    }
    return finish(&b);
}

struct ListWord {  // bytes of a row
    i32 beg;
    i32 end;
};

// The name around a byte of a row, or if that is of none, the byte alone.
static ListWord listword(Str s, i32 at)
{
    at = at<s.len ? at : (i32)s.len-1;
    if (at < 0) {
        return {};
    }
    ListWord r    = {at, at+1};
    b32      name = hlidchar(s[at]);
    for (; name && r.beg>0     && hlidchar(s[r.beg-1]); r.beg--) {}
    for (; name && r.end<s.len && hlidchar(s[r.end]);   r.end++) {}
    return r;
}

// The next row, from one, wrapping, that has text in any case, else -1.
static i64 listfind(Listing *l, Arena scratch, Str pat, i64 from, i32 dir)
{
    for (i64 n = 0; pat.len && n < l->nrows; n++) {
        i64   i = from + dir*(n+1);
        i = (i%l->nrows + l->nrows) % l->nrows;
        Arena a = scratch;
        if (findfold(l->row(l->ctx, &a, i).text, pat) >= 0) {
            return i;
        }
    }
    return -1;
}

// What the parts of a frame share. Lengths are in pixels.
struct ListPen {
    Palette    *pal;
    ImDrawList *dl;
    ImFont     *font;
    f32         size;
    f32         adv;    // a cell's width,
    f32         rowh;   //   and a row's height
    f32         texty;  // where in that the text begins
    f32         px;     // a thin line's width
    ImVec2      at;     // the view's corner
    f32         strip;  // the marks' column,
    f32         gut;    //   and with it the labels', 0 for no gutter
    f32         x0;     // where the text would begin, as it's scrolled
    f32         x1;     // where its part ends
    f32         vw;     // the text's part of the view
    f32         vh;
    f32         bar;    // a scroll bar's width
    i32         cell0;  // the cells in view: [cell0, cell1)
    i32         cell1;
    i32         tabs;
};

struct ListAt {  // a byte of a row, and its cell
    iz  off;
    i32 cell;
};

static void listmove(ListPen *p, Str s, ListAt *at, iz off)  // on to another, further right
{
    while (at->off<off && at->off<s.len) {
        at->cell = cellnext(s, &at->off, at->cell, p->tabs);
    }
}

// Draw text[beg..end) of a row, only what shows. The parts of a row come in
// order, each from where the last one was.
static void listtext(ListPen *p, f32 y, u32 color, Str s, i32 beg, i32 end, b32 plain,
                     ListAt *at)
{
    if (plain) {
        beg = beg>p->cell0 ? beg : p->cell0;
        end = end<p->cell1 ? end : p->cell1;
        if (beg < end) {
            p->dl->AddText(p->font, p->size, v2(p->x0 + (f32)beg*p->adv, y), color,
                           s.cdata+beg, s.cdata+end);
        }
        return;
    }
    listmove(p, s, at, beg);
    while (at->off<end && at->cell<p->cell1) {
        ListAt was = *at;
        listmove(p, s, at, at->off+1);
        if (at->cell>p->cell0 && s.data[was.off]>' ') {
            p->dl->AddText(p->font, p->size, v2(p->x0 + (f32)was.cell*p->adv, y), color,
                           s.cdata+was.off, s.cdata+at->off);
        }
    }
}

// What the gutter's first column shows of a row, centered at x and y: a
// breakpoint's dot, a ring if it is off or there is no code, faint where
// a click would set one, and over it an arrow where execution stopped,
// or where a caller of that is.
static void listmarks(Palette *pal, ImDrawList *dl, f32 x, f32 y, f32 h, f32 px, u32 marks,
                      b32 faint)
{
    f32    r = (f32)(i32)(0.36f*h + 0.5f);
    ImVec2 c = v2(x, y);
    if (marks&MARK_BREAK && !(marks&(MARK_OFF|MARK_LOST))) {
        dl->AddCircleFilled(c, r, pal->red);
    } else if (marks & MARK_BREAK) {
        dl->AddCircle(c, r - px, marks&MARK_LOST ? pal->dim : pal->red, 0, 1.6f*px);
    } else if (faint) {
        dl->AddCircleFilled(c, r, fade(pal->red, 0.35f));
    }
    if (marks & (MARK_STOP|MARK_CALLER)) {
        u32    col = marks&MARK_STOP ? pal->amber : pal->green;
        f32    a   = 0.30f*h, b = 0.15f*h;
        ImVec2 pts[] = {
            v2(x-a, y-b), v2(x, y-b), v2(x, y-a), v2(x+a, y), v2(x, y+a), v2(x, y+b), v2(x-a, y+b),
        };
        dl->AddConcavePolyFilled(pts, countof(pts), col);
        dl->AddPolyline(pts, countof(pts), pal->dark ? hex(0x1b1c1f) : hex(0x5a4300),
                        px, ImDrawFlags_Closed);
    }
}

static i32 charnext(Str s, i32 off, i32 dir)  // the byte of the next character, or the one before
{
    do {
        off += dir;
    } while (off>0 && off<s.len && (s[off]&0xc0)==0x80);
    return off<0 ? 0 : off>s.len ? (i32)s.len : off;
}

static void listall(Listing *l, Arena scratch)  // select it all, with the view as it is
{
    l->anchor    = 0;
    l->anchoroff = 0;
    l->cur       = l->nrows - 1;
    l->off       = (i32)l->row(l->ctx, &scratch, l->cur).text.len;
}

// The keyboard's: moves the cursor, a page with the view. In one that follows
// its end, that's from what shows, if the cursor is elsewhere.
static void listkeys(Listing *l, Arena scratch, i32 page, i64 rowh)
{
    ImGuiIO &io    = ImGui::GetIO();
    b32      shift = io.KeyShift;
    b32      ctrl  = io.KeyCtrl;
    i64      end   = l->end<l->nrows ? l->end : l->nrows;  // it may have lost some since
    b32      away  = l->how==REVEAL_LAST && end && (l->cur<l->top || l->cur>=end);
    i64      row   = away ? end-1 : l->cur;
    i32      off   = away ? 0 : l->off;
    i32      want  = 0;
    Str      text  = l->row(l->ctx, &scratch, row).text;
    if (io.KeyAlt) {
        return;
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) {
        listall(l, scratch);
        return;
    } else if (ctrl && ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        l->y += rowh;  // the view alone
        return;
    } else if (ctrl && ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        l->y -= rowh;
        return;
    }
    i32 by = ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1
           : ImGui::IsKeyPressed(ImGuiKey_UpArrow)   ? -1
           : ImGui::IsKeyPressed(ImGuiKey_PageDown)  ? page
           : ImGui::IsKeyPressed(ImGuiKey_PageUp)    ? -page : 0;
    if (by) {
        want  = l->want ? l->want : 1+celloff(text, off, l->tabs);
        row  += by;
        l->y += by*by>1 ? by*rowh : 0;
    } else if (ImGui::IsKeyPressed(ImGuiKey_Home)) {
        row = ctrl ? 0 : row;
        off = 0;
    } else if (ImGui::IsKeyPressed(ImGuiKey_End)) {
        row = ctrl ? l->nrows-1 : row;
        off = 1 << 30;
    } else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
        off = charnext(text, off, -1);
    } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
        off = charnext(text, off, +1);
    } else {
        return;
    }
    row = row<0 ? 0 : row>=l->nrows ? l->nrows-1 : row;
    if (want) {
        text = l->row(l->ctx, &scratch, row).text;
        off  = offcell(text, (f32)(want-1), l->tabs);
    } else if (row != l->cur) {
        text = l->row(l->ctx, &scratch, row).text;
    }
    l->cur   = row;
    l->off   = off<text.len ? off : (i32)text.len;
    l->want  = want;
    l->moved = 1;
    if (!shift) {
        l->anchor    = l->cur;
        l->anchoroff = l->off;
    }
}

// The mouse's, over the text and the gutter, which are one item.
static void listmouse(Listing *l, ListPen *p, Arena scratch, b32 over)
{
    ImGuiIO &io     = ImGui::GetIO();
    b32      active = ImGui::IsItemActive();
    b32      press  = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    b32      rpress = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    ImVec2   m      = io.MousePos;
    b32      gutter = m.x < p->at.x+p->gut;
    i64      rowh   = (i64)p->rowh;
    if (over && !io.KeyCtrl) {
        f32 y = l->wheel  - (io.KeyShift ? 0 : 3*p->rowh*io.MouseWheel);
        f32 x = l->wheelx - 3*p->adv*(io.KeyShift ? io.MouseWheel : io.MouseWheelH);
        l->y     += (i64)y;
        l->x     += (i64)x;
        l->wheel  = y - (f32)(i64)y;
        l->wheelx = x - (f32)(i64)x;
    }
    if (!over && !active) {
        return;
    }

    i64 row = (i64)((f64)(m.y - p->at.y) + (f64)l->y) / rowh;
    if (active && m.y<p->at.y) {                 // dragged past the edges:
        l->y -= (i64)(p->at.y - m.y)/4 + 1;      //   scroll
        row   = l->y / rowh;
    } else if (active && m.y>p->at.y+p->vh) {
        l->y += (i64)(m.y - p->at.y - p->vh)/4 + 1;
        row   = (l->y + (i64)p->vh) / rowh;
    }
    b32 in = row>=0 && row<l->nrows;
    row = row<0 ? 0 : row>=l->nrows ? l->nrows-1 : row;
    ListRow r    = l->row(l->ctx, &scratch, row);
    f32     cell = (m.x - p->x0) / p->adv;
    i32     off  = offcell(r.text, cell, l->tabs);
    if (over && in) {
        b32 text = !gutter && cell>=0 && cell<(f32)celloff(r.text, (i32)r.text.len, l->tabs);
        l->hover    = row + 1;
        l->hoveroff = text ? offcell(r.text, cell-0.5f, l->tabs) : -1;
    }
    if (press && gutter && in) {
        l->toggle = row + 1;
    } else if (press && !gutter) {
        l->dragging = 1;
        l->moved    = 1;
        l->cur      = row;
        l->off      = off;
        l->want     = 0;
        if (!io.KeyShift) {
            l->anchor    = row;
            l->anchoroff = off;
        }
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            ListWord w = listword(r.text, off);
            l->anchoroff = w.beg;
            l->off       = w.end;
            l->dragging  = 0;
        }
    } else if (active && l->dragging) {
        l->moved |= l->cur != row;
        l->cur    = row;
        l->off    = off;
        l->want   = 0;
    } else if (rpress) {
        ListRange s = listrange(l);
        if (gutter || row<s.row0 || row>s.row1) {
            listgoto(l, row, off);
            l->moved = 1;
        }
        l->menu = 1;
    }
    if (over && !gutter) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    }
}

// Scroll sideways until the cursor shows, with some room beside it.
static void listside(Listing *l, ListPen *p, Arena scratch)
{
    enum : i32 { ROOM = 4 };  // cells
    Str text = l->row(l->ctx, &scratch, l->cur).text;
    i32 cell = celloff(text, l->off, l->tabs);
    i32 all  = celloff(text, (i32)text.len, l->tabs);
    i64 lo   = (i64)((f32)(cell>ROOM ? cell-ROOM : 0)*p->adv);
    i64 hi   = (i64)((f32)(cell+ROOM)*p->adv - p->vw);
    l->widest = all>l->widest ? all : l->widest;
    if ((f32)cell*p->adv < (f32)l->x) {
        l->x = lo;
    } else if ((f32)(cell+1)*p->adv > (f32)l->x+p->vw) {
        l->x = hi;
    }
}

// Bring a row into view that was asked for. A window's first frame may not
// have its size yet, so that is done once more in the next.
static void listshow(Listing *l, ListPen *p, Arena scratch)
{
    if (!l->reveal) {
        return;
    }
    i64 rowh = (i64)p->rowh;
    i64 vh   = (i64)p->vh;
    i64 y    = (l->reveal - 1)*rowh;
    b32 out  = y<l->y+rowh || y+2*rowh>l->y+vh;
    if (l->how == REVEAL_LAST) {
        l->y = y + rowh - vh;
    } else if (out || l->again) {
        l->y     = y - vh/3;
        l->again = 1;
    }
    if (l->how!=REVEAL_LAST && l->cur==l->reveal-1) {
        listside(l, p, scratch);
    }
    if (!ImGui::IsWindowAppearing()) {
        l->reveal = 0;
        l->again  = 0;
    }
}

// A row but for its gutter: what is behind the text, the strongest last, and
// that.
static void listrow(Listing *l, ListPen *p, ListRow r, i64 i, f32 y)
{
    Palette   *pal   = p->pal;
    ListRange  sel   = listrange(l);
    b32        some  = listselecting(l);
    b32        plain = plaincells(r.text);
    i32        cells = plain ? (i32)r.text.len : celloff(r.text, (i32)r.text.len, l->tabs);
    ImVec2     lo    = v2(p->at.x + p->gut, y);
    ImVec2     hi    = v2(p->x1, y + p->rowh);
    l->widest = cells>l->widest ? cells : l->widest;

    if (r.marks&MARK_LINK && !(r.marks&MARK_STOP)) {
        p->dl->AddRectFilled(lo, hi, fade(pal->accent, 0.12f));
    }
    if (r.marks&MARK_BREAK && !(r.marks&(MARK_OFF|MARK_LOST|MARK_STOP))) {
        p->dl->AddRectFilled(lo, hi, fade(pal->red, 0.16f));
    }
    if (r.marks & (MARK_STOP|MARK_CALLER)) {
        // A faint wash, as the text's contrast falls with it (4.6 to 1 at
        // least at this one), and an outline to find it by
        u32 col = r.marks&MARK_STOP ? pal->amber : pal->green;
        p->dl->AddRectFilled(lo, hi, fade(col, 0.10f));
        p->dl->AddRect(lo, hi, fade(col, 0.70f), 0, p->px);
    }
    if (r.kind==ROW_HEAD && i) {
        p->dl->AddLine(lo, v2(hi.x, lo.y), pal->border, p->px);
    }
    if (i==l->cur && !some && p->gut>0) {
        u32 edge = fade(pal->text, l->focused ? 0.28f : 0.12f);
        p->dl->AddRect(v2(lo.x + p->px, lo.y), v2(hi.x - p->px, hi.y), edge, 0, p->px);
    }
    if (some && i>=sel.row0 && i<=sel.row1) {
        i32 c0 = i==sel.row0 ? celloff(r.text, sel.off0, l->tabs) : 0;
        i32 c1 = i==sel.row1 ? celloff(r.text, sel.off1, l->tabs) : cells+1;
        p->dl->AddRectFilled(v2(p->x0 + (f32)c0*p->adv, lo.y),
                             v2(p->x0 + (f32)c1*p->adv, hi.y), pal->sel);
    }
    ListAt at = {};
    for (iz k = 0; l->find.len && at.cell<p->cell1 && (k = findfold(r.text, l->find, k))>=0;) {
        listmove(p, r.text, &at, k);
        f32 c0 = p->x0 + p->adv*(f32)at.cell;
        k += l->find.len;
        listmove(p, r.text, &at, k);
        p->dl->AddRectFilled(v2(c0, lo.y), v2(p->x0 + p->adv*(f32)at.cell, hi.y), pal->find);
    }

    at = {};
    for (iz k = 0; k<r.toks.len && at.cell<p->cell1; k++) {
        HlTok t   = r.toks[k];
        u32   col = r.kind==ROW_NOTE ? fade(pal->hl[t.cls], 0.62f) : pal->hl[t.cls];
        listtext(p, y+p->texty, col, r.text, t.beg, t.end, plain, &at);
    }
    if (i==l->cur && l->focused) {
        f32 x = p->x0 + p->adv*(f32)celloff(r.text, l->off, l->tabs);
        f32 w = p->px<2 ? 2 : p->px;
        p->dl->AddRectFilled(v2(x, lo.y+p->px), v2(x+w, hi.y-p->px), pal->codetext);
    }
}

static void listgutter(Listing *l, ListPen *p, ListRow r, i64 i, f32 y)
{
    Palette *pal   = p->pal;
    b32      over  = ImGui::GetIO().MousePos.x < p->at.x+p->gut;
    b32      faint = over && l->hover==i+1 && r.marks&MARK_CODE;
    if (faint || r.marks&(MARK_BREAK|MARK_STOP|MARK_CALLER)) {
        listmarks(pal, p->dl, p->at.x + p->strip/2, y + p->rowh/2, p->rowh, p->px,
                  r.marks, faint);
    }
    if (r.marks & MARK_LINK) {
        f32 x = p->at.x + p->gut;
        p->dl->AddRectFilled(v2(x - 3*p->px, y), v2(x, y + p->rowh), pal->accent);
    }
    u32 col = i==l->cur || r.marks&MARK_STOP ? pal->text
            : r.marks&MARK_CODE              ? pal->dim : fade(pal->dim, 0.5f);
    f32 x   = p->at.x + p->strip + (f32)(l->labelw - (i32)r.label.len)*p->adv;
    p->dl->AddText(p->font, p->size, v2(x, y+p->texty), col,
                   r.label.cdata, r.label.cdata+r.label.len);
}

// The scroll bars, and the marks along the upright one.
static void listbars(Listing *l, ListPen *p, i64 most, i64 side, b32 hbar)
{
    ImRect vr(v2(p->x1, p->at.y), v2(p->x1 + p->bar, p->at.y + p->vh));
    ImS64  y  = l->y;
    ImS64  vh = (ImS64)p->vh;
    if (most>0 && ImGui::ScrollbarEx(vr, ImGui::GetID("##y"), ImGuiAxis_Y, &y, vh, most+vh)) {
        l->y = y;
    }
    for (iz i = 0; i < l->ruler.len; i++) {  // to the scale of the bar, and clear of its edge
        ListMark k  = l->ruler[i];
        f64      at = (f64)k.row*(f64)p->rowh / (f64)(most+vh);
        f32      ry = p->at.y + (f32)(at*(f64)(p->vh - 3*p->px));
        p->dl->AddRectFilled(v2(p->x1 + p->bar*0.30f, ry),
                             v2(p->x1 + p->bar*0.70f, ry + 3*p->px), k.color);
    }
    if (hbar) {
        ImRect hr(v2(p->at.x + p->gut, p->at.y + p->vh), v2(p->x1, p->at.y + p->vh + p->bar));
        ImS64  x  = l->x;
        ImS64  vw = (ImS64)p->vw;
        if (ImGui::ScrollbarEx(hr, ImGui::GetID("##x"), ImGuiAxis_X, &x, vw, vw+side)) {
            l->x = x;
        }
    }
}

// Draw it over what is left of the window, with the mono font pushed. Scale
// is the display's.
static void drawlisting(Palette *pal, Arena scratch, Listing *l, f32 scale)
{
    l->moved    = 0;
    l->scrolled = 0;
    l->toggle   = 0;
    l->menu     = 0;
    l->hover    = 0;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal->codebg);
    ImGui::BeginChild("##rows", v2(0, 0), 0, ImGuiWindowFlags_NoScrollbar |
                      ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove |
                      ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    ImVec2  whole = ImGui::GetWindowSize();
    ListPen p     = {};
    p.pal   = pal;
    p.tabs  = l->tabs;
    p.dl    = ImGui::GetWindowDrawList();
    p.font  = ImGui::GetFont();
    p.size  = ImGui::GetFontSize();
    p.adv   = ImGui::GetFontBaked()->GetCharAdvance('0');
    p.rowh  = (f32)(i32)(p.size*1.12f + 0.5f);
    p.texty = (f32)(i32)((p.rowh - p.size)/2);
    p.px    = scale<1 ? 1 : scale;
    p.at    = ImGui::GetWindowPos();
    p.bar   = ImGui::GetStyle().ScrollbarSize;
    p.strip = l->labelw<0 ? 0 : (f32)(i32)(1.15f*p.rowh);
    p.gut   = p.strip + (f32)(l->labelw+1)*p.adv;
    p.x1    = p.at.x + whole.x - p.bar;
    f32 pad = (f32)(i32)(0.75f*p.adv);  // before the text
    p.vw    = whole.x - p.bar - p.gut - pad;
    b32 hbar = (f32)(l->widest+1)*p.adv > p.vw;
    p.vh    = whole.y - (hbar ? p.bar : 0);
    if (p.vw<p.adv || p.vh<p.rowh || l->nrows<=0) {
        l->top = l->end = 0;
        ImGui::EndChild();
        return;
    }
    // Another font size or display: the cursor's row stays where it is
    // in the view, or the top row if the cursor is not in view
    if (l->rowh && l->rowh!=(i32)p.rowh) {
        i64 keep = l->cur>=l->top && l->cur<l->end ? l->cur : l->y/l->rowh;
        l->y = keep*(i64)p.rowh - (keep*l->rowh - l->y);
        l->x = l->x*(i64)p.adv/l->cellw;
    }
    l->rowh  = (i32)p.rowh;
    l->cellw = (i32)p.adv;
    i64 rowh = (i64)p.rowh;
    i64 vh   = (i64)p.vh;
    i64 most = l->nrows*rowh - (p.gut>0 ? rowh : vh);  // the last row may go to the top
    most     = most>0 ? most : 0;
    i64 side = (i64)((f32)(l->widest+4)*p.adv - p.vw);
    p.x0     = p.at.x + p.gut + pad - (f32)l->x;

    ImGui::InvisibleButton("##text", v2(whole.x - p.bar, p.vh),
                           ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
    b32 over = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    b32 held = ImGui::IsItemActive();
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
    // The pane that it's in may have the focus instead, as it was given that
    // by its tab, or by another view
    l->focused = ImGui::IsWindowFocused() || (!GImGui->ActiveId && GImGui->NavWindow &&
                 GImGui->NavWindow==ImGui::GetCurrentWindow()->RootWindow);
    if (l->how == REVEAL_LAST) {
        listshow(l, &p, scratch);  // before what the user does, or that were in vain
    }
    i64 was = l->y;
    listmouse(l, &p, scratch, over);
    l->dragging = l->dragging && held;
    if (l->focused && !l->moved) {
        listkeys(l, scratch, (i32)(p.vh/p.rowh) - 1, rowh);
        if (l->moved) {
            // Keep the cursor in view, moving no more than it takes
            i64 y = l->cur*rowh;
            l->y = y<l->y ? y : y+2*rowh>l->y+vh ? y+2*rowh-vh : l->y;
            listside(l, &p, scratch);
        }
    }
    l->scrolled = l->y != was;
    listshow(l, &p, scratch);
    l->y = l->y>most ? most : l->y;
    l->y = l->y<0    ? 0    : l->y;
    l->x = l->x>side ? side : l->x;
    l->x = l->x<0    ? 0    : l->x;
    p.x0    = p.at.x + p.gut + pad - (f32)l->x;
    p.cell0 = (i32)((f32)l->x/p.adv);
    p.cell1 = p.cell0 + (i32)(p.vw/p.adv) + 2;

    // First the text, clipped to its part, then the gutter
    ImVec2 foot = v2(p.at.x + p.gut, p.at.y + p.vh);
    p.dl->AddRectFilled(p.at, foot, pal->gutter);
    for (i32 pass = 0; pass < (p.gut>0 ? 2 : 1); pass++) {
        p.dl->PushClipRect(pass ? p.at : v2(foot.x, p.at.y), pass ? foot : v2(p.x1, foot.y), 1);
        f32 y = p.at.y - (f32)(l->y % rowh);
        for (i64 i = l->y/rowh; i<l->nrows && y<foot.y; i++, y += p.rowh) {
            Arena   a = scratch;
            ListRow r = l->row(l->ctx, &a, i);
            if (pass) {
                listgutter(l, &p, r, i, y);
            } else {
                listrow(l, &p, r, i, y);
            }
        }
        p.dl->PopClipRect();
    }
    was = l->y;
    listbars(l, &p, most, side, hbar);
    l->scrolled |= l->y != was;
    l->top       = (l->y + rowh - 1) / rowh;
    l->end       = (l->y + vh) / rowh;
    l->end       = l->end<l->nrows ? l->end : l->nrows;
    ImGui::EndChild();
}
