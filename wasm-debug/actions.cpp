// actions.cpp: what the user can have done, by a menu, a button or a key
//
// For each, action has its words and its key, and whether it makes sense
// now, and act does it. The menus, the toolbar, the keys and their list
// under Help are all made of that. More keys for some are in morekeys.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {  // in the order that Help lists their keys
    ACT_GO,
    ACT_BREAK,
    ACT_STOP,
    ACT_RESTART,
    ACT_OVER,
    ACT_INTO,
    ACT_OUT,
    ACT_RUNTO,
    ACT_CALL,       // an export
    ACT_TOGGLE,     // a breakpoint
    ACT_FUNCTION,   // one on a function
    ACT_ENABLE,
    ACT_CLEAR,
    ACT_WATCH,
    ACT_SWITCH,     // to the other view of code
    ACT_SHOWNEXT,
    ACT_FIND,
    ACT_FINDNEXT,
    ACT_FINDPREV,
    ACT_GOTO,
    ACT_OPEN,
    ACT_SOURCE,
    ACT_COMMAND,
    ACT_INPUT,
    ACT_COPY,
    ACT_ZOOMIN,
    ACT_ZOOMOUT,
    ACT_ZOOMRESET,
    ACT_KEYS,
    ACT_BYINSTR,    // from here on they have no key of their own
    ACT_HEX,
    ACT_UNCAUGHT,   // which throws it stops at
    ACT_THROWS,
    ACT_NOTHROWS,
    ACT_FOLLOW,
    ACT_LAYOUT,
    ACT_SYSTEM,     // the themes
    ACT_DARK,
    ACT_LIGHT,
    ACT_ABOUT,
    ACT_EXIT,
    ACT_COUNT
};

static i32 const CTRL  = ImGuiMod_Ctrl;
static i32 const SHIFT = ImGuiMod_Shift;
static i32 const ALT   = ImGuiMod_Alt;
static i32 const SUPER = ImGuiMod_Super;

static i32 const CTRLALONE = MACKEYS ? SUPER : CTRL;    // it's no Cmd on a Mac either

// For the end of the input, as a terminal has it
#if _WIN32
#  define ENDKEY "Ctrl+Z"
static i32 const ENDCHORD = CTRL | ImGuiKey_Z;
#else
#  define ENDKEY "Ctrl+D"
static i32 const ENDCHORD = CTRLALONE | ImGuiKey_D;
#endif

enum : i32 {
    KEY_REPEAT = 1<<0,  // it goes on while it's held
    KEY_FIELD  = 1<<1,  // a field that has the keyboard has it first
};

struct Action {
    char const *name  = {};  // in a menu
    char const *key   = {};  // as the user knows it, or null,
    i32         chord = {};  //   and as ImGui does
    b32         can   = {};  // it makes sense now
    char const *help  = {};  // for the list of keys, if name is only for now
    i32         how   = {};  // KEY_*
    b32         on    = {};  // it has a check mark
};

static Listing *viewlist(Gui *g)  // the view of code that the user is in, or null
{
    Module *m = module(g);
    return !m ? 0 : !indisasm(g) ? &g->front->list : m->rows.len ? &g->dis : 0;
}

static Spot cursor(Gui *g)  // of that view
{
    Spot    r = {-1, 0, 0};
    Module *m = module(g);
    if (!m) {
        return r;
    } else if (!indisasm(g)) {
        r.file = g->front->file;
        r.line = (i32)g->front->list.cur + 1;
    } else if (g->dis.cur < m->rows.len) {
        CodeRow *row = &m->rows[g->dis.cur];
        if (row->kind == CODE_QUOTE) {  // it's the source's
            r.file = m->dbg.src.rows[row->ref].file;
            r.line = m->dbg.src.rows[row->ref].line;
        } else if (row->kind == CODE_INSN) {
            r.at = row->at;
        }
    }
    return r;
}

static b32 callable(Gui *g)  // whether the command may have an export to call, now
{
    Session *s = g->s;
    return sessionstate(s)==AT_READY && !s->cmd.err.len &&
           samepath(s->cmd.path, module(g)->path) && sessioncalls(s);
}

static Action action(Gui *g, i32 id)
{
    Session *s     = g->s;
    i32      state = sessionstate(s);
    b32      held  = state == AT_STOPPED;
    b32      runs  = state == AT_RUNNING;
    b32      some  = g->command[0] != 0;
    b32      go    = held || (some && (state==AT_READY || state==AT_NOTHING));
    b32      mod   = module(g) != 0;
    b32      view  = viewlist(g) != 0;
    b32      find  = view && g->find[0];
    Spot     at    = cursor(g);
    b32      code  = at.at || at.file>=0;
    Break   *b     = code ? breakat(s, at) : 0;
    switch (id) {
    case ACT_GO:
        return {held ? "Continue" : "Go", "F5", ImGuiKey_F5, go, "Go, Continue"};
    case ACT_BREAK:
        return {"Break", "F6", ImGuiKey_F6, runs && !s->pausing};
    case ACT_STOP:
        return {"Stop", "Shift+F5", SHIFT|ImGuiKey_F5, runs || held};
    case ACT_RESTART:
        return {"Restart", CTRLKEY "+Shift+F5", CTRL|SHIFT|ImGuiKey_F5, some};
    case ACT_OVER:
        return {"Step Over", "F10", ImGuiKey_F10, go, 0, KEY_REPEAT};
    case ACT_INTO:
        return {"Step Into", MACKEYS ? "Cmd+;" : "F11",
                MACKEYS ? CTRL|ImGuiKey_Semicolon : ImGuiKey_F11, go, 0, KEY_REPEAT};
    case ACT_OUT:
        return {"Step Out", MACKEYS ? "Cmd+Shift+;" : "Shift+F11",
                MACKEYS ? CTRL|SHIFT|ImGuiKey_Semicolon : SHIFT|ImGuiKey_F11, held, 0,
                KEY_REPEAT};
    case ACT_RUNTO:
        return {"Run to Cursor", CTRLKEY "+F10", CTRL|ImGuiKey_F10, go && code};
    case ACT_CALL:
        return {"Call Export...", CTRLKEY "+E", CTRL|ImGuiKey_E, callable(g), "Call an Export"};
    case ACT_TOGGLE:
        return {"Toggle Breakpoint", "F9", ImGuiKey_F9, code};
    case ACT_FUNCTION:
        return {"Function Breakpoint...", CTRLKEY "+B", CTRL|ImGuiKey_B, mod,
                "New Function Breakpoint"};
    case ACT_ENABLE:
        return {b && b->off ? "Enable Breakpoint" : "Disable Breakpoint", CTRLKEY "+F9",
                CTRL|ImGuiKey_F9, b != 0, "Disable, Enable Breakpoint"};
    case ACT_CLEAR:
        return {"Remove All Breakpoints", CTRLKEY "+Shift+F9", CTRL|SHIFT|ImGuiKey_F9,
                s->breaks.len > 0};
    case ACT_WATCH:
        return {"Add Watch", "Shift+F9", SHIFT|ImGuiKey_F9, 1};
    case ACT_SWITCH:
        return {indisasm(g) ? "Go to Source" : "Go to Disassembly", CTRLKEY "+F11",
                CTRL|ImGuiKey_F11, mod, "Go to Disassembly, Source"};
    case ACT_SHOWNEXT:
        return {"Show Next Statement", MACKEYS ? "Option+Num *" : "Alt+Num *",
                ALT|ImGuiKey_KeypadMultiply, held};
    case ACT_FIND:
        return {"Find...", CTRLKEY "+F", CTRL|ImGuiKey_F, view, "Find"};
    case ACT_FINDNEXT:
        return {"Find Next", MACKEYS ? "Cmd+G" : "F3",
                MACKEYS ? CTRL|ImGuiKey_G : ImGuiKey_F3, find, 0, KEY_REPEAT};
    case ACT_FINDPREV:
        return {"Find Previous", MACKEYS ? "Cmd+Shift+G" : "Shift+F3",
                MACKEYS ? CTRL|SHIFT|ImGuiKey_G : SHIFT|ImGuiKey_F3, find, 0, KEY_REPEAT};
    case ACT_GOTO:
        return {"Go to Line or Offset...", "Ctrl+G", CTRLALONE|ImGuiKey_G, view,
                "Go to Line or Offset"};
    case ACT_OPEN:
        return {"Open Module...", CTRLKEY "+O", CTRL|ImGuiKey_O, 1, "Open Module"};
    case ACT_SOURCE:
        return {"Open Source...", CTRLKEY "+P", CTRL|ImGuiKey_P, mod, "Open Source"};
    case ACT_COMMAND:
        return {"Edit Command", CTRLKEY "+L", CTRL|ImGuiKey_L, 1};
    case ACT_INPUT:
        return {"Standard Input", "Ctrl+`", CTRLALONE|ImGuiKey_GraveAccent, sessiontakes(s)};
    case ACT_COPY:
        return {"Copy", CTRLKEY "+C", CTRL|ImGuiKey_C, 1, "Copy Selection or Line", KEY_FIELD};
    case ACT_ZOOMIN:
        return {"Zoom In", CTRLKEY "+=", CTRL|ImGuiKey_Equal, 1, 0, KEY_REPEAT};
    case ACT_ZOOMOUT:
        return {"Zoom Out", CTRLKEY "+-", CTRL|ImGuiKey_Minus, 1, 0, KEY_REPEAT};
    case ACT_ZOOMRESET:
        return {"Reset Zoom", CTRLKEY "+0", CTRL|ImGuiKey_0, 1};
    case ACT_KEYS:
        return {"Keys", "F1", ImGuiKey_F1, 1};
    case ACT_BYINSTR: return {"Step by Instruction", 0, 0, 1, 0, 0, g->byinstr};
    case ACT_HEX:     return {"Hexadecimal Display", 0, 0, 1, 0, 0, g->s->hex};
    case ACT_UNCAUGHT: return {"That Nothing Catches", 0, 0, mod, 0, 0, s->throws==THROWS_UNCAUGHT};
    case ACT_THROWS:   return {"All",                  0, 0, mod, 0, 0, s->throws==THROWS_ALL};
    case ACT_NOTHROWS: return {"None",                 0, 0, mod, 0, 0, s->throws==THROWS_NONE};
    case ACT_FOLLOW:  return {"Link Source and Disassembly", 0, 0, 1, 0, 0, g->follow};
    case ACT_LAYOUT:  return {"Reset Layout", 0, 0, 1};
    case ACT_SYSTEM:  return {"System", 0, 0, 1, 0, 0, g->theme==THEME_SYSTEM};
    case ACT_DARK:    return {"Dark",   0, 0, 1, 0, 0, g->theme==THEME_DARK};
    case ACT_LIGHT:   return {"Light",  0, 0, 1, 0, 0, g->theme==THEME_LIGHT};
    case ACT_ABOUT:   return {"About", 0, 0, 1};
    case ACT_EXIT:  // by the system, but some of Linux's leave the key to the program
        return {"Exit", MACKEYS ? "Cmd+Q" : "Alt+F4", MACKEYS ? 0 : ALT|ImGuiKey_F4, 1};
    }
    return {};
}

// Give the view of code that the user was in the keyboard again.
static void refocus(Gui *g)
{
    focusview(g, indisasm(g) ? 0 : g->front);
}

static void commit(Gui *g)  // take the command as it was typed so far, and leave its field
{
    Str is = strof(g->command);
    if (is != g->s->cmd.text) {
        sessioncommand(g->s, g->s->cmd.folder, is);
        g->commands = g->s->commands;
    }
    if (g->commandid && ImGui::GetActiveID()==g->commandid) {
        ImGui::ClearActiveID();
        refocus(g);
    }
}

// The fields for what the import that it's stopped at is to return, as words.
static Str answerof(Gui *g, Arena *a)
{
    swashm_Port p = swashm_importinfo(module(g)->dbg.module, sessionasks(g->s));
    Buf         b(a, 256);
    for (iz i = 0; i<p.type.sig.nresults && i<countof(g->answers); i++) {
        print(&b, i ? Str(" ") : Str{});
        print(&b, trim(strof(g->answers[i])));
    }
    return finish(&b);
}

// Before it goes on: if it's stopped at an import, what the user has for that
// is what it returns. 0 if it can't be.
static b32 answered(Gui *g, Arena a)
{
    if (sessionasks(g->s) < 0) {
        return 1;
    } else if (!sessionanswer(g->s, answerof(g, &a), g->always)) {
        sessiontell(g->s, "It can't return that, which isn't a number of its type.");
        return 0;
    }
    refocus(g);
    return 1;
}

static void goon(Gui *g, Arena a, i32 how)  // GO_*
{
    if (answered(g, a)) {
        sessiongo(g->s, how);
    }
}

static void askwhere(Gui *g, i32 popup)  // by a popup with a field
{
    g->popup     = popup;
    g->wanted[0] = 0;
    g->wantmore  = 0;
    g->wantwhy   = {};
}

static void askcall(Gui *g, Arena a)
{
    askwhere(g, POP_CALL);
    setfield(g->wanted, countof(g->wanted), commandcall(&a, &g->s->cmd));
}

static void docallanother(Gui *g, Arena a)  // of the module as it's now
{
    askcall(g, a);
    g->s->entry = 0;
    g->s->goal  = {};
    sessionopen(g->s);
}

static void dogo(Gui *g, Arena a, i32 how)
{
    commit(g);
    goon(g, a, g->byinstr ? byinstruction(how) : how);
}

static void dorunto(Gui *g, Arena a)
{
    Spot at = cursor(g);
    commit(g);
    if (answered(g, a)) {
        sessiongoto(g->s, at);
    }
}

// What the user has chosen, or null for nothing.
static void docall(Gui *g, Arena a, Str call)
{
    Session *s = g->s;
    s->callnone = call.data ? 0 : s->loads;
    sessioncommand(s, s->cmd.folder, commandcalling(&a, &s->cmd, call));
    sessionrestart(s, s->entry, s->goal);
    refocus(g);
}

static void doenable(Gui *g)
{
    Break *b = breakat(g->s, cursor(g));
    breakset(g->s, b, b->off);
}

static void doswitch(Gui *g, Arena a)  // to the same place, if the other view has it
{
    Spot from = cursor(g);
    Spot to   = {-1, 0, 0};
    if (from.at) {
        LineRow *r = codeline(module(g), (u32)from.at);
        to.file = r ? r->file : -1;
        to.line = r ? r->line : 0;
    } else if (indisasm(g)) {
        to = from;  // a line that is quoted there
    } else if (from.file >= 0) {
        Slice<CodeRange> r = coderanges(module(g), &a, from.file, from.line);
        to.at = r.len ? r[0].lo : 0;
    }
    if (to.at || to.file>=0) {
        jump(g, a, to, 1);
    } else if (!indisasm(g) || g->front) {
        enterview(g, indisasm(g) ? LEAD_SRC : LEAD_DIS);
        refocus(g);
    }
}

static void findnext(Gui *g, Arena scratch, i32 dir)
{
    Str      want = strof(g->find);
    Listing *l    = viewlist(g);
    i64      row  = l ? listfind(l, scratch, want, l->cur, dir) : -1;
    g->nomatch = row < 0;
    if (row >= 0) {
        Arena t = scratch;
        putcursor(l, row, (i32)findfold(l->row(l->ctx, &t, row).text, want));
        lead(g, scratch, l==&g->dis ? 0 : g->front);
    }
}

static void copylines(Gui *g, Arena a, Listing *l)  // what is selected, else the cursor's line
{
    if (l && listselecting(l)) {
        ImGui::SetClipboardText(cstr(&a, listselected(&a, l)));
    } else if (l && l->cur<l->nrows && (l!=&g->conlist || g->s->con.len)) {
        ImGui::SetClipboardText(cstr(&a, concat(&a, l->row(l->ctx, &a, l->cur).text, "\n")));
    }
}

static void doopen(Gui *g, Arena a)
{
    Str path = os_guiopenfile(g->os, &a, g->s->cmd.folder);
    if (path.len) {
        sessionchoose(g->s, path);
    }
}

static i32 zoomfit(i32 zoom)
{
    zoom = (zoom + ZOOM_STEP/2) / ZOOM_STEP * ZOOM_STEP;
    return zoom<ZOOM_LEAST ? (i32)ZOOM_LEAST : zoom>ZOOM_MOST ? (i32)ZOOM_MOST : zoom;
}

static void dozoom(Gui *g, i32 zoom)
{
    g->zoom = zoomfit(zoom);
    ImGui::GetStyle().FontScaleMain = (f32)g->zoom/100;
    savesoon(g);
}

static void dotheme(Gui *g, i32 theme)
{
    g->theme = theme;
    applytheme(g);
    savesoon(g);
}

static void closepopups()  // as the keyboard goes elsewhere
{
    if (GImGui->OpenPopupStack.Size) {
        ImGui::ClosePopupToLevel(0, 0);
    }
}

static void dofind(Gui *g)  // in the view that the user is in, which is to show
{
    closepopups();
    refocus(g);
    g->finding   = indisasm(g) ? LEAD_DIS : LEAD_SRC;
    g->findfocus = 1;
}

// What the source's cursor is at, else what the user will type.
static void dowatch(Gui *g, Arena a)
{
    Str e = exprhere(g, &a);
    closepopups();
    showwatch(g, e);
    g->watchfocus = !g->watchseen;
}

static void act(Gui *g, Arena a, i32 id)
{
    Session *s = g->s;
    if (!action(g, id).can) {
        return;
    }
    switch (id) {
    case ACT_GO:        dogo(g, a, GO_ON);                      break;
    case ACT_BREAK:     sessionpause(s);                        break;
    case ACT_STOP:      sessionend(s);                          break;
    case ACT_RESTART:   commit(g);     sessionrestart(s);       break;
    case ACT_OVER:      dogo(g, a, GO_OVER);                    break;
    case ACT_INTO:      dogo(g, a, GO_INTO);                    break;
    case ACT_OUT:       dogo(g, a, GO_OUT);                     break;
    case ACT_RUNTO:     dorunto(g, a);                          break;
    case ACT_CALL:      docallanother(g, a);                    break;
    case ACT_TOGGLE:    breaktoggle(s, cursor(g));              break;
    case ACT_FUNCTION:  askwhere(g, POP_FUNC);                  break;
    case ACT_ENABLE:    doenable(g);                            break;
    case ACT_CLEAR:     breaksclear(s);                         break;
    case ACT_WATCH:     dowatch(g, a);                          break;
    case ACT_SWITCH:    doswitch(g, a);                         break;
    case ACT_SHOWNEXT:  sessionlook(s, s->stop.first);          break;
    case ACT_FIND:      dofind(g);                              break;
    case ACT_FINDNEXT:  findnext(g, a, +1);                     break;
    case ACT_FINDPREV:  findnext(g, a, -1);                     break;
    case ACT_GOTO:      askwhere(g, POP_GOTO);                  break;
    case ACT_OPEN:      doopen(g, a);                           break;
    case ACT_SOURCE:    askwhere(g, POP_FILES);                 break;
    case ACT_COMMAND:   g->cmdfocus = 1;   closepopups();       break;
    case ACT_INPUT:     g->inputfocus = 1; closepopups();       break;
    case ACT_COPY:      copylines(g, a, g->last==&g->conlist ? g->last : viewlist(g)); break;
    case ACT_ZOOMIN:    dozoom(g, g->zoom+ZOOM_STEP);           break;
    case ACT_ZOOMOUT:   dozoom(g, g->zoom-ZOOM_STEP);           break;
    case ACT_ZOOMRESET: dozoom(g, 100);                         break;
    case ACT_KEYS:      g->popup = POP_KEYS;                    break;
    case ACT_BYINSTR:   g->byinstr = !g->byinstr;               break;
    case ACT_HEX:       sessionhex(s, !s->hex); savesoon(g);    break;
    case ACT_UNCAUGHT:  sessionthrows(s, THROWS_UNCAUGHT);      break;
    case ACT_THROWS:    sessionthrows(s, THROWS_ALL);           break;
    case ACT_NOTHROWS:  sessionthrows(s, THROWS_NONE);          break;
    case ACT_FOLLOW:    g->follow = !g->follow; savesoon(g);    break;
    case ACT_LAYOUT:    g->relayout = 1;                        break;
    case ACT_SYSTEM:    dotheme(g, THEME_SYSTEM);               break;
    case ACT_DARK:      dotheme(g, THEME_DARK);                 break;
    case ACT_LIGHT:     dotheme(g, THEME_LIGHT);                break;
    case ACT_ABOUT:     g->popup = POP_ABOUT;                   break;
    case ACT_EXIT:      g->quit = 1;                            break;
    }
}

static struct { i32 id; i32 chord; char const *key; } const morekeys[] = {
    #if __APPLE__   // where F11 shows the desktop, unless that is turned off
    {ACT_INTO,      ImGuiKey_F11,                 "F11"},
    {ACT_OUT,       SHIFT|ImGuiKey_F11,           "Shift+F11"},
    {ACT_FINDNEXT,  ImGuiKey_F3,                  "F3"},
    {ACT_FINDPREV,  SHIFT|ImGuiKey_F3,            "Shift+F3"},
    #else
    {ACT_BREAK,     CTRL|ImGuiKey_Pause,          "Ctrl+Break"},  // that is Pause with Ctrl
    {ACT_BREAK,     CTRL|ALT|ImGuiKey_Pause,      "Ctrl+Alt+Break"},
    #endif
    {ACT_ZOOMIN,    CTRL|ImGuiKey_KeypadAdd,      CTRLKEY "+Num +"},
    {ACT_ZOOMOUT,   CTRL|ImGuiKey_KeypadSubtract, CTRLKEY "+Num -"},
    {ACT_ZOOMRESET, CTRL|ImGuiKey_Keypad0,        CTRLKEY "+Num 0"},
};

static void dokey(Gui *g, Arena a, i32 id, i32 chord, i32 how)
{
    ImGuiInputFlags flags = ImGuiInputFlags_RouteGlobal;
    flags |= how&KEY_FIELD  ? 0 : ImGuiInputFlags_RouteOverActive;
    if (chord & SUPER) {  // ImGui takes it for typing, and a field would keep it
        flags = ImGuiInputFlags_RouteAlways;
    }
    flags |= how&KEY_REPEAT ? ImGuiInputFlags_Repeat : 0;
    if (chord && ImGui::Shortcut(chord, flags)) {
        act(g, a, id);
    }
}

static void dokeys(Gui *g, Arena a)
{
    for (i32 id = 0; id < ACT_COUNT; id++) {
        Action k = action(g, id);
        dokey(g, a, id, k.chord, k.how);
    }
    for (iz i = 0; i < countof(morekeys); i++) {
        i32 id = morekeys[i].id;
        dokey(g, a, id, morekeys[i].chord, action(g, id).how);
    }
    ImGuiIO &io = ImGui::GetIO();
    g->pinch = io.KeyCtrl ? g->pinch+io.MouseWheel : 0;  // a touchpad's steps are small
    if (g->pinch>=1 || g->pinch<=-1) {
        act(g, a, g->pinch>0 ? ACT_ZOOMIN : ACT_ZOOMOUT);
        g->pinch = 0;
    }
}
