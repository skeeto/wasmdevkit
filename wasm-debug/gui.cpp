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

enum : i32 { ZOOM_LEAST = 50, ZOOM_MOST = 300, ZOOM_STEP = 10 };    // percent

enum : i32 {    // a popup to open, at the next frame
    POP_NONE,
    POP_FILES,
    POP_GOTO,
    POP_CALL,
    POP_FUNC,
    POP_KEYS,
    POP_ABOUT,
};

struct View {       // of a source, by its path, for as long as this runs
    Gui    *g;
    i32     n;      // which of Gui.views
    Str     path;   // as the debug info has it
    i32     file;   // in this build's LineInfo.files, or -1
    Listing list;
    b32     open;
    b32     front;  // to be brought to the front,
    b32     focus;  //   and given the keyboard
    b32     docked; // it was put among the sources
};

struct Hover {      // the value of the name under the mouse
    Str           name;   // the last such path, and since when it's that
    i64           since;
    i64           seen;   // the last stop, and whether it moved since: else
    b32           moved;  //   it only rests there
    i64           stop;   // what the rows are of, as VarRows
    iz            frame;
    i64           edits;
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
    ImFont        *mono;
    f32            scale;
    i32            zoom;       // percent
    i32            theme;      // THEME_*
    b32            sysdark;
    char           title[256];
    WinGeom        geom;
    ImVec2         size;       // of the last frame, or as it was saved
    i32            barred;     // frames that a bar has had the keyboard for nothing
    f32            pinch;      // of the wheel with Ctrl, what hasn't zoomed yet
    Retry          save;       // of all that
    b32            relayout;   // the panes are to be where they were at first

    // Views
    Str            modpath;    // the module's that they are of
    i64            loads;      // Session.loads and .shows, as these know them
    i64            shows;
    Slice<View *>  views;      // in the order that they were opened first
    Listing        dis;
    b32            disfocus;   // it's to be given the keyboard
    Listing        conlist;
    i64            condropped; // Console.dropped and .cleared, as that knows them
    i64            concleared;
    b32            constick;   // it stays at its end, until the user scrolls
    i32            lead;
    b32            follow;
    b32            byinstr;    // steps go by instruction
    i32            view;       // LEAD_SRC or LEAD_DIS: the view that had the focus last
    View          *front;      // the source that did
    Listing       *last;       // or the console did, since: which Copy is for
    i32            linkfile;   // what the other view's cursor is on
    i32            linkline;
    Region        *linkmem;
    Slice<CodeRange> links;
    Hover          hover;
    i32            varsel[VARS_COUNT];  // the row that the user is at, from 1, or 0
    b32            watchfocus; // the field for one more is to be given the keyboard
    i32            watchseen;  // the id of the watch to bring into view, or 0
    i32            watchnext;  // the row to be at, from 1, as the one there was removed
    Str            menuexpr;   // what the source's menu is for, or null
    i64            stackat;    // the frame that the Call Stack showed last, by
    iz             stackframe; //   Stop.n and .frame
    i32            breaksel;   // the id of the Break or Answer that is selected, or 0
    i64            throwsel;   // the throw that is, by its run and RunThrown.first, or 0
    i64            throwseen;  // the last one of those that there was to show,
    i64            throwstop;  //   and Stop.n as it was brought into view

    // Text that is edited
    i32            finding;    // in which view, or 0
    b32            findfocus;
    b32            nomatch;    // for the pattern, when it was last looked for
    b32            cmdfocus;
    b32            inputfocus;
    i32            popup;      // POP_*
    i64            commands;   // Session.commands, as the field has it
    u32            commandid;  // ImGui's, of that field
    char           command[3<<15];  // the most that Windows has for one, as UTF-8
    char           find[256];
    char           input[1<<12];
    char           wanted[3<<15];  // a popup's, which may be some of the command,
    b32            wantmore;       //   to go on with, its caret at the end,
    Str            wantwhy;        //   and why that can't be had, or null
    i64            calls;          // Session.asked, as this knows it
    char           answers[8][64]; // what an import is to return,
    bool           always;         //   at each call,
    i64            asked;          //   for this stop (Stop.n),
    i32            askfocus;       //   and the frames until the keyboard goes there, or 0
    char const  *(*clipboard)(ImGuiContext *);  // ImGui's own for that
    Str            pasted;     // lines, for standard input,
    i32            pastebeg;   //   in place of these bytes of the field
    i32            pasteend;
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

static void tooltip(Str s)  // of the last item
{
    if (ImGui::BeginItemTooltip()) {
        text(s);
        ImGui::EndTooltip();
    }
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
    return (f32)(i32)(v*g->scale*(f32)g->zoom/100 + 0.5f);
}

static void savesoon(Gui *g)  // the window's settings
{
    enum : i64 { SOON_US = 1000000 };
    g->save.due = g->save.due ? g->save.due : os_ticks(g->os) + SOON_US;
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
    st.WindowBorderSize  = 1;  // which a docked one has none of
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
    st.FontScaleMain = (f32)g->zoom/100;
    st.FontScaleDpi  = scale;
    ImGui::GetStyle() = st;
    os_guitheme(g->os, dark);
    schedforce(&g->sched);
}

// The program's own fonts, and after them Windows's for what those lack:
// Japanese, Chinese, Korean, symbols and emoji. A glyph is made as it's first
// drawn.
static void loadfonts(Gui *g)
{
    static ImWchar const icons[] = {0xea60, 0xf102, 0};
    static Str const     more[]  = {"YuGothM.ttc", "msyh.ttc", "malgun.ttf",
                                    "seguisym.ttf", "seguiemj.ttf"};
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    Str          ui    = os_font(g->os, FONT_UI);
    Str          mono  = os_font(g->os, FONT_MONO);
    Str          icon  = os_font(g->os, FONT_ICONS);
    ImFontConfig own;
    own.FontDataOwnedByAtlas = 0;
    ImFontConfig ic = own;
    ic.MergeMode   = 1;
    ic.GlyphRanges = icons;
    ic.GlyphOffset = v2(0, 2);
    ImFontConfig mc = own;
    mc.PixelSnapH  = 1;  // whole pixels a cell
    ImFontConfig sc = own;
    sc.MergeMode   = 1;
    sc.Flags      |= ImFontFlags_NoLoadError;
    Str files[countof(more)];
    for (iz i = 0; i < countof(more); i++) {
        files[i] = os_systemfont(g->os, g->frame, more[i]);
    }
    atlas->AddFontFromMemoryTTF(ui.data, (i32)ui.len, UI_SIZE, &own);
    atlas->AddFontFromMemoryTTF(icon.data, (i32)icon.len, 14, &ic);
    for (iz i = 0; i < countof(more); i++) {
        if (files[i].data) {
            atlas->AddFontFromMemoryTTF(files[i].data, (i32)files[i].len, UI_SIZE, &sc);
        }
    }
    g->mono = atlas->AddFontFromMemoryTTF(mono.data, (i32)mono.len, MONO_SIZE, &mc);
    for (iz i = 0; i < countof(more); i++) {
        if (files[i].data) {
            atlas->AddFontFromMemoryTTF(files[i].data, (i32)files[i].len, MONO_SIZE, &sc);
        }
    }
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

static Source *sourceof(Gui *g, Arena scratch, i32 file)
{
    return modulesource(g->os, module(g), scratch, file);
}

static ListRow srcrow(void *view, Arena *a, i64 i);

static View *viewof(Gui *g, i32 file)  // it's made if there's none yet
{
    for (iz i = 0; i < g->views.len; i++) {
        if (g->views[i]->file == file) {
            return g->views[i];
        }
    }
    View *v = alloc<View>(&g->perm);
    v->g        = g;
    v->n        = (i32)g->views.len;
    v->path     = clone(&g->perm, module(g)->dbg.src.files[file].path);
    v->file     = file;
    v->list.row  = srcrow;
    v->list.ctx  = v;
    v->list.tabs = 4;
    g->views = push(&g->perm, g->views, v);
    return v;
}

// The window of a source goes by the end of its title, which stays.
static void printsrcid(Buf *b, View *v)
{
    print(b, "###src");
    print(b, (i64)v->n);
}

static ImGuiWindow *viewwindow(Arena scratch, View *v)  // or null
{
    Buf b(&scratch, 32);
    printsrcid(&b, v);
    return ImGui::FindWindowByName(cstr(&scratch, finish(&b)));
}

static void tellmissing(Gui *g, Arena scratch, i32 file)
{
    Str path = module(g)->dbg.src.files[file].path;
    sessiontell(g->s, concat(&scratch, "Can't find the source ", path));
}

// Show a source, in front of the others or not. Null if it isn't here: with
// say, the user is told.
static View *opensource(Gui *g, Arena scratch, i32 file, b32 front, b32 say = 0)
{
    if (file<0 || !module(g)) {
        return 0;
    } else if (!sourceof(g, scratch, file)->text.data) {
        if (say) {
            tellmissing(g, scratch, file);
        }
        return 0;
    }
    View *v = viewof(g, file);
    v->open   = 1;
    v->front |= front;
    g->front  = front ? v : g->front;
    return v;
}

// Give a view the keyboard, the disassembly if v is null.
static void focusview(Gui *g, View *v)
{
    if (v) {
        v->front = v->focus = 1;
    } else {
        g->disfocus = 1;
    }
}

// The view of code that the keys act on is the one that had the focus last.
static b32 indisasm(Gui *g)
{
    return g->view==LEAD_DIS || !g->front;
}

// The user is in a view. Steps go by what it shows, until they choose
// otherwise while they are there.
static void enterview(Gui *g, i32 view)
{
    g->byinstr = g->view==view ? g->byinstr : view==LEAD_DIS;
    g->view    = view;
}

static void putcursor(Listing *l, i64 row, i32 off = 0)  // where it shows
{
    listgoto(l, row, off);
    listreveal(l, row, REVEAL_EDGE);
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
static void leaddis(Gui *g, Arena scratch, u32 at)
{
    LineRow *r = codeline(module(g), at);
    g->lead = LEAD_DIS;
    setlinks(g, r ? r->file : -1, r ? r->line : 0);
    if (g->follow && r) {
        b32   shows = g->front && g->front->file==r->file;
        View *v     = opensource(g, scratch, r->file, !shows);
        if (v) {
            listreveal(&v->list, r->line-1, REVEAL_EDGE);
        }
    }
}

// The user moved a view's cursor, the disassembly's if v is null: the other
// view follows.
static void lead(Gui *g, Arena scratch, View *v)
{
    if (v) {
        enterview(g, LEAD_SRC);
        g->front = v;
        leadsource(g, v->file, (i32)v->list.cur+1);
    } else {
        enterview(g, LEAD_DIS);
        leaddis(g, scratch, module(g)->rows[g->dis.cur].at);
    }
}

// Take the user to a place: the cursor of the view that has it, and with
// focus the keyboard. Line 0 is where the source's cursor is.
static void jump(Gui *g, Arena scratch, Spot to, b32 focus)
{
    Module *m = module(g);
    View   *v = 0;
    if (to.at) {
        putcursor(&g->dis, coderow(m, to.at));
        if (!m->rows.len) {
            return;
        }
    } else {
        v = opensource(g, scratch, to.file, 1, 1);
        if (!v) {
            return;
        } else if (to.line > 0) {
            putcursor(&v->list, to.line-1);
        }
    }
    lead(g, scratch, v);
    if (focus) {
        focusview(g, v);
    }
}

// Both cursors go to the frame that is looked at.
static void showstop(Gui *g, Arena scratch)
{
    DbgFrame *f = sessionframe(g->s);
    if (!f) {
        return;
    }
    i64 at = f->at;
    g->lead = LEAD_STOP;
    setlinks(g, f->file, f->line);
    if (at > 0) {
        putcursor(&g->dis, coderow(module(g), at));
    }
    // It comes to the front, but not over the disassembly that the user is in
    ImGuiWindow *dis  = ImGui::FindWindowByName("Disassembly");
    ImGuiWindow *src  = g->front ? viewwindow(scratch, g->front) : 0;
    b32          over = indisasm(g) && dis && src && dis->DockNode && dis->DockNode==src->DockNode;
    View        *v    = opensource(g, scratch, f->file, !over);
    if (v && f->line>0) {
        putcursor(&v->list, f->line-1);
    } else if (!v && f->file>=0) {
        Source *s = sourceof(g, scratch, f->file);
        if (!s->missed) {
            s->missed = 1;
            tellmissing(g, scratch, f->file);
        }
    }
}

// Another build, or another module: the views of sources that it has stay as
// they are, and the first of a new one is of its main.
static void showmodule(Gui *g, Arena scratch)
{
    Module *m    = module(g);
    b32     some = 0;
    b32     same = m && equalfold(m->path, g->modpath);
    g->modpath = m ? clone(&g->perm, m->path) : Str{};
    for (iz i = 0; i < g->views.len; i++) {
        View *v = g->views[i];
        v->file = -1;
        for (iz k = 0; m && k<m->dbg.src.files.len && v->file<0; k++) {
            v->file = m->dbg.src.files[k].path==v->path ? (i32)k : -1;
        }
        v->open &= v->file>=0 && sourceof(g, scratch, v->file)->text.data;
        some    |= v->open;
        listrows(&v->list, v->open ? sourcelines(sourceof(g, scratch, v->file)) : 0);
    }
    g->front = g->front && g->front->open ? g->front : 0;
    g->hover = {};
    setlinks(g, -1, 0);
    listrows(&g->dis, m ? m->rows.len : 0);
    if (!m || (some && same)) {
        return;
    }
    i64       at = sessionfront(g->s);
    DbgPlace *p  = at ? dbgplaceat(m->dbg.places, at) : 0;
    View     *v  = p ? opensource(g, scratch, p->file, 1) : 0;
    if (at) {
        putcursor(&g->dis, coderow(m, at));
    }
    if (v) {
        putcursor(&v->list, p->line-1);
    }
    enterview(g, v ? LEAD_SRC : LEAD_DIS);
    if (!ImGui::GetIO().WantTextInput) {
        focusview(g, v);
    }
}

// Take notice of what the session did since.
static void catchup(Gui *g, Arena a)
{
    Session *s = g->s;
    if (g->loads != s->loads) {
        g->loads = s->loads;
        showmodule(g, a);
        savesoon(g);  // the recent ones
    }
    if (g->shows != s->shows) {
        g->shows = s->shows;
        showstop(g, a);
    }
    if (g->asked != s->stop.n) {
        enum : i32 { SHOWN = 3 };  // frames until the views, which come first, show the stop
        g->asked    = s->stop.n;
        g->always   = 0;
        g->askfocus = sessionasks(s)>=0 ? (i32)SHOWN : 0;
        for (i32 i = 0; i < countof(g->answers); i++) {
            setfield(g->answers[i], countof(g->answers[i]), "0");
        }
    }
    if (g->commands != s->commands) {
        g->commands = s->commands;
        setfield(g->command, countof(g->command), s->cmd.text);
        ImGuiInputTextState *t = ImGui::GetInputTextState(g->commandid);
        if (t && ImGui::GetActiveID()==g->commandid) {
            t->ReloadUserBufAndMoveToEnd();  // it's being edited
        }
    }
}


// Rows of the listings

// Why a stop is at a place: MARK_STOP where the program is, MARK_CALLER for
// a caller that is looked at.
static u32 stopmarks(Gui *g, Spot to)
{
    Stop *s = &g->s->stop;
    u32   r = 0;
    for (i32 k = 0; k < 2 && s->halt && s->frames.len; k++) {
        DbgFrame *f = &s->frames[k ? s->frame : 0];
        if (to.at ? f->at==to.at : f->file==to.file && f->line==to.line) {
            r |= !k || !s->frame ? (u32)MARK_STOP : (u32)MARK_CALLER;
        }
    }
    return r;
}

static u32 breakmarks(Gui *g, Spot to)
{
    Break *b = breakat(g->s, to);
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
    Source  *s    = sourceof(g, *a, file);
    ListRow  r    = sourcerow(a, s, line);
    b32      link = g->lead!=LEAD_SRC && file==g->linkfile && line==g->linkline;
    r.label  = decimal(a, line);
    r.marks |= s->code[line] ? (u32)MARK_CODE : 0;
    r.marks |= link ? (u32)MARK_LINK : 0;
    r.marks |= stopmarks(g, {file, line, 0});
    r.marks |= breakmarks(g, {file, line, 0});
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
        Source  *s = sourceof(g, *a, l->file);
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
    r.toks = hlinstr(a, r.text);
    r.kind = c->kind==CODE_FUNC ? ROW_HEAD : ROW_CODE;
    if (c->kind != CODE_INSN) {
        return r;
    }
    r.marks |= MARK_CODE;
    r.marks |= g->lead!=LEAD_DIS && incode(g->links, c->at) ? (u32)MARK_LINK : 0;
    r.marks |= stopmarks(g, {-1, 0, c->at});
    r.marks |= breakmarks(g, {-1, 0, c->at});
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


// Expressions in a source

// Where the bracket is whose other one is the last before an offset, or -1.
static iz bracketof(Str s, iz end)
{
    i32 depth = 0;
    for (iz i = end-1; i >= 0; i--) {
        depth += cpin(")]}", s[i]) ? 1 : cpin("([{", s[i]) ? -1 : 0;
        if (!depth) {
            return i;
        }
    }
    return -1;
}

// The path whose last name is under the mouse: of a->b[i].c, a->b if it's b,
// and of (*p)->b all that. Null if it's no name, or that of a member of what
// has none, as of what a call returns.
static Str hoverpath(Str s, i32 off)
{
    if (off<0 || off>=s.len || !hlidchar(s[off])) {
        return {};
    }
    ListWord w   = listword(s, off);
    iz       beg = w.beg;
    if (!hlidstart(s[beg])) {
        return {};  // a number
    }
    for (;;) {
        iz  k    = beg;
        b32 name = k>=2 && s[k-1]==':' && s[k-2]==':';
        b32 to   = k>=2 && s[k-1]=='>' && s[k-2]=='-';
        b32 dot  = k>=1 && s[k-1]=='.';
        if (!name && !to && !dot) {
            break;
        }
        k -= dot ? 1 : 2;
        while (k && s[k-1]==']') {  // past its indexes
            k = bracketof(s, k);
            if (k < 0) {
                return {};
            }
        }
        if (k && s[k-1]==')') {
            beg = bracketof(s, k);
            b32 call = beg>0 && (hlidchar(s[beg-1]) || cpin(")]", s[beg-1]));
            return beg<0 || call ? Str{} : span(s.data+beg, s.data+w.end);
        }
        iz n = k;
        for (; n && hlidchar(s[n-1]); n--) {}
        if ((n==k || !hlidstart(s[n])) && !name) {
            return {};
        } else if (n==k || !hlidstart(s[n])) {
            break;  // ::x
        }
        beg = n;
    }
    return span(s.data+beg, s.data+w.end);
}

// What there is to look at in a row of a source, at an offset: what is
// selected, if it's in that, else the path there.
static Str exprat(Listing *l, Str text, i64 row, i32 off)
{
    ListRange s = listrange(l);
    s.off1 = s.off1<text.len ? s.off1 : (i32)text.len;  // another build's line may be shorter
    if (listselecting(l) && s.row0==row && s.row1==row && off>=s.off0 && off<=s.off1) {
        return trim(takehead(cuthead(text, s.off0), s.off1-s.off0));
    }
    return hoverpath(text, off);
}

static Str exprhere(Gui *g, Arena *a)  // at the source's cursor, or null
{
    Listing *l = indisasm(g) ? 0 : &g->front->list;
    if (!l || l->cur>=l->nrows) {
        return {};
    }
    Str text = l->row(l->ctx, a, l->cur).text;
    i32 off  = l->off<text.len ? l->off : (i32)text.len;
    Str r    = exprat(l, text, l->cur, off);
    return r.len || !off ? r : exprat(l, text, l->cur, off-1);
}

static void showwatch(Gui *g, Str text)  // among the watches, where it's added unless it's there
{
    text = trim(text);
    i32 id = watchnamed(g->s->watches, text);
    g->watchseen = id ? id : watchadd(g->s, text);
}
