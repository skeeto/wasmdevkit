// listing.cpp: a view of rows of text in fixed cells
//
// It has a gutter of marks and labels, a cursor, a selection, and marks
// along its scroll bar. The sources, the disassembly and the console are
// each one.
//
// Rows come from the caller one at a time, as they are drawn, by a
// function, so that a listing may have millions, formatted only where
// it shows. It keeps its own scroll position, in whole pixels as i64,
// and not ImGui's f32, which has no odd pixels past 16M (row 616,000 at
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
    REVEAL_CENTER,  // in the middle, always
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
    Slice<ListMark> ruler;      // drawn along the scroll bar
    Str             find;       // marked where it shows, in any case
    // Kept
    i32             rowh;       // of the last frame, in pixels
    i32             cellw;
    i64             y;          // the scroll position, in pixels
    i64             x;
    i64             cur;        // the cursor: a row, and a byte of its text
    i32             off;
    i64             anchor;     // the selection's other end
    i32             anchoroff;
    i32             widest;     // cells, grown as rows are drawn
    f32             wheel;      // the part of a pixel not scrolled yet
    b32             dragging;
    i64             reveal;     // 1 + the row to bring into view, else 0
    i32             how;
    // Out
    b32             focused;    // it has the keyboard
    b32             moved;      // the user moved the cursor
    i64             toggle;     // 1 + the row whose gutter was clicked, else 0
    b32             menu;       // its menu was asked for, of the cursor's row
    i64             hover;      // 1 + the row under the mouse, else 0
    i32             hoveroff;   // the byte of its text there, else -1
    i64             top;        // the rows wholly in view: [top, end)
    i64             end;
    i32             drawn;      // rows and
    i32             glyphs;     // characters drawn, for the benchmark
};

enum : i32 { TABW = 4 };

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

static i32 cellnext(Str s, iz *i, i32 cell)  // the cell after the character at *i
{
    if (s.data[*i] == '\t') {
        ++*i;
        return cell + TABW - cell%TABW;
    }
    return cell + cpcells(utf8decode(s, i));
}

static i32 celloff(Str s, i32 off)  // a byte's cell
{
    i32 cell = 0;
    for (iz i = 0; i < off && i < s.len;) {
        cell = cellnext(s, &i, cell);
    }
    return cell;
}

static i32 offcell(Str s, f32 cell)  // the byte at a cell, to its nearest edge
{
    i32 at = 0;
    for (iz i = 0; i < s.len;) {
        iz  was  = i;
        i32 next = cellnext(s, &i, at);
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
    l->cur = l->anchor    = row;
    l->off = l->anchoroff = off;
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

// The word around a byte of a row: a name, or a run of anything else.
static void listword(Str s, i32 *beg, i32 *end)
{
    i32 i = *beg<s.len ? *beg : (i32)s.len-1;
    if (i < 0) {
        return;
    }
    b32 name = hlidchar(s.data[i]);
    *beg = i;
    *end = i + 1;
    for (; *beg>0     && hlidchar(s.data[*beg-1])==name && name; --*beg) {}
    for (; *end<s.len && hlidchar(s.data[*end])==name   && name; ++*end) {}
}

// The next row, from one, wrapping, that has text in any case, else -1.
static i64 listfind(Listing *l, Arena scratch, Str pat, i64 from, i32 dir)
{
    for (i64 n = 0; pat.len && n < l->nrows; n++) {
        i64   i = from + dir*(n+1);
        i = (i%l->nrows + l->nrows) % l->nrows;
        Arena a = scratch;
        Str   s = l->row(l->ctx, &a, i).text;
        for (iz k = 0; k+pat.len <= s.len; k++) {
            if (lowercase(s.data[k])==lowercase(pat.data[0]) &&
                    equalfold(takehead(cuthead(s, k), pat.len), pat)) {
                return i;
            }
        }
    }
    return -1;
}

struct ListPen {
    ImDrawList *dl;
    ImFont     *font;
    f32         size;
    f32         adv;
    i32         cell0;  // the cells in view: [cell0, cell1)
    i32         cell1;
    i32         glyphs;
};

// Draw text[beg..end) of a row whose first cell is at x, only what shows.
static void listtext(ListPen *p, f32 x, f32 y, u32 color, Str s, i32 beg, i32 end, b32 plain)
{
    if (plain) {
        beg = beg>p->cell0 ? beg : p->cell0;
        end = end<p->cell1 ? end : p->cell1;
        if (beg < end) {
            p->dl->AddText(p->font, p->size, v2(x + (f32)beg*p->adv, y), color,
                           s.cdata+beg, s.cdata+end);
            p->glyphs += end - beg;
        }
        return;
    }
    i32 cell = celloff(s, beg);
    for (iz i = beg; i<end && cell<p->cell1;) {
        iz  was  = i;
        i32 next = cellnext(s, &i, cell);
        if (next>p->cell0 && s.data[was]>' ') {
            p->dl->AddText(p->font, p->size, v2(x + (f32)cell*p->adv, y), color,
                           s.cdata+was, s.cdata+i);
            p->glyphs++;
        }
        cell = next;
    }
}

// What the gutter's first column shows of a row, centered at x and y: a
// breakpoint's dot, a ring if it is off or there is no code, faint where
// a click would set one, and over it an arrow where execution stopped,
// or where a caller of that is.
static void listmarks(Palette *pal, ImDrawList *dl, f32 x, f32 y, f32 h, f32 px, u32 marks, b32 faint)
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

// The keyboard's: moves the cursor, a page with the view.
static void listkeys(Listing *l, Arena scratch, i32 page, i64 rowh)
{
    ImGuiIO &io    = ImGui::GetIO();
    b32      shift = io.KeyShift;
    b32      ctrl  = io.KeyCtrl;
    i64      row   = l->cur;
    i32      off   = l->off;
    b32      hit   = 0;
    if (io.KeyAlt) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        l->y += ctrl ? rowh : 0;  // the view alone
        row  += !ctrl, hit = !ctrl;
    } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        l->y -= ctrl ? rowh : 0;
        row  -= !ctrl, hit = !ctrl;
    } else if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) {
        l->y += page*rowh;
        row  += page, hit = 1;
    } else if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) {
        l->y -= page*rowh;
        row  -= page, hit = 1;
    } else if (ImGui::IsKeyPressed(ImGuiKey_Home)) {
        row = ctrl ? 0 : row, off = 0, hit = 1;
    } else if (ImGui::IsKeyPressed(ImGuiKey_End)) {
        row = ctrl ? l->nrows-1 : row, off = 1<<30, hit = 1;
    } else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
        off--, hit = 1;
    } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
        off++, hit = 1;
    }
    if (!hit || !l->nrows) {
        return;
    }
    row = row<0 ? 0 : row>=l->nrows ? l->nrows-1 : row;
    i32 len = (i32)l->row(l->ctx, &scratch, row).text.len;
    l->cur   = row;
    l->off   = off<0 ? 0 : off>len ? len : off;
    l->moved = 1;
    if (!shift) {
        l->anchor    = l->cur;
        l->anchoroff = l->off;
    }
}

// Draw it over what is left of the window, or size if positive. The
// mono font is pushed.
static void drawlisting(Palette *pal, Arena scratch, Listing *l, char const *id, f32 scale)
{
    ImGuiStyle &st = ImGui::GetStyle();
    ImGuiIO    &io = ImGui::GetIO();
    l->moved  = 0;
    l->toggle = 0;
    l->menu   = 0;
    l->hover  = 0;
    l->drawn  = 0;
    l->glyphs = 0;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal->codebg);
    ImGui::BeginChild(id, v2(0, 0), 0, ImGuiWindowFlags_NoScrollbar |
                      ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove |
                      ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    f32    size  = ImGui::GetFontSize();
    ImFont *font = ImGui::GetFont();
    f32    adv   = ImGui::GetFontBaked()->GetCharAdvance('0');
    f32    rowh  = (f32)(i32)(size*1.12f + 0.5f);
    f32    texty = (f32)(i32)((rowh - size)/2);
    f32    px    = scale<1 ? 1 : scale;
    ImVec2 at    = ImGui::GetWindowPos();
    ImVec2 whole = ImGui::GetWindowSize();
    f32    bar   = st.ScrollbarSize;
    b32    bare  = l->labelw < 0;
    f32    strip = bare ? 0 : (f32)(i32)(1.15f*rowh);    // the marks' column
    f32    gut   = strip + (f32)(l->labelw+1)*adv;       // and the labels'
    f32    pad   = (f32)(i32)(0.75f*adv);            // before the text
    f32    vw    = whole.x - bar - gut - pad;
    b32    hbar  = (f32)(l->widest+1)*adv > vw;
    f32    vh    = whole.y - (hbar ? bar : 0);
    if (vw<adv || vh<rowh || l->nrows<=0) {
        l->top = l->end = 0;
        ImGui::EndChild();
        return;
    }
    // Another font size or display: the cursor's row stays where it is
    // in the view, or the top row if the cursor is not in view
    if (l->rowh && l->rowh!=(i32)rowh) {
        i64 keep = l->cur>=l->top && l->cur<l->end ? l->cur : l->y/l->rowh;
        l->y = keep*(i64)rowh - (keep*l->rowh - l->y);
        l->x = l->x*(i64)adv/l->cellw;
    }
    l->rowh  = (i32)rowh;
    l->cellw = (i32)adv;
    i64 total = l->nrows*(i64)rowh;
    i64 most  = total - (bare ? (i64)vh : (i64)rowh);   // the last row may go to the top
    i64 side  = (i64)((f32)(l->widest+4)*adv - vw);
    i32 page  = (i32)(vh/rowh) - 1;

    // Input: the text and the gutter are one item, the scroll bars two
    ImGui::InvisibleButton("##rows", v2(whole.x - bar, vh),
                           ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
    b32 over   = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    b32 active = ImGui::IsItemActive();
    b32 press  = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    b32 rpress = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
    // The window around it may have the focus instead, as it was given that
    // by its tab, or by another view
    l->focused = ImGui::IsWindowFocused() || (!GImGui->ActiveId && GImGui->NavWindow &&
                                              GImGui->NavWindow==ImGui::GetCurrentWindow()->ParentWindow);
    if (over && !io.KeyCtrl) {
        f32 notch = -3*rowh*io.MouseWheel;
        l->x -= (i64)(3*adv*(io.KeyShift ? io.MouseWheel : io.MouseWheelH));
        l->wheel += io.KeyShift ? 0 : notch;
        i64 whole_ = (i64)l->wheel;
        l->y     += whole_;
        l->wheel -= (f32)whole_;
    }
    ImVec2 m   = io.MousePos;
    b32    gutter = m.x < at.x + gut;
    if (over || active) {
        i64 row = (i64)((f64)(m.y - at.y) + (f64)l->y) / (i64)rowh;
        if (active && m.y<at.y) {                    // dragged past the
            l->y -= (i64)(at.y - m.y)/4 + 1;         // edges: scroll
            row   = l->y / (i64)rowh;
        } else if (active && m.y>at.y+vh) {
            l->y += (i64)(m.y - at.y - vh)/4 + 1;
            row   = (l->y + (i64)vh) / (i64)rowh;
        }
        b32 in  = row>=0 && row<l->nrows;
        row = row<0 ? 0 : row>=l->nrows ? l->nrows-1 : row;
        Arena   a = scratch;
        ListRow r = l->row(l->ctx, &a, row);
        f32  cell = (m.x - at.x - gut - pad + (f32)l->x) / adv;
        i32   off = offcell(r.text, cell);
        if (over && in) {
            l->hover    = row + 1;
            l->hoveroff = !gutter && cell>=0 && cell<(f32)celloff(r.text, (i32)r.text.len)
                        ? offcell(r.text, cell-0.5f) : -1;
        }
        if (press && gutter && in) {
            l->toggle = row + 1;
        } else if (press && !gutter) {
            l->dragging = 1;
            l->moved    = 1;
            l->cur      = row;
            l->off      = off;
            if (!io.KeyShift) {
                l->anchor    = row;
                l->anchoroff = off;
            }
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                l->anchoroff = off;
                listword(r.text, &l->anchoroff, &l->off);
                l->dragging = 0;
            }
        } else if (active && l->dragging) {
            l->moved |= l->cur!=row;
            l->cur    = row;
            l->off    = off;
        } else if (rpress) {
            ListRange s = listrange(l);
            if (row<s.row0 || row>s.row1) {
                listgoto(l, row, off);
                l->moved = 1;
            }
            l->menu = 1;
        }
        if (over && !gutter) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
        }
    }
    l->dragging = l->dragging && active;
    if (l->focused) {
        listkeys(l, scratch, page, (i64)rowh);
        if (l->moved && !active && !rpress) {
            // Keep the cursor in view, moving no more than it takes
            i64 y0 = l->cur*(i64)rowh;
            l->y = y0<l->y ? y0 : y0+2*(i64)rowh>l->y+(i64)vh ? y0+2*(i64)rowh-(i64)vh : l->y;
        }
    }

    // A window's first frame may not have its size yet: ask again
    if (l->reveal) {
        i64 row = l->reveal - 1;
        i64 y0  = row*(i64)rowh;
        b32 out = y0<l->y+(i64)rowh || y0+2*(i64)rowh>l->y+(i64)vh;
        if (l->how == REVEAL_CENTER) {
            l->y = y0 - (i64)(vh/2);
        } else if (l->how == REVEAL_LAST) {
            l->y = y0 + (i64)rowh - (i64)vh;
        } else if (out) {
            l->y = y0 - (i64)(vh/3);
        }
        if (!ImGui::IsWindowAppearing()) {
            l->reveal = 0;
        }
    }
    l->y = l->y>most ? most : l->y;
    l->y = l->y<0    ? 0    : l->y;
    l->x = l->x>side ? side : l->x;
    l->x = l->x<0    ? 0    : l->x;

    // Rows
    ImDrawList *dl   = ImGui::GetWindowDrawList();
    f32         x0   = at.x + gut + pad - (f32)l->x;
    f32         x1   = at.x + whole.x - bar;
    i64         row0 = l->y / (i64)rowh;
    f32         y0   = at.y - (f32)(l->y % (i64)rowh);
    ListRange   sel  = listrange(l);
    b32         some = listselecting(l);
    ListPen     pen  = {dl, font, size, adv, (i32)((f32)l->x/adv), 0, 0};
    pen.cell1 = pen.cell0 + (i32)(vw/adv) + 2;
    dl->AddRectFilled(at, v2(at.x + gut, at.y + vh), pal->gutter);
    l->top = (l->y + (i64)rowh - 1) / (i64)rowh;
    l->end = (l->y + (i64)vh) / (i64)rowh;
    for (i32 pass = 0; pass < 2; pass++) {
        // First the text, clipped to its part, then the gutter
        dl->PushClipRect(pass ? at : v2(at.x + gut, at.y), v2(pass ? at.x+gut : x1, at.y + vh), 1);
        f32 y = y0;
        for (i64 i = row0; i<l->nrows && y<at.y+vh; i++, y += rowh) {
            Arena   a = scratch;
            ListRow r = l->row(l->ctx, &a, i);
            if (pass) {
                b32 faint = over && gutter && l->hover==i+1 && r.marks&MARK_CODE;
                if (faint || r.marks&(MARK_BREAK|MARK_STOP|MARK_CALLER)) {
                    listmarks(pal, dl, at.x + strip/2, y + rowh/2, rowh, px, r.marks, faint);
                }
                if (r.marks & MARK_LINK) {
                    dl->AddRectFilled(v2(at.x + gut - 3*px, y), v2(at.x + gut, y + rowh), pal->accent);
                }
                u32 col = r.marks&MARK_STOP ? pal->text :
                          i==l->cur         ? pal->text :
                          r.marks&MARK_CODE ? pal->dim  : fade(pal->dim, 0.5f);
                f32 lx  = at.x + strip + (f32)(l->labelw - (i32)r.label.len)*adv;
                dl->AddText(font, size, v2(lx, y+texty), col, r.label.cdata, r.label.cdata+r.label.len);
                continue;
            }
            l->drawn++;
            b32 plain = plaincells(r.text);
            i32 cells = plain ? (i32)r.text.len : celloff(r.text, (i32)r.text.len);
            l->widest = cells>l->widest ? cells : l->widest;

            // Behind the text, the strongest last
            if (r.marks & MARK_LINK && !(r.marks & MARK_STOP)) {
                dl->AddRectFilled(v2(at.x + gut, y), v2(x1, y+rowh), fade(pal->accent, 0.12f));
            }
            if (r.marks & MARK_BREAK && !(r.marks&(MARK_OFF|MARK_LOST|MARK_STOP))) {
                dl->AddRectFilled(v2(at.x + gut, y), v2(x1, y+rowh), fade(pal->red, 0.16f));
            }
            if (r.marks & (MARK_STOP|MARK_CALLER)) {
                // A faint wash, as the text's contrast falls with it (4.6
                // to 1 at least at this one), and an outline to find it by
                u32 col = r.marks&MARK_STOP ? pal->amber : pal->green;
                dl->AddRectFilled(v2(at.x + gut, y), v2(x1, y+rowh), fade(col, 0.10f));
                dl->AddRect(v2(at.x + gut, y), v2(x1, y+rowh), fade(col, 0.70f), 0, px);
            }
            if (r.kind==ROW_HEAD && i) {
                dl->AddLine(v2(at.x + gut, y), v2(x1, y), pal->border, px);
            }
            if (i==l->cur && !some && !bare) {
                u32 edge = fade(pal->text, l->focused ? 0.28f : 0.12f);
                dl->AddRect(v2(at.x + gut + px, y), v2(x1 - px, y + rowh), edge, 0, px);
            }
            if (some && i>=sel.row0 && i<=sel.row1) {
                i32 c0 = i==sel.row0 ? (plain ? sel.off0 : celloff(r.text, sel.off0)) : 0;
                i32 c1 = i==sel.row1 ? (plain ? sel.off1 : celloff(r.text, sel.off1)) : cells+1;
                dl->AddRectFilled(v2(x0 + (f32)c0*adv, y), v2(x0 + (f32)c1*adv, y+rowh), pal->sel);
            }
            for (iz k = 0; l->find.len && k+l->find.len <= r.text.len; k++) {
                if (equalfold(takehead(cuthead(r.text, k), l->find.len), l->find)) {
                    f32 c0 = (f32)(plain ? (i32)k : celloff(r.text, (i32)k));
                    f32 c1 = c0 + (f32)l->find.len;
                    dl->AddRectFilled(v2(x0 + c0*adv, y), v2(x0 + c1*adv, y+rowh), pal->find);
                    k += l->find.len - 1;
                }
            }

            for (iz k = 0; k < r.toks.len; k++) {
                HlTok t   = r.toks[k];
                u32   col = r.kind==ROW_NOTE ? fade(pal->hl[t.cls], 0.62f) : pal->hl[t.cls];
                listtext(&pen, x0, y+texty, col, r.text, t.beg, t.end, plain);
            }
            if (i==l->cur && l->focused) {
                f32 cx = x0 + (f32)(plain ? l->off : celloff(r.text, l->off))*adv;
                dl->AddRectFilled(v2(cx, y+px), v2(cx + (px<2 ? 2 : px), y+rowh-px), pal->codetext);
            }
        }
        dl->PopClipRect();
    }
    l->glyphs = pen.glyphs;

    // Scroll bars, and the marks along the upright one
    ImRect vr(v2(x1, at.y), v2(x1 + bar, at.y + vh));
    ImS64  vy = l->y;
    if (most>0 && ImGui::ScrollbarEx(vr, ImGui::GetID("##y"), ImGuiAxis_Y, &vy, (ImS64)vh,
                                     (ImS64)(most + (i64)vh))) {
        l->y = vy;
    }
    for (iz i = 0; i < l->ruler.len; i++) {
        ListMark k = l->ruler[i];
        f32 ry = at.y + (f32)((f64)k.row/(f64)l->nrows*(f64)(vh - 3*px));
        dl->AddRectFilled(v2(x1 + bar*0.62f, ry), v2(x1 + bar - px, ry + 3*px), k.color);
    }
    if (hbar) {
        ImRect hr(v2(at.x + gut, at.y + vh), v2(x1, at.y + whole.y));
        ImS64  hx = l->x;
        if (ImGui::ScrollbarEx(hr, ImGui::GetID("##x"), ImGuiAxis_X, &hx, (ImS64)vw, (ImS64)vw + side)) {
            l->x = hx;
        }
    }
    ImGui::EndChild();
}
