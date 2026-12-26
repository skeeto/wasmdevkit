// gui.cpp: what the window keeps, and how its views follow the program
//
// There are two views of code, a source and the disassembly, each a listing
// with a cursor of its own. Where the user moves one, the other shows the
// same place, marked, and keeps its cursor. A stop moves both.
//
// This is free and unencumbered software released into the public domain.

enum : i32 { UI_SIZE = 15, MONO_SIZE = 17 };    // at 96 DPI

enum : i32 { FONT_UI = 1, FONT_MONO, FONT_ICONS };  // as wasm-debug.rc has them

#define ICON_CLOSE     "\xee\xa9\xb6"  // U+EA76
#define ICON_CONTINUE  "\xee\xab\x8f"  // U+EACF, debug-continue
#define ICON_PAUSE     "\xee\xab\x91"  // U+EAD1, debug-pause
#define ICON_RESTART   "\xee\xab\x92"  // U+EAD2, debug-restart
#define ICON_STEPINTO  "\xee\xab\x94"  // U+EAD4, debug-step-into
#define ICON_STEPOUT   "\xee\xab\x95"  // U+EAD5, debug-step-out
#define ICON_STEPOVER  "\xee\xab\x96"  // U+EAD6, debug-step-over
#define ICON_STOP      "\xee\xab\x97"  // U+EAD7, debug-stop
#define ICON_UP        "\xee\xaa\xa1"  // U+EAA1, arrow-up
#define ICON_DOWN      "\xee\xaa\x9a"  // U+EA9A, arrow-down

enum : i32 {
    LEAD_STOP,  // both cursors are where the program stopped
    LEAD_SRC,   // the disassembly follows the source's
    LEAD_DIS,   // the source follows the disassembly's
};

enum : i32 { THEME_SYSTEM, THEME_DARK, THEME_LIGHT, THEME_COUNT };

enum : i32 {    // a popup to open, at the next frame
    POP_NONE,
    POP_FILES,
    POP_GOTO,
    POP_KEYS,
    POP_ABOUT,
};

struct Gui;

struct View {       // of a source, by its path, for as long as this runs
    Gui    *g;
    Str     path;   // as the debug info has it
    i32     file;   // in this build's LineInfo.files, or -1
    Listing list;
    b32     open;
    b32     front;  // to be brought to the front
    b32     docked; // it was put among the sources
};

struct Hover {      // the value of the name under the mouse
    i64           seen;   // the last stop, and whether it moved since: else
    b32           moved;  //   it only rests there
    i64           stop;
    iz            frame;
    Str           path;
    Slice<DwRow>  rows;
    Arena         mem;
};

struct Gui {
    Os            *os;
    Session       *s;
    Arena          perm;
    Arena          frame;      // scratch
    Sched          sched;
    UiTimers       timers;
    i32            layoutstreak;
    b32            opened;     // the window has its context: frames may be drawn
    b32            quit;

    Palette       *pal;
    ImFont        *ui;
    ImFont        *mono;
    f32            scale;
    f32            zoom;
    i32            theme;      // THEME_*
    b32            sysdark;
    WinGeom        geom;
    i64            savedue;    // when to save all that, or 0
    b32            relayout;   // the panes are to be where they were at first

    // Views
    i64            loads;      // Session.loads and .shows, as these know them
    i64            shows;
    Slice<View *>  views;      // in the order that they were opened first
    Listing        dis;
    Listing        con;
    i64            conlines;   // rows of the console that this knows
    i64            condropped;
    b32            constick;   // it's at its end, and stays there
    i32            lead;
    b32            follow;
    b32            byinstr;    // steps go by instruction
    i32            view;       // LEAD_SRC or LEAD_DIS: the view that had the focus last
    View          *front;      // the source that did
    i32            linkfile;   // what the other view's cursor is on
    i32            linkline;
    Region        *linkmem;
    Slice<CodeRange> links;
    Hover          hover;
    iz             breaksel;   // the row in the Breakpoints pane, or -1

    // Text that is edited
    i32            finding;    // in which view, or 0
    b32            findfocus;
    b32            cmdfocus;
    b32            inputfocus;
    i32            popup;      // POP_*
    void          *cmdshown;   // Session.cmd.text, as the field has it
    char           command[1<<15];
    char           find[256];
    char           input[1<<12];
    char           wanted[256];    // a popup's
    char           answers[8][64]; // of the import that it's stopped at
    i64            answersof;      // that stop
    bool           always;
    char const  *(*clipboard)(ImGuiContext *);  // ImGui's own for that
    Str            pasted;     // lines, for standard input
    b32            infocus;    // that field has the keyboard
    Region        *pastemem;
    Region        *dropmem;
    Region        *hovermem;
};

static void text(Str s)
{
    ImGui::TextUnformatted(s.cdata, s.cdata+s.len);
}

static void textcol(u32 color, Str s)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    text(s);
    ImGui::PopStyleColor();
}

static char *cstr(Arena *a, Str s)
{
    char *r = alloc<char>(a, s.len+1);
    copybytes(r, s.data, s.len);
    return r;
}

static Str strof(char const *s)
{
    return {(u8 *)s, (iz)__builtin_strlen(s)};
}

static void setfield(char *field, iz cap, Str s)  // that isn't being edited
{
    s = utf8head(s, cap-1);
    copybytes(field, s.data, s.len);
    field[s.len] = 0;
}

static Str decimal(Arena *a, i64 v)
{
    Buf b(a, 24);
    print(&b, v);
    return finish(&b);
}

static f32 u(Gui *g, f32 v)  // a length at 96 DPI and no zoom, in pixels
{
    return (f32)(i32)(v*g->scale*g->zoom + 0.5f);
}

static void savesoon(Gui *g)  // the window's settings
{
    g->savedue = g->savedue ? g->savedue : os_ticks(g->os) + 1000000;
}


// Style

static ImVec4 vec(u32 c, f32 alpha = 1)
{
    ImVec4 r = ImGui::ColorConvertU32ToFloat4(c);
    r.w *= alpha;
    return r;
}

static void applytheme(Gui *g)
{
    b32      dark = g->theme==THEME_SYSTEM ? g->sysdark : g->theme==THEME_DARK;
    Palette *p    = g->pal = dark ? &themedark : &themelight;
    ImGuiStyle st = {};
    if (p->dark) {
        ImGui::StyleColorsDark(&st);
    } else {
        ImGui::StyleColorsLight(&st);
    }
    st.WindowPadding     = v2(8, 6);
    st.FramePadding      = v2(7, 3);
    st.CellPadding       = v2(6, 2);
    st.ItemSpacing       = v2(8, 5);
    st.ItemInnerSpacing  = v2(6, 4);
    st.IndentSpacing     = 16;
    st.ScrollbarSize     = 13;
    st.ScrollbarRounding = 3;
    st.FrameRounding     = 3;
    st.PopupRounding     = 4;
    st.TabRounding       = 3;
    st.WindowBorderSize  = 0;
    st.PopupBorderSize   = 1;
    st.TabBarOverlineSize = 2;
    st.DockingSeparatorSize = 3;
    st.WindowMenuButtonPosition = ImGuiDir_None;
    st.DockingNodeHasCloseButton = 0;
    ImVec4 *c = st.Colors;
    ImVec4  none = {};
    c[ImGuiCol_Text]                 = vec(p->text);
    c[ImGuiCol_TextDisabled]         = vec(p->dim);
    c[ImGuiCol_WindowBg]             = vec(p->panel);
    c[ImGuiCol_PopupBg]              = vec(p->menubar);
    c[ImGuiCol_Border]               = vec(p->border);
    c[ImGuiCol_Separator]            = vec(p->border);
    c[ImGuiCol_SeparatorHovered]     = vec(p->accent, 0.75f);
    c[ImGuiCol_SeparatorActive]      = vec(p->accent);
    c[ImGuiCol_FrameBg]              = vec(p->frame);
    c[ImGuiCol_FrameBgHovered]       = vec(p->framehover);
    c[ImGuiCol_FrameBgActive]        = vec(p->frameactive);
    c[ImGuiCol_TitleBg]              = vec(p->tabbar);
    c[ImGuiCol_TitleBgActive]        = vec(p->tabbar);
    c[ImGuiCol_MenuBarBg]            = vec(p->menubar);
    c[ImGuiCol_ScrollbarBg]          = vec(p->scroll);
    c[ImGuiCol_ScrollbarGrab]        = vec(p->grab);
    c[ImGuiCol_ScrollbarGrabHovered] = vec(p->grabhover);
    c[ImGuiCol_ScrollbarGrabActive]  = vec(p->grabpress);
    c[ImGuiCol_CheckMark]            = vec(p->accent);
    c[ImGuiCol_Button]               = none;
    c[ImGuiCol_ButtonHovered]        = vec(p->btnhover);
    c[ImGuiCol_ButtonActive]         = vec(p->btnpress);
    c[ImGuiCol_Header]               = vec(p->selrow);
    c[ImGuiCol_HeaderHovered]        = vec(p->rowhover);
    c[ImGuiCol_HeaderActive]         = vec(p->rowpress);
    c[ImGuiCol_Tab]                  = vec(p->tab);
    c[ImGuiCol_TabHovered]           = vec(p->rowhover);
    c[ImGuiCol_TabSelected]          = vec(p->tabsel);
    c[ImGuiCol_TabSelectedOverline]  = vec(p->accent);
    c[ImGuiCol_TabDimmed]            = vec(p->tab);
    c[ImGuiCol_TabDimmedSelected]    = vec(p->tabsel);
    c[ImGuiCol_TabDimmedSelectedOverline] = vec(p->dim, 0.5f);
    c[ImGuiCol_DockingPreview]       = vec(p->accent, 0.5f);
    c[ImGuiCol_DockingEmptyBg]       = vec(p->clear);
    c[ImGuiCol_TextSelectedBg]       = vec(p->sel);
    c[ImGuiCol_NavCursor]            = vec(p->accent);
    c[ImGuiCol_TableHeaderBg]        = vec(p->panel);
    c[ImGuiCol_TableBorderLight]     = vec(p->border, 0.7f);
    c[ImGuiCol_TableBorderStrong]    = vec(p->border);
    c[ImGuiCol_TableRowBgAlt]        = vec(p->text, 0.02f);
    c[ImGuiCol_TreeLines]            = vec(p->border);

    f32 scale = g->scale>0 ? g->scale : 1;
    st.ScaleAllSizes(scale);
    st.FontSizeBase  = UI_SIZE;
    st.FontScaleMain = g->zoom;
    st.FontScaleDpi  = scale;
    ImGui::GetStyle() = st;
    os_guitheme(g->os, dark);
    schedforce(&g->sched);
}

static void loadfonts(Gui *g)
{
    static ImWchar const icons[] = {0xea60, 0xf102, 0};
    ImFontAtlas *atlas  = ImGui::GetIO().Fonts;
    Str          ui     = os_font(g->os, FONT_UI);
    Str          mono   = os_font(g->os, FONT_MONO);
    Str          symbol = os_font(g->os, FONT_ICONS);
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = 0;
    g->ui = atlas->AddFontFromMemoryTTF(ui.data, (i32)ui.len, UI_SIZE, &cfg);
    ImFontConfig ic = cfg;
    ic.MergeMode   = 1;
    ic.GlyphRanges = icons;
    ic.GlyphOffset = v2(0, 2);
    atlas->AddFontFromMemoryTTF(symbol.data, (i32)symbol.len, 14, &ic);
    ImFontConfig mc = cfg;
    mc.PixelSnapH  = 1;  // whole pixels a cell
    g->mono = atlas->AddFontFromMemoryTTF(mono.data, (i32)mono.len, MONO_SIZE, &mc);
}

static void pushmono(Gui *g)
{
    ImGui::PushFont(g->mono, MONO_SIZE);
}


// Views

static Module *module(Gui *g)
{
    return g->s->mod;
}

static Source *sourceof(Gui *g, i32 file)
{
    return modulesource(g->os, module(g), g->frame, file);
}

static ListRow srcrow(void *view, Arena *a, i64 i);
static ListRow disrow(void *gui, Arena *a, i64 i);
static ListRow conrow(void *gui, Arena *a, i64 i);

static View *viewof(Gui *g, i32 file)  // it's made if there's none yet
{
    Str path = module(g)->dbg.src.files[file].path;
    for (iz i = 0; i < g->views.len; i++) {
        if (g->views[i]->file == file) {
            return g->views[i];
        }
    }
    View *v = alloc<View>(&g->perm);
    v->g        = g;
    v->path     = clone(&g->perm, path);
    v->file     = file;
    v->list.row = srcrow;
    v->list.ctx = v;
    g->views = push(&g->perm, g->views, v);
    return v;
}

// Show a source, or say that it isn't there. Returns null for that.
static View *opensource(Gui *g, i32 file, b32 front, b32 say = 0)
{
    if (file<0 || !module(g)) {
        return 0;
    } else if (!sourceof(g, file)->text.data) {
        if (say) {
            Arena a = g->frame;
            sessiontell(g->s, concat(&a, "This source isn't here: ",
                                     module(g)->dbg.src.files[file].path));
        }
        return 0;
    }
    View *v = viewof(g, file);
    v->open   = 1;
    v->front |= front;
    return v;
}

static void setlinks(Gui *g, i32 file, i32 line)
{
    Arena a = newarena(g->linkmem);
    g->linkfile = file;
    g->linkline = line;
    g->links    = file<0 ? Slice<CodeRange>{} : coderanges(module(g), &a, file, line);
}

// The source's cursor moved: the disassembly shows the line's code, the
// nearest to its own cursor, which stays.
static void leadsource(Gui *g, i32 file, i32 line)
{
    Module *m = module(g);
    g->lead = LEAD_SRC;
    setlinks(g, file, line);
    if (!g->follow || !g->links.len) {
        return;
    }
    i64 at   = g->dis.cur<m->rows.len ? m->rows[g->dis.cur].at : 0;
    iz  best = 0;
    for (iz i = 0; i < g->links.len; i++) {
        i64 row = coderow(m, g->links[i].lo);
        if (row>=g->dis.top && row<g->dis.end) {
            return;  // some of it shows already
        }
        i64 d = (i64)g->links[i].lo - at;
        i64 e = (i64)g->links[best].lo - at;
        best = d*d<e*e ? i : best;
    }
    listreveal(&g->dis, coderow(m, g->links[best].lo), REVEAL_EDGE);
}

// The disassembly's cursor moved: the source shows its line.
static void leaddis(Gui *g, u32 at)
{
    LineRow *r = codeline(module(g), at);
    g->lead = LEAD_DIS;
    setlinks(g, r ? r->file : -1, r ? r->line : 0);
    if (g->follow && r) {
        b32   shows = g->front && g->front->file==r->file;
        View *v     = opensource(g, r->file, !shows);
        if (v) {
            listreveal(&v->list, r->line-1, REVEAL_EDGE);
        }
    }
}

static void gotosource(Gui *g, i32 file, i32 line)  // with the cursor
{
    View *v = opensource(g, file, 1, 1);
    if (v && line>0) {
        listgoto(&v->list, line-1, 0);
        listreveal(&v->list, line-1, REVEAL_EDGE);
    }
}

static void gotocode(Gui *g, i64 at)
{
    i64 row = coderow(module(g), at);
    listgoto(&g->dis, row, 0);
    listreveal(&g->dis, row, REVEAL_EDGE);
}

// Both cursors go to the frame that is looked at.
static void showstop(Gui *g)
{
    DbgFrame *f = sessionlooks(g->s);
    if (!f) {
        return;
    }
    i64 at = module(g)->dbg.frames[f->frame].frame.offset;
    g->lead = LEAD_STOP;
    setlinks(g, f->file, f->line);
    if (at > 0) {
        gotocode(g, at);
    }
    View *v = opensource(g, f->file, 1);
    if (v && f->line>0) {
        listgoto(&v->list, f->line-1, 0);
        listreveal(&v->list, f->line-1, REVEAL_EDGE);
    }
}

// Another build, or another module: the views of sources that it has stay as
// they are, and the first of a new one is of its main.
static void showmodule(Gui *g)
{
    Module *m   = module(g);
    b32    some = 0;
    for (iz i = 0; i < g->views.len; i++) {
        View *v = g->views[i];
        v->file = -1;
        for (iz k = 0; m && k<m->dbg.src.files.len && v->file<0; k++) {
            v->file = m->dbg.src.files[k].path==v->path ? (i32)k : -1;
        }
        v->open &= v->file>=0 && sourceof(g, v->file)->text.data;
        some    |= v->open;
    }
    g->front = g->front && g->front->open ? g->front : 0;
    g->hover = {};
    setlinks(g, -1, 0);
    if (!m) {
        return;
    }
    if (m->rows.len <= g->dis.cur) {
        listgoto(&g->dis, 0, 0);
        g->dis.y = 0;
    }
    DbgPlace *p = some ? 0 : sessionfront(g->s);
    if (p && opensource(g, p->file, 1)) {
        gotosource(g, p->file, p->line);
    }
    if (p) {
        gotocode(g, p->at);
    }
}

// Take notice of what the session did since.
static void catchup(Gui *g)
{
    Session *s = g->s;
    if (g->loads != s->loads) {
        g->loads = s->loads;
        showmodule(g);
        savesoon(g);  // the recent ones
    }
    if (g->shows != s->shows) {
        g->shows = s->shows;
        showstop(g);
    }
    if (g->cmdshown != s->cmd.text.data) {
        g->cmdshown = s->cmd.text.data;
        setfield(g->command, countof(g->command), s->cmd.text);
    }
}


// What the user asks for, by a key, a menu or a button

static void commit(Gui *g)  // the command's field, as it's edited yet
{
    Str is = strof(g->command);
    if (is != g->s->cmd.text) {
        sessioncommand(g->s, is);
        g->cmdshown = g->s->cmd.text.data;
    }
}

static void dogo(Gui *g, i32 how)
{
    commit(g);
    if (g->byinstr && how>=GO_OVER && how<=GO_OUT) {
        how += GO_OVER1 - GO_OVER;
    }
    sessiongo(g->s, how);
}

static void dorestart(Gui *g)
{
    commit(g);
    sessionrestart(g->s);
}

static void doopen(Gui *g)
{
    Arena a    = g->frame;
    Str   path = os_guiopenfile(g->os, &a);
    if (path.len) {
        sessionchoose(g->s, path);
    }
}

struct Spot {  // the cursor of the view that had the focus last
    i32 file;  // or -1
    i32 line;
    i64 at;    // or 0
};

static Spot cursor(Gui *g)
{
    Spot    r = {-1, 0, 0};
    Module *m = module(g);
    if (!m) {
        return r;
    } else if (g->view==LEAD_DIS && g->dis.cur<m->rows.len) {
        CodeRow *row = &m->rows[g->dis.cur];
        r.at = row->kind==CODE_INSN ? (i64)row->at : 0;
    } else if (g->view==LEAD_SRC && g->front && g->front->file>=0) {
        r.file = g->front->file;
        r.line = (i32)g->front->list.cur + 1;
    }
    return r;
}

static void dotoggle(Gui *g)
{
    Spot at = cursor(g);
    if (at.at) {
        breaktoggleat(g->s, at.at);
    } else if (at.file >= 0) {
        breaktoggle(g->s, at.file, at.line);
    }
}

static Break *cursorbreak(Gui *g)
{
    Spot at = cursor(g);
    return at.at || at.file>=0 ? breakat(g->s, at.file, at.line, at.at) : 0;
}

static void dorunto(Gui *g)
{
    Spot at = cursor(g);
    if (at.at || at.file>=0) {
        commit(g);
        sessiongoto(g->s, at.file, at.line, at.at);
    }
}

static void doswitch(Gui *g)  // to the other view, at the same place
{
    Module *m  = module(g);
    Spot    at = cursor(g);
    if (at.at) {
        LineRow *r = codeline(m, (u32)at.at);
        if (r) {
            gotosource(g, r->file, r->line);
            g->view = LEAD_SRC;
        }
    } else if (at.file >= 0) {
        Arena a = g->frame;
        Slice<CodeRange> r = coderanges(m, &a, at.file, at.line);
        if (r.len) {
            gotocode(g, r[0].lo);
            g->view = LEAD_DIS;
            ImGui::SetWindowFocus("Disassembly");
        }
    }
}

static void dozoom(Gui *g, f32 zoom)
{
    zoom = zoom<0.5f ? 0.5f : zoom>3 ? 3 : (f32)(i32)(zoom*10 + 0.5f)/10;
    if (zoom != g->zoom) {
        g->zoom = zoom;
        ImGui::GetStyle().FontScaleMain = zoom;
        savesoon(g);
    }
}

static void dotheme(Gui *g, i32 theme)
{
    g->theme = theme;
    applytheme(g);
    savesoon(g);
}


// Rows of the listings

// Why a stop is at a place: MARK_STOP where the program is, MARK_CALLER for
// a caller that is looked at.
static u32 stopmarks(Gui *g, i32 file, i32 line, i64 at)
{
    Stop *s = &g->s->stop;
    u32   r = 0;
    for (i32 k = 0; k < 2 && s->halt && s->frames.len; k++) {
        DbgFrame *f  = &s->frames[k ? s->frame : 0];
        i64       is = module(g)->dbg.frames[f->frame].frame.offset;
        if (at ? is==at : f->file==file && f->line==line) {
            r |= !k || !s->frame ? (u32)MARK_STOP : (u32)MARK_CALLER;
        }
    }
    return r;
}

static u32 breakmarks(Gui *g, i32 file, i32 line, i64 at)
{
    Break *b = breakat(g->s, file, line, at);
    return !b ? 0 : MARK_BREAK | (b->off ? (u32)MARK_OFF : 0) |
                    (b->stop || b->at ? 0 : (u32)MARK_LOST);
}

// A line of source, from 1, and its tokens.
static ListRow sourcerow(Arena *a, Source *s, i32 line)
{
    ListRow r = {};
    r.text = sourceline(s, line);
    if (!r.text.len) {
        return r;
    }
    i32 beg = s->start[line-1];
    i32 end = beg + (i32)r.text.len;
    for (iz k = s->tok0[line-1]; k<s->toks.len && s->toks[k].beg<end; k++) {
        HlTok t = s->toks[k];
        t.beg  = (t.beg>beg ? t.beg : beg) - beg;
        t.end  = (t.end<end ? t.end : end) - beg;
        r.toks = push(a, r.toks, t);
    }
    return r;
}

static ListRow srcrow(void *view, Arena *a, i64 i)
{
    Gui     *g    = ((View *)view)->g;
    i32      file = ((View *)view)->file;
    i32      line = (i32)i + 1;
    Source  *s    = sourceof(g, file);
    ListRow  r    = sourcerow(a, s, line);
    r.label  = decimal(a, line);
    r.marks |= s->code[line] ? (u32)MARK_CODE : 0;
    r.marks |= stopmarks(g, file, line, 0);
    r.marks |= g->lead!=LEAD_SRC && file==g->linkfile && line==g->linkline ? (u32)MARK_LINK : 0;
    r.marks |= breakmarks(g, file, line, 0);
    return r;
}

static ListRow disrow(void *gui, Arena *a, i64 i)
{
    Gui     *g = (Gui *)gui;
    Module  *m = module(g);
    CodeRow *c = &m->rows[i];
    ListRow  r = {};
    if (c->kind == CODE_QUOTE) {
        LineRow *l = &m->dbg.src.rows[c->ref];
        Source  *s = sourceof(g, l->file);
        r = sourcerow(a, s, l->line);
        if (!r.text.data) {
            r.text = basename(m->dbg.src.files[l->file].path);
            r.toks = push(a, r.toks, HlTok{0, (i32)r.text.len, HL_PLAIN});
        }
        r.kind  = ROW_NOTE;
        r.label = decimal(a, l->line);
        return r;
    }
    r.text = fromswashm(guestline(m->guest, c->ref));
    if (c->kind == CODE_OTHER) {
        r.toks = hlinstr(a, r.text);
        return r;
    } else if (c->kind == CODE_FUNC) {
        r.kind = ROW_HEAD;
        r.toks = hlinstr(a, r.text);
        return r;
    } else {
        r.toks   = hlinstr(a, r.text);
        r.marks |= MARK_CODE;
        r.marks |= stopmarks(g, -1, 0, c->at);
        r.marks |= g->lead!=LEAD_DIS && incode(g->links, c->at) ? (u32)MARK_LINK : 0;
        r.marks |= breakmarks(g, -1, 0, c->at);
    }
    Buf b(a, 16);
    printhex(&b, c->at, 6);
    r.label = finish(&b);
    return r;
}

static ListRow conrow(void *gui, Arena *a, i64 i)
{
    static i32 const colors[] = {HL_INPUT, HL_PLAIN, HL_ERROR};
    Console *c = &((Gui *)gui)->s->con;
    ConLine  l = c->lines[i];
    ListRow  r = {};
    r.text = conline(c, i);
    for (iz k = conrun(c, l.beg); k<c->runs.len && c->runs[k].beg<l.end; k++) {
        iz    beg = c->runs[k].beg>l.beg ? c->runs[k].beg : l.beg;
        iz    end = k+1<c->runs.len && c->runs[k+1].beg<l.end ? c->runs[k+1].beg : l.end;
        HlTok t   = {(i32)(beg-l.beg), (i32)(end-l.beg), colors[c->runs[k].stream]};
        r.toks = t.end>t.beg ? push(a, r.toks, t) : r.toks;
    }
    return r;
}
