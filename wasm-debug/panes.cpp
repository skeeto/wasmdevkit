// panes.cpp: the window's panes, from the menus to the status bar
//
// Each is drawn from the session as it is, once a frame. What the user does
// in it goes to act (actions.cpp), or to the session for what only a pane
// has. Their scratch is given to them, and is g->frame at first: what took
// that by itself would write over what its caller holds.
//
// This is free and unencumbered software released into the public domain.

static b32 iconbutton(Gui *g, char const *icon, Str tip, u32 color = 0, b32 can = 1)
{
    ImGui::BeginDisabled(!can);
    ImGui::PushStyleColor(ImGuiCol_Text, color && can ? color : g->pal->text);
    b32 r = ImGui::Button(icon, v2(u(g, 28), u(g, 24)));
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    tooltip(tip);
    return r;
}

static f32 textwidth(Str s)
{
    return ImGui::CalcTextSize(s.cdata, s.cdata+s.len).x;
}

static void wholetip(Gui *g, Str s)  // all of what is cut in the last item
{
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(u(g, 700));
        text(s);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// A text in the room that there is, or in less. If it doesn't fit then a std::
// in front goes first, it ends in an ellipsis, and it's whole under the mouse.
static void cell(Gui *g, u32 color, Str s, f32 most = 1e9f)
{
    f32 room = ImGui::GetContentRegionAvail().x;
    room = most<room ? most : room;
    room = room<1 ? 1 : room;
    if (textwidth(s) <= room) {
        textcol(color, s);
        return;
    }
    Str    is   = cuthead(s, startswith(s, "std::") ? 5 : 0);
    ImVec2 size = ImGui::CalcTextSize(is.cdata, is.cdata+is.len);
    ImVec2 p    = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), p, v2(p.x+room, p.y+size.y), p.x+room,
                              is.cdata, is.cdata+is.len, &size);
    ImGui::PopStyleColor();
    ImGui::Dummy(v2(room, size.y));
    wholetip(g, s);
}

static void placecell(Gui *g, Arena a, u32 color, Str s)  // whose line is at its end
{
    f32 room  = ImGui::GetContentRegionAvail().x;
    b32 whole = textwidth(s) <= room;
    Str is    = s;
    for (iz i = 1; i<s.len && textwidth(is)>room; i++) {
        Arena t = a;
        is = (s[i]&0xc0)==0x80 ? is : concat(&t, "\xe2\x80\xa6", cuthead(s, i));
    }
    textcol(color, is);
    if (!whole) {
        wholetip(g, s);
    }
}

static void menuitem(Gui *g, Arena a, i32 id)
{
    Action k = action(g, id);
    if (ImGui::MenuItem(k.name, k.key, k.on, k.can)) {
        act(g, a, id);
    }
}


// Menus
//
// All of them are one table, in which a menu goes from its name to its
// MENU_END, with what is in it between.

enum : i32 {  // what isn't an action, ACT_*
    MENU_BEGIN = -4,
    MENU_END,
    MENU_LINE,
    MENU_RECENT,    // the modules that were open last, each in a row
};

static struct { i32 id = {}; char const *name = {}; } const menus[] = {
    {MENU_BEGIN, "File"},
        {ACT_OPEN},
        {ACT_SOURCE},
        {MENU_BEGIN, "Recent"},
            {MENU_RECENT},
        {MENU_END},
        {MENU_LINE},
        {ACT_EXIT},
    {MENU_END},
    {MENU_BEGIN, "Edit"},
        {ACT_COPY},
        {MENU_LINE},
        {ACT_FIND},
        {ACT_FINDNEXT},
        {ACT_FINDPREV},
        {ACT_GOTO},
        {MENU_LINE},
        {ACT_COMMAND},
    {MENU_END},
    {MENU_BEGIN, "View"},
        {ACT_SWITCH},
        {ACT_SHOWNEXT},
        {ACT_INPUT},
        {MENU_LINE},
        {ACT_FOLLOW},
        {MENU_BEGIN, "Theme"},
            {ACT_SYSTEM},
            {ACT_DARK},
            {ACT_LIGHT},
        {MENU_END},
        {ACT_ZOOMIN},
        {ACT_ZOOMOUT},
        {ACT_ZOOMRESET},
        {MENU_LINE},
        {ACT_LAYOUT},
    {MENU_END},
    {MENU_BEGIN, "Debug"},
        {ACT_GO},
        {ACT_BREAK},
        {ACT_STOP},
        {ACT_RESTART},
        {MENU_LINE},
        {ACT_INTO},
        {ACT_OVER},
        {ACT_OUT},
        {ACT_RUNTO},
        {ACT_BYINSTR},
        {MENU_LINE},
        {ACT_CALL},
        {MENU_LINE},
        {ACT_TOGGLE},
        {ACT_FUNCTION},
        {ACT_ENABLE},
        {ACT_CLEAR},
        {MENU_BEGIN, "Stop at Exceptions"},
            {ACT_UNCAUGHT},
            {ACT_THROWS},
            {ACT_NOTHROWS},
        {MENU_END},
        {MENU_LINE},
        {ACT_WATCH},
        {ACT_HEX},
    {MENU_END},
    {MENU_BEGIN, "Help"},
        {ACT_KEYS},
        {ACT_ABOUT},
    {MENU_END},
    {MENU_END},
};

static b32 menucan(Gui *g, iz i)  // whether there's anything to choose in the one at i
{
    b32 can   = 0;
    i32 depth = 0;
    do {
        i32 id = menus[i++].id;
        depth += id==MENU_BEGIN ? 1 : id==MENU_END ? -1 : 0;
        can   |= id==MENU_RECENT ? g->s->recent.len>0 : id>=0 && action(g, id).can;
    } while (depth);
    return can;
}

static void drawrecent(Gui *g, Arena a)
{
    for (iz i = 0; i < g->s->recent.len; i++) {
        Arena t = a;
        if (ImGui::MenuItem(cstr(&t, g->s->recent[i]))) {
            sessionchoose(g->s, g->s->recent[i]);
            break;
        }
    }
}

// Draw the rows from i to the end of the menu that they are in, unless it's
// closed. Returns the row after them.
static iz drawmenu(Gui *g, Arena a, iz i, b32 open)
{
    while (menus[i].id != MENU_END) {
        i32 id = menus[i++].id;
        if (id == MENU_BEGIN) {
            b32 in = open && ImGui::BeginMenu(menus[i-1].name, menucan(g, i-1));
            i = drawmenu(g, a, i, in);
            if (in) {
                ImGui::EndMenu();
            }
        } else if (open && id==MENU_LINE) {
            ImGui::Separator();
        } else if (open && id==MENU_RECENT) {
            drawrecent(g, a);
        } else if (open) {
            menuitem(g, a, id);
        }
    }
    return i + 1;
}

static void drawmenus(Gui *g, Arena a)
{
    if (os_guimenus(g->os)) {
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(u(g, 7), u(g, 5)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    b32 on = ImGui::BeginMainMenuBar();
    ImGui::PopStyleVar();
    if (on) {
        drawmenu(g, a, 0, 1);
        ImGui::EndMainMenuBar();
    }
    ImGui::PopStyleVar();
}

// A choice in a menu that isn't drawn here is for the next frame: an action,
// or from ACT_COUNT on, one of the modules that were open last.
static void gui_choose(Gui *g, i32 what)
{
    g->chosen = what + 1;
    schedinput(&g->sched);
}

static void dochosen(Gui *g, Arena a)
{
    i32 what = g->chosen - 1;
    g->chosen = 0;
    if (what>=ACT_COUNT && what-ACT_COUNT<g->s->recent.len) {
        sessionchoose(g->s, g->s->recent[what-ACT_COUNT]);
    } else if (what>=0 && what<ACT_COUNT) {
        act(g, a, what);
    }
}


// Bars

static b32 beginbar(char const *name, ImGuiDir dir, f32 height,
                    ImGuiWindowFlags more = ImGuiWindowFlags_NoNavInputs)
{
    more |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavFocus |
            ImGuiWindowFlags_NoFocusOnAppearing;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    b32 r = ImGui::BeginViewportSideBar(name, ImGui::GetMainViewport(), dir, height, more);
    ImGui::PopStyleVar();
    return r;
}

// A bar has the keyboard only as long as a field in it is edited: after a
// click elsewhere on it, or Escape in the field, that is the code's again.
static void endbar(Gui *g)
{
    enum : i32 { ENOUGH = 3 };  // frames, as a field takes some to become active
    if (ImGui::IsWindowFocused() && !ImGui::IsAnyItemActive()) {
        scheddirty(&g->sched);
        g->barred++;
        if (g->barred > ENOUGH) {
            refocus(g);
        }
    } else if (ImGui::IsWindowFocused() || g->barred>ENOUGH) {
        g->barred = 0;
    }
    ImGui::End();
}

// A field for text, and a check box, with an edge to tell them from what is
// around them. A field's shows that it has the keyboard.
static b32 field(Gui *g, char const *id, char const *hint, char *s, iz cap,
                 ImGuiInputTextFlags flags)
{
    b32 has = ImGui::GetActiveID() == ImGui::GetID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, has ? 1.5f*g->scale : g->scale);
    ImGui::PushStyleColor(ImGuiCol_Border, has ? g->pal->accent : g->pal->edge);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, 0);
    flags |= ImGuiInputTextFlags_EnterReturnsTrue;
    b32 r = ImGui::InputTextWithHint(id, hint, s, (uz)cap, flags);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
    return r;
}

static b32 checkbox(Gui *g, char const *label, bool *on)
{
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, g->scale);
    ImGui::PushStyleColor(ImGuiCol_Border, g->pal->edge);
    b32 r = ImGui::Checkbox(label, on);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    return r;
}

// A click there leaves the keyboard with the code.
static void toolbutton(Gui *g, Arena a, i32 id, char const *icon, u32 color, Str more = {})
{
    Action k = action(g, id);
    Buf    tip(&a, 128);
    print(&tip, strof(k.name));
    print(&tip, " (");
    print(&tip, strof(k.key));
    print(&tip, ")");
    print(&tip, more);
    if (iconbutton(g, icon, finish(&tip), color, k.can)) {
        act(g, a, id);
        refocus(g);
    }
    ImGui::SameLine();
}

static b32 choice(Gui *g, char const *label, b32 on, Str tip)  // one of some: 1 if it's taken
{
    if (on) {
        ImGui::PushStyleColor(ImGuiCol_Button, g->pal->btnon);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, g->pal->btnon);
    }
    b32 r = ImGui::Button(label, v2(0, u(g, 24)));
    if (on) {
        ImGui::PopStyleColor(2);
    }
    tooltip(tip);
    return r;
}

static void toolchoice(Gui *g, char const *label, b32 instr, Str tip)  // of a step's kind
{
    if (choice(g, label, !g->byinstr==!instr, tip)) {
        g->byinstr = instr;
        refocus(g);
    }
    ImGui::SameLine();
}

static void toolgap(Gui *g)
{
    ImGui::SameLine(0, u(g, 6));
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(v2(p.x, p.y+u(g, 4)), v2(p.x, p.y+u(g, 20)),
                                        g->pal->border, u(g, 1));
    ImGui::SameLine(0, u(g, 13));
}

static void drawcommand(Gui *g)  // its field
{
    Session *s = g->s;
    if (g->cmdfocus) {
        ImGui::SetKeyboardFocusHere();
        g->cmdfocus = 0;
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    pushmono(g);
    b32 enter = field(g, "##command", "[OPTION]... FILE.wasm [ARG]... [<FILE]", g->command,
                      countof(g->command), 0);
    ImGui::PopFont();
    g->commandid = ImGui::GetItemID();
    if (ImGui::IsItemDeactivatedAfterEdit() || enter) {
        commit(g);
    }
    if (enter) {
        i32 at    = sessionstate(s);
        b32 other = !s->mod || !equalfold(s->mod->path, s->cmd.path);
        if (other && (at==AT_READY || at==AT_NOTHING || at==AT_LOADING)) {
            sessionopen(s);  // while what runs goes on, until the user starts another
        }
        refocus(g);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 8), u(g, 6)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,   v2(u(g, 8), u(g, 5)));
    if (ImGui::BeginItemTooltip()) {
        text("What Go and Restart run, as a command for wasm-run:");
        pushmono(g);
        textcol(g->pal->dim, "-d HOST[::GUEST]  mount directory HOST at GUEST, read-write\n"
                             "-r HOST[::GUEST]  the same, read-only\n"
                             "-e NAME[=VALUE]   set a variable, or pass the host's NAME\n"
                             "-E                pass the host's whole environment\n"
                             "-p N              memory cap in 64 KiB pages, at least 1\n"
                             "-s N              value stack bytes, at least 8 (1 MiB)\n"
                             "-R N              store region in MiB\n"
                             "<FILE             standard input");
        ImGui::PopFont();
        text("Without a _start, the first ARG names an export, and the others are its\n"
             "arguments: numbers, or text, @FILE or [N] zeros, which go in its memory.");
        ImGui::Spacing();
        textcol(g->pal->dim, "It runs in");
        ImGui::SameLine(0, u(g, 6));
        text(s->cmd.folder);
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(2);
}

static void drawtoolbar(Gui *g, Arena a)
{
    Palette *pal = g->pal;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, pal->menubar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 8), u(g, 3)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, v2(u(g, 2), 0));
    if (beginbar("##toolbar", ImGuiDir_Up, u(g, 31))) {
        toolbutton(g, a, ACT_GO,      ICON_CONTINUE, pal->green);
        toolbutton(g, a, ACT_BREAK,   ICON_PAUSE,    pal->accent);
        toolbutton(g, a, ACT_STOP,    ICON_STOP,     pal->red);
        toolbutton(g, a, ACT_RESTART, ICON_RESTART,  pal->green,
                   "\nLoads the module again if it was rebuilt");
        toolgap(g);
        toolbutton(g, a, ACT_OVER, ICON_STEPOVER, pal->accent);
        toolbutton(g, a, ACT_INTO, ICON_STEPINTO, pal->accent);
        toolbutton(g, a, ACT_OUT,  ICON_STEPOUT,  pal->accent);
        toolgap(g);
        toolchoice(g, "Line",        0, "Step by line. Going to a source selects this");
        toolchoice(g, "Instruction", 1, "Step by instruction. Going to Disassembly selects this");
        toolgap(g);
        drawcommand(g);
    }
    endbar(g);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

static Str saystop(Session *s, Arena *a)  // why it's paused
{
    switch (s->stop.halt) {
    case HALT_BREAK: return s->stop.once ? Str("Paused") : Str("Paused at a breakpoint");
    case HALT_THROW:
    case HALT_TRAP:  return concat(a, "It ", s->stop.did);
    case HALT_PAUSE: return sessionguest(s).why==STOP_WAIT
                          ? Str("Paused while waiting in a system call") : Str("Paused");
    case HALT_IMPORT: {
        Buf b(a, 128);
        print(&b, "Paused: nothing defines ");
        printimport(&b, swashm_importinfo(s->mod->dbg.module, sessionguest(s).import));
        return finish(&b);
    }
    }
    return "Paused";
}

static Str saystate(Session *s, Arena *a)
{
    i32 waits = sessionguest(s).waits;
    switch (sessionstate(s)) {
    case AT_LOADING: return concat(a, concat(a, "Loading ", basename(s->loader.path)), " ...");
    case AT_ENDING:  return "Stopping: waiting for a system call to return ...";
    case AT_STOPPED: return saystop(s, a);
    case AT_READY:   return s->result.len ? s->result : Str("Ready");
    case AT_NOTHING: return "No module";
    }
    return s->pausing        ? Str("Pausing at its next instruction")
         : waits==WAIT_INPUT ? Str("Running: waiting for input")
         : waits==WAIT_SLEEP ? Str("Running: sleeping") : Str("Running");
}

static void drawstatus(Gui *g, Arena a)
{
    static Str const dot = "  \xc2\xb7  ";
    Palette *pal  = g->pal;
    Session *s    = g->s;
    b32      held = sessionstate(s) == AT_STOPPED;
    u32      color = held ? pal->statustext : pal->text;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, held ? pal->statusstop : pal->status);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 10), u(g, 3)));
    if (beginbar("##status", ImGuiDir_Down, u(g, 22))) {
        Buf b(&a, 256);
        print(&b, saystate(s, &a));
        if (held && s->stop.frames.len) {
            DbgFrame *f = &s->stop.frames[s->stop.first];
            print(&b, dot);
            printframe(&b, s, f);
            if (f->file>=0 && f->at>0) {
                print(&b, dot);
                printplace(&b, {}, 0, f->at);
            }
        }
        cell(g, color, finish(&b));

        Str say = s->mod ? s->mod->nolines : Str{};
        if (say.len) {
            Str what = s->mod->dbg.places.len ? Str("No variables: ") : "No source: ";
            say = concat(&a, what, say);
            f32 w = ImGui::CalcTextSize(say.cdata, say.cdata+say.len).x;
            f32 x = ImGui::GetWindowWidth() - w - u(g, 12);
            if (x > ImGui::GetItemRectSize().x + u(g, 30)) {
                ImGui::SameLine(x);
                textcol(color, say);
            }
        }
    }
    endbar(g);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

// What the user is to be told, until they do something else.
static void drawnotice(Gui *g)
{
    Str s = g->s->notice;
    if (!s.len) {
        return;
    }
    f32 wrap = ImGui::GetMainViewport()->WorkSize.x - u(g, 60);
    f32 h    = ImGui::CalcTextSize(s.cdata, s.cdata+s.len, 0, wrap).y;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, g->pal->frameactive);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 10), u(g, 5)));
    if (beginbar("##notice", ImGuiDir_Up, h + u(g, 12))) {
        ImGui::PushTextWrapPos(wrap);
        text(s);
        ImGui::PopTextWrapPos();
        ImGui::SameLine(ImGui::GetWindowWidth() - u(g, 38));
        ImGui::SetCursorPosY(u(g, 1));
        if (iconbutton(g, ICON_CLOSE, "Close")) {
            g->s->notice = {};
        }
    }
    endbar(g);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

// The fields for what an import is to return. 1 if Enter was pressed in one.
static b32 drawanswers(Gui *g, swashm_Signature sig, i32 n)
{
    b32 enter = 0;
    b32 none  = 1;  // no field
    b32 focus = g->askfocus == 1;
    if (g->askfocus) {
        g->askfocus--;
        scheddirty(&g->sched);
    }
    ImGui::PushID((i32)g->asked);  // others than at the last stop, though one is edited
    for (i32 i = 0; i < n; i++) {
        swashm_Type t = sig.results[i];
        if (!isnumber(t)) {
            continue;  // it's null, or zero
        }
        b32 ok = parsenumber(trim(strof(g->answers[i])), t).ok;
        none = 0;
        if (focus) {
            ImGui::SetKeyboardFocusHere();
            focus = 0;
        }
        ImGui::PushID(i);
        ImGui::SetNextItemWidth(u(g, 90));
        ImGui::PushStyleColor(ImGuiCol_Text, ok ? g->pal->text : g->pal->red);
        pushmono(g);
        b32 now = field(g, "##value", 0, g->answers[i], countof(g->answers[i]),
                        ImGuiInputTextFlags_AutoSelectAll);
        enter |= now;
        if (now && !ok) {
            ImGui::SetKeyboardFocusHere(-1);  // to correct it
        }
        ImGui::PopFont();
        ImGui::PopStyleColor();
        tooltip(typenameof(t));
        ImGui::PopID();
        ImGui::SameLine();
    }
    ImGui::PopID();
    return enter || (none && ImGui::Shortcut(ImGuiKey_Enter, ImGuiInputFlags_RouteGlobal));
}

// Text in the code's font, cut to so many pixels, but whole under the mouse.
static void cuttext(Gui *g, Arena scratch, Str s, f32 room)
{
    f32 one  = ImGui::CalcTextSize("0").x;  // of any character
    iz  most = room>4*one ? (iz)(room/one) : 4;
    Str is   = s.len>most ? concat(&scratch, utf8head(s, most-3), "...") : s;
    text(is);
    if (is.len!=s.len && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(u(g, 700));
        text(s);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

static void drawanswer(Gui *g, Arena a)  // to a call of an import that nothing defines
{
    Session *s      = g->s;
    i32      import = sessionasks(s);
    if (import < 0) {
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, g->pal->frameactive);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 10), u(g, 4)));
    if (beginbar("##answer", ImGuiDir_Up, u(g, 34), 0)) {
        Results          r    = resultsof(s->mod, import, answerof(g, &a));
        GuestStatus      st   = sessionguest(s);
        swashm_Port      port = swashm_importinfo(s->mod->dbg.module, import);
        swashm_Signature sig  = port.type.sig;
        Buf b(&a, 256);
        printimport(&b, port);
        print(&b, "(");
        printvals(&b, st.args, st.nargs, 1);
        print(&b, sig.nparams>st.nargs ? Str(", ...)") : Str(")"));
        ImGui::AlignTextToFramePadding();
        pushmono(g);
        cuttext(g, a, finish(&b), ImGui::GetContentRegionAvail().x/2);
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        text("isn't defined. Let it return");
        ImGui::SameLine();
        b32 enter = drawanswers(g, sig, r.n);
        checkbox(g, "every time", &g->always);
        tooltip("At its later calls too, without a stop. The Breakpoints pane lists these");
        ImGui::SameLine();
        ImGui::BeginDisabled(!r.ok);
        ImGui::PushStyleColor(ImGuiCol_Button, g->pal->frame);
        if (ImGui::Button("Go On", v2(0, u(g, 24))) || enter) {
            goon(g, a, s->how);
        }
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        tooltip("Finish the step under way, else continue (Enter)");
    }
    endbar(g);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}


// The panes' places

// ImGui has the sources in the middle take all that the window gains, or
// lose all that it loses. This shares it out among the panes instead.
static void sharespace(Gui *g, ImGuiID dock)
{
    ImVec2        now   = ImGui::GetMainViewport()->Size;
    ImVec2        was   = g->size;
    ImGuiStorage *nodes = &GImGui->DockContext.Nodes;
    if (now.x<=0 || now.y<=0) {
        return;
    }
    g->size = now;
    if (was.x<=0 || (was.x==now.x && was.y==now.y)) {
        return;
    }
    for (i32 i = 0; i < nodes->Data.Size; i++) {
        ImGuiDockNode *n = (ImGuiDockNode *)nodes->Data[i].val_p;
        if (n && ImGui::DockNodeGetRootNode(n)->ID==dock) {
            n->SizeRef.x *= now.x/was.x;
            n->SizeRef.y *= now.y/was.y;
        }
    }
}

static void drawlayout(Gui *g, ImGuiID dock)  // the panes' first places
{
    if (!g->relayout) {
        return;
    }
    g->relayout = 0;
    ImGui::DockBuilderRemoveNode(dock);
    ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dock, ImGui::GetMainViewport()->WorkSize);
    ImGuiID top, low, src, dis, vars, rest, stack, con;
    ImGui::DockBuilderSplitNode(dock, ImGuiDir_Down,  0.34f, &low,  &top);
    ImGui::DockBuilderSplitNode(top,  ImGuiDir_Right, 0.44f, &dis,  &src);
    ImGui::DockBuilderSplitNode(low,  ImGuiDir_Left,  0.36f, &vars, &rest);
    ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, 0.48f, &con,  &stack);
    ImGui::DockBuilderDockWindow("Disassembly", dis);
    ImGui::DockBuilderDockWindow("Locals",      vars);
    ImGui::DockBuilderDockWindow("Globals",     vars);
    ImGui::DockBuilderDockWindow("Watch",       vars);
    ImGui::DockBuilderDockWindow("Call Stack",  stack);
    ImGui::DockBuilderDockWindow("Breakpoints", stack);
    ImGui::DockBuilderDockWindow("Exceptions",  stack);
    ImGui::DockBuilderDockWindow("Console",     con);
    ImGui::DockBuilderFinish(dock);
    for (iz i = 0; i < g->views.len; i++) {
        g->views[i]->docked = 0;
    }
    savesoon(g);
}


// Code

static void findbar(Gui *g, Arena scratch, Listing *l, b32 on)  // a row above a view's
{
    if (!on) {
        l->find = {};
        return;
    }
    l->find = strof(g->find);
    ImVec2 at = ImGui::GetCursorPos();
    ImGui::SetCursorPos(v2(at.x + u(g, 6), at.y + u(g, 4)));
    if (g->findfocus) {
        ImGui::SetKeyboardFocusHere();
        g->findfocus = 0;
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - u(g, 112));
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_AutoSelectAll;
    char *was = cstr(&scratch, strof(g->find));
    ImGui::PushStyleColor(ImGuiCol_Text, g->nomatch ? g->pal->red : g->pal->text);
    b32 enter = field(g, "##pat", "Find", g->find, countof(g->find), flags);
    ImGui::PopStyleColor();
    g->nomatch &= !ImGui::IsItemEdited();
    if (enter) {
        findnext(g, scratch, ImGui::GetIO().KeyShift ? -1 : +1);
        ImGui::SetKeyboardFocusHere(-1);
    }
    b32 esc = ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (esc) {
        setfield(g->find, countof(g->find), strof(was));  // as typed, for F3
    }
    ImGui::SameLine(0, u(g, 2));
    if (iconbutton(g, ICON_UP, MACKEYS ? Str("Previous (Cmd+Shift+G)") : "Previous (Shift+F3)")) {
        findnext(g, scratch, -1);
    }
    ImGui::SameLine(0, u(g, 2));
    if (iconbutton(g, ICON_DOWN, MACKEYS ? Str("Next (Cmd+G)") : "Next (F3)")) {
        findnext(g, scratch, +1);
    }
    ImGui::SameLine(0, u(g, 2));
    if (iconbutton(g, ICON_CLOSE, "Close (Esc)") || esc) {
        g->finding = 0;
        refocus(g);
    }
}

static void rowmenu(Gui *g, Arena a, Listing *l)
{
    if (l->menu) {
        ImGui::OpenPopup("##rowmenu");
        Str text = l->row(l->ctx, &a, l->hover ? l->hover-1 : l->cur).text;
        g->menuexpr = l->hover && l->hoveroff>=0 && l!=&g->dis
                    ? clone(&g->perm, exprat(l, text, l->hover-1, l->hoveroff)) : Str{};
    }
    if (ImGui::BeginPopup("##rowmenu")) {
        menuitem(g, a, ACT_SWITCH);
        ImGui::Separator();
        if (l!=&g->dis && g->menuexpr.len) {
            enum : iz { MOST = 40 };
            Str is = utf8head(g->menuexpr, MOST);
            Buf b(&a, 128);
            print(&b, "Add ");
            print(&b, is);
            print(&b, is.len<g->menuexpr.len ? Str("... to Watch") : Str(" to Watch"));
            print(&b, "###watch");
            if (ImGui::MenuItem(cstr(&a, finish(&b)), "Shift+F9")) {
                showwatch(g, g->menuexpr);
            }
            ImGui::Separator();
        }
        menuitem(g, a, ACT_TOGGLE);
        menuitem(g, a, ACT_ENABLE);
        menuitem(g, a, ACT_RUNTO);
        ImGui::Separator();
        menuitem(g, a, ACT_COPY);
        ImGui::EndPopup();
    }
}

static Slice<ListMark> srcruler(Gui *g, Arena *a, i32 file)
{
    Slice<ListMark> r = {};
    Session        *s = g->s;
    for (iz i = 0; i < s->breaks.len; i++) {
        Break *b = &s->breaks[i];
        if (b->path.data && b->file==file && !b->off) {
            r = push(a, r, ListMark{breakline(b)-1, g->pal->red});
        }
    }
    if (g->lead!=LEAD_SRC && g->linkfile==file) {
        r = push(a, r, ListMark{g->linkline-1, g->pal->accent});
    }
    if (s->stop.halt && s->stop.frames.len && s->stop.frames[0].file==file) {
        r = push(a, r, ListMark{s->stop.frames[0].line-1, g->pal->amber});
    }
    return r;
}

static Slice<ListMark> disruler(Gui *g, Arena *a)
{
    Slice<ListMark> r = {};
    Session        *s = g->s;
    Module         *m = module(g);
    for (iz i = 0; i < s->breaks.len; i++) {
        if (s->breaks[i].at && !s->breaks[i].off) {
            r = push(a, r, ListMark{coderow(m, s->breaks[i].at), g->pal->red});
        }
    }
    for (iz i = 0; g->lead!=LEAD_DIS && i<g->links.len; i++) {
        r = push(a, r, ListMark{coderow(m, g->links[i].lo), g->pal->accent});
    }
    iz k = 0;
    for (; k<s->stop.frames.len && s->stop.frames[k].at<=0; k++) {}  // the host's
    if (s->stop.halt && k<s->stop.frames.len) {
        i64 at = s->stop.frames[k].at;
        r = push(a, r, ListMark{coderow(m, at), g->pal->amber});
    }
    return r;
}

static void hovervalue(Gui *g, Arena scratch, Listing *l)  // of what is under the mouse
{
    enum : i64 { REST_US = 150000 };  // before it shows, once the mouse rests at all
    Session *s  = g->s;
    Hover   *h  = &g->hover;
    ImVec2   by = ImGui::GetIO().MouseDelta;
    h->moved = (h->seen==s->stop.n && h->moved) || by.x!=0 || by.y!=0;
    h->seen  = s->stop.n;
    if (!l->hover || l->hoveroff<0 || !h->moved || sessionstate(s)!=AT_STOPPED ||
            !ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows |
                                    ImGuiHoveredFlags_Stationary)) {
        return;
    }
    Str row  = l->row(l->ctx, &scratch, l->hover-1).text;
    Str path = exprat(l, row, l->hover-1, l->hoveroff);
    if (!path.len) {
        h->name = {};
        return;
    } else if (h->name != path) {
        h->name  = path;  // the row's text stays, as long as this is only compared
        h->since = g->sched.now;
    }
    if (g->sched.now < h->since+REST_US) {
        schedat(&g->sched, h->since+REST_US, DUE_HOVER);
        return;
    }
    if (h->stop!=s->stop.n || h->frame!=s->stop.frame || h->edits!=s->edits || h->path!=path) {
        h->mem   = newarena(g->hovermem);
        h->stop  = s->stop.n;
        h->frame = s->stop.frame;
        h->edits = s->edits;
        h->path  = clone(&h->mem, path);
        h->rows  = sessioneval(s, &h->mem, h->path);
    }
    DwRow *r = h->rows.len ? &h->rows[0] : 0;
    if (r && (r->type.len || r->value.len) && ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(u(g, 700));
        pushmono(g);
        text(r->name);
        ImGui::SameLine(0, 0);
        text(" = ");
        ImGui::SameLine(0, 0);
        textcol(r->why.len ? g->pal->dim : g->pal->hl[HL_NUMBER], rowvalue(r));
        textcol(g->pal->dim, r->type);
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

static b32 selecttab(char const *title)  // of a docked window. 0 if it has none yet
{
    ImGuiWindow *w = ImGui::FindWindowByName(title);
    b32          r = w && w->DockNode && w->DockNode->TabBar;
    if (r) {
        w->DockNode->TabBar->NextSelectedTabId = w->TabId;
    }
    return r;
}

// Bring a source to the front, by its next frame if its window is new. The
// keyboard comes along if it's to, or if another source has it, but otherwise
// stays: with the disassembly, say, as the user steps there. (A dock node
// would also select the tab of the window with the focus, over this.)
static void showtab(Gui *g, View *v, char const *title)
{
    b32 focus = v->focus;
    for (iz i = 0; i < g->views.len; i++) {
        focus |= g->views[i]->list.focused;
    }
    if (focus) {
        ImGui::SetNextWindowFocus();
    }
    ImGuiWindow *w = ImGui::FindWindowByName(title);
    v->front = !w || !w->WasActive || !selecttab(title);
    v->focus = 0;
}

static void closesource(Gui *g, View *v)
{
    b32 any = 0;
    v->open = v->docked = v->list.focused = 0;
    g->front = g->front==v ? 0 : g->front;
    for (iz i = 0; i < g->views.len; i++) {
        any |= g->views[i]->open;
    }
    if (!any) {
        focusview(g, 0);
    }
}

// The name of a source's tab: its file's, after its folder's if there is
// another with that.
static Str tabname(Gui *g, Arena *a, View *v)
{
    Str name = basename(v->path);
    for (iz i = 0; i < g->views.len; i++) {
        View *w = g->views[i];
        if (w!=v && w->open && equalfold(basename(w->path), name)) {
            return join(a, basename(parentof(v->path)), name);
        }
    }
    return name;
}

static void drawsource(Gui *g, Arena a, iz i, ImGuiDockNode *mid)
{
    View *v = g->views[i];
    if (!v->open) {
        return;
    } else if (v->file < 0) {
        closesource(g, v);
        return;
    }
    if (!v->docked && mid) {
        ImGui::SetNextWindowDockID(mid->ID, ImGuiCond_Always);
        v->docked = 1;
    }
    Source *s    = sourceof(g, a, v->file);
    Str     name = tabname(g, &a, v);
    Buf     b(&a, 64);
    print(&b, name);
    print(&b, s->newer ? Str(" (newer)") : Str{});
    printsrcid(&b, v);
    char *title = cstr(&a, finish(&b));
    if (v->front) {
        showtab(g, v, title);
    }
    bool open = 1;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    b32 on = ImGui::Begin(title, &open, ImGuiWindowFlags_NoCollapse |
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoFocusOnAppearing |
                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleVar();
    if (ImGui::BeginItemTooltip()) {
        text(s->path);
        if (s->newer) {
            textcol(g->pal->dim, "It was changed after the module was built, so lines may be off.");
        }
        ImGui::EndTooltip();
    }
    Listing *l = &v->list;
    l->focused = 0;
    if (on) {
        if (!g->front) {  // the one before was closed
            g->front = v;
            v->front = v->focus = g->view == LEAD_SRC;
        }
        listrows(l, sourcelines(s));
        l->labelw = 4;
        for (i64 n = l->nrows; n >= 10000; n /= 10) {
            l->labelw++;
        }
        l->ruler = srcruler(g, &a, v->file);
        findbar(g, a, l, g->finding==LEAD_SRC && g->front==v);
        pushmono(g);
        i64 was = l->cur;
        drawlisting(g->pal, a, l, g->scale);
        ImGui::PopFont();
        hovervalue(g, a, l);
        if (l->focused) {
            g->front = v;
            g->last  = l;
            enterview(g, LEAD_SRC);
        }
        if (l->toggle) {
            breaktoggle(g->s, {v->file, (i32)l->toggle, 0});
        }
        if (l->moved && (l->cur!=was || g->lead!=LEAD_SRC)) {
            lead(g, a, v);
        }
        rowmenu(g, a, l);
    }
    ImGui::End();
    if (!open) {
        closesource(g, v);
    }
}

static void drawdisasm(Gui *g, Arena a)
{
    if (g->disfocus) {
        g->disfocus = 0;
        ImGui::SetNextWindowFocus();
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    b32 on = ImGui::Begin("Disassembly", 0, ImGuiWindowFlags_NoCollapse |
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleVar();
    Module  *m = module(g);
    Listing *l = &g->dis;
    l->focused = 0;
    if (on && m) {
        i32 digits = hexdigits((u64)m->dbg.wasm.len);
        listrows(l, m->rows.len);
        l->labelw = digits>6 ? digits : 6;
        l->ruler  = disruler(g, &a);
        findbar(g, a, l, g->finding==LEAD_DIS);
        pushmono(g);
        i64 was = l->cur;
        drawlisting(g->pal, a, l, g->scale);
        ImGui::PopFont();
        if (l->focused) {
            g->last = l;
            enterview(g, LEAD_DIS);
        }
        if (l->toggle && m->rows[l->toggle-1].kind==CODE_INSN) {
            breaktoggle(g->s, {-1, 0, m->rows[l->toggle-1].at});
        }
        if (l->moved && (l->cur!=was || g->lead!=LEAD_DIS)) {
            lead(g, a, 0);
        }
        rowmenu(g, a, l);
    }
    ImGui::End();
}


// Lists

static ImGuiTableFlags const tableflags = ImGuiTableFlags_SizingStretchProp |
                                          ImGuiTableFlags_Resizable |
                                          ImGuiTableFlags_BordersInnerV |
                                          ImGuiTableFlags_ScrollY;

// The context menu of a table's row, which has another font and color.
static b32 beginrowmenu(Gui *g)
{
    if (!ImGui::BeginPopupContextItem("##menu")) {
        return 0;
    }
    ImGui::PushFont(ImGui::GetDefaultFont(), UI_SIZE);
    ImGui::PushStyleColor(ImGuiCol_Text, g->pal->text);
    return 1;
}

static void endrowmenu()
{
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::EndPopup();
}

static void drawmore(Gui *g, i32 kind, DwRow *r)  // the row for those that aren't shown
{
    if (!r->path.data) {
        textcol(g->pal->dim, "More than fits here");
        return;
    }
    f32 in = ImGui::GetTreeNodeToLabelSpacing();  // as the rows that it goes on
    ImGui::Indent(in);
    if (ImGui::SmallButton("More...")) {
        iz most = sessionopened(g->s, kind, r->path);
        sessionexpand(g->s, kind, r->path, most + 4*DW_LEVEL);
    }
    ImGui::Unindent(in);
}

static void emptytext(Gui *g, Str s)  // what a pane is for, that has nothing yet
{
    ImGui::PushTextWrapPos(0);
    textcol(g->pal->dim, s);
    ImGui::PopTextWrapPos();
}

// A row of a list to select. If it's cut, it shows whole under the mouse.
static b32 rowitem(Gui *g, char *name, b32 on, ImGuiSelectableFlags flags)
{
    f32 room = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, on ? g->pal->rowpress : g->pal->rowhover);
    b32 r = ImGui::Selectable(name, on, flags|ImGuiSelectableFlags_SpanAllColumns);
    ImGui::PopStyleColor();
    f32 wide = ImGui::CalcTextSize(name, 0, 1).x;
    f32 x    = ImGui::GetIO().MousePos.x - ImGui::GetCursorScreenPos().x;
    if (wide>room && x<room && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(u(g, 700));
        ImGui::TextUnformatted(name, ImGui::FindRenderedTextEnd(name));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    return r;
}

static void copystr(Gui *g, Arena a, Str s)
{
    ImGui::SetClipboardText(cstr(&a, s));
}

static b32 copies()  // the pane at hand is to, by the key
{
    return ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_C, ImGuiInputFlags_RouteFocused);
}

// Whether what is left of the last stop has to look like it: not at once as
// the program goes on, so that a step changes no more than it has to.
static b32 outdated(Gui *g)
{
    enum : i64 { SOON_US = 250000 };
    i64 when = g->s->stop.since + SOON_US;
    b32 runs = sessionstate(g->s) == AT_RUNNING;
    if (runs && g->sched.now<when) {
        schedat(&g->sched, when, DUE_APP);
    }
    return runs && g->sched.now>=when;
}

static void varmenu(Gui *g, Arena a, i32 kind, DwRow *r)  // the context menu of the last item
{
    if (!beginrowmenu(g)) {
        return;
    }
    Session *s = g->s;
    if (ImGui::MenuItem("Copy Value", CTRLKEY "+C", false, rowvalue(r).len>0)) {
        copystr(g, a, rowvalue(r));
    }
    if (ImGui::MenuItem("Copy Name")) {
        copystr(g, a, r->path.data ? r->path : r->name);
    }
    ImGui::Separator();
    if ((kind!=VARS_WATCHES || r->depth) &&
            ImGui::MenuItem("Add to Watch", 0, false, r->path.data!=0)) {
        showwatch(g, r->path);
    }
    if (kind==VARS_WATCHES && ImGui::MenuItem("Remove Watch", "Delete")) {
        watchremove(s, r->entry);
    }
    if (kind==VARS_WATCHES && ImGui::MenuItem("Remove All Watches")) {
        watchesclear(s);
    }
    ImGui::Separator();
    menuitem(g, a, ACT_HEX);
    endrowmenu();
}

// A row's name, or its place, with an arrow if there is something within.
static void drawnode(Gui *g, i32 kind, DwRow *r, char const *name, ImGuiTreeNodeFlags f)
{
    f |= ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_FramePadding |
         ImGuiTreeNodeFlags_NoTreePushOnOpen;
    f |= r->kids ? ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick
                 : ImGuiTreeNodeFlags_Leaf;
    ImGuiID at = ImGui::IsWindowFocused() ? GImGui->NavId : 0;
    b32     on = at && (at==ImGui::GetID("##row") || at==ImGui::GetID("##text"));
    f |= on ? ImGuiTreeNodeFlags_Selected : 0;  // what the keys are for
    ImGui::SetNextItemOpen(r->open);
    b32 open = ImGui::TreeNodeEx("##row", f, "%s", name);
    if (r->kids && open!=!!r->open) {
        sessionexpand(g->s, kind, r->path, open ? (iz)DW_LEVEL : 0);
    }
}

// The name of a watch is a field, to have it be another. Without a name it's
// gone. The field of the last row, which is of no watch, is for one more.
static void drawwatchname(Gui *g, Arena a, DwRow *r, iz i)
{
    Session *s    = g->s;
    Watch   *w    = watchof(s, r->entry);  // null too if it's gone since
    iz       cap  = 1 << 12;
    char    *text = alloc<char>(&a, cap);
    i32     *sel  = &g->varsel[VARS_WATCHES];
    setfield(text, cap, w ? w->text : r->name);
    drawnode(g, VARS_WATCHES, r, "", ImGuiTreeNodeFlags_AllowOverlap);
    *sel = ImGui::IsItemFocused() ? (i32)i+1 : *sel;
    if (g->watchnext == i+1) {
        g->watchnext = 0;
        ImGui::FocusItem();
    }
    if (w) {
        ImGui::OpenPopupOnItemClick("##menu");  // which is drawn below
    }
    ImGui::SameLine(0, 0);
    if (!r->entry && g->watchfocus) {
        ImGui::SetKeyboardFocusHere();
        g->watchfocus = 0;
    }
    b32 has = ImGui::GetActiveID() == ImGui::GetID("##text");
    ImGui::PushStyleColor(ImGuiCol_FrameBg, has ? g->pal->frame : 0);
    ImGui::SetNextItemWidth(-1);
    b32 enter = ImGui::InputTextWithHint("##text", r->entry ? "" : "Add a watch", text,
                                         (uz)cap, ImGuiInputTextFlags_EnterReturnsTrue);
    b32 done  = ImGui::IsItemDeactivatedAfterEdit() || enter;
    ImGui::PopStyleColor();
    *sel = ImGui::IsItemFocused() ? (i32)i+1 : *sel;
    if (w) {
        varmenu(g, a, VARS_WATCHES, r);
    }
    if (done && w) {
        watchset(s, w->id, strof(text));
        g->watchnext = enter ? (i32)i+1 : g->watchnext;  // it has another id now
    } else if (done && !r->entry && watchadd(s, strof(text)) && enter) {
        g->watchfocus = 1;  // for the next
    }
}

static void drawvar(Gui *g, Arena a, i32 kind, VarRows *v, iz i)
{
    Palette *pal = g->pal;
    DwRow    add = {};
    DwRow   *r   = i<v->rows.len ? &v->rows[i] : &add;
    b32      top = kind==VARS_WATCHES && !r->depth && !r->more;
    f32      in  = (f32)r->depth*u(g, 16) + 1;
    i32      own = r->path.data ? (i32)((hash(r->path)>>33) + (u64)r->entry) : (i32)i;
    ImGui::PushID(top ? -1-r->entry : own);  // its own, whatever is above it
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::Indent(in);
    if (r->more) {
        drawmore(g, kind, r);
    } else if (top) {
        drawwatchname(g, a, r, i);
    } else {
        drawnode(g, kind, r, cstr(&a, r->name), 0);
        g->varsel[kind] = ImGui::IsItemFocused() ? (i32)i+1 : g->varsel[kind];
        varmenu(g, a, kind, r);
    }
    ImGui::Unindent(in);
    if (!r->more && i<v->rows.len) {
        ImGui::BeginDisabled(outdated(g));
        ImGui::TableNextColumn();
        cell(g, r->why.len ? pal->dim : v->changed[i] ? pal->changed : pal->text, rowvalue(r));
        ImGui::TableNextColumn();
        cell(g, pal->dim, r->type);
        ImGui::EndDisabled();
    }
    ImGui::PopID();
}

static void drawtable(Gui *g, Arena a, i32 kind, VarRows *v)
{
    i32  n   = (i32)v->rows.len + (kind==VARS_WATCHES);
    i32 *sel = &g->varsel[kind];
    *sel = 0;
    if (!ImGui::BeginTable("##vars", 3, tableflags|ImGuiTableFlags_RowBg)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Name",  0, 0.32f);
    ImGui::TableSetupColumn("Value", 0, 0.42f);
    ImGui::TableSetupColumn("Type",  0, 0.26f);
    ImGui::TableHeadersRow();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(u(g, 2), u(g, 1)));
    pushmono(g);
    i32 to = -1;  // a row to show
    for (i32 i = 0; kind==VARS_WATCHES && g->watchseen && i<v->rows.len && to<0; i++) {
        to = v->rows[i].entry==g->watchseen ? i : to;
    }
    to = kind!=VARS_WATCHES ? to : g->watchfocus ? n-1 : g->watchnext ? g->watchnext-1 : to;
    ImGuiListClipper clip;
    clip.Begin(n);
    if (to >= 0) {
        clip.IncludeItemByIndex(to);
    }
    while (clip.Step()) {
        for (i32 i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            drawvar(g, a, kind, v, i);
            if (i == to) {
                ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
                g->watchseen = 0;
            }
        }
    }
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndTable();
    if (copies() && *sel && *sel<=v->rows.len && rowvalue(&v->rows[*sel-1]).len) {
        copystr(g, a, rowvalue(&v->rows[*sel-1]));
    }
}

static void drawvars(Gui *g, Arena a, i32 kind)  // VARS_LOCALS or VARS_GLOBALS
{
    b32 local = kind == VARS_LOCALS;
    if (!ImGui::Begin(local ? "Locals" : "Globals", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    VarRows *v = sessionvars(g->s, kind);
    ImGui::BeginDisabled(outdated(g));
    if (!sessionshows(g->s) || v->stop!=g->s->stop.n) {
        emptytext(g, local ? Str("Local variables show here while the program is paused")
                           : "The source's global variables show here while the program is paused");
    } else if (!v->rows.len) {
        textcol(g->pal->dim, "No variables");
    } else {
        drawtable(g, a, kind, v);
    }
    ImGui::EndDisabled();
    ImGui::End();
}

static void drawwatches(Gui *g, Arena a)
{
    g->watchseen = watchof(g->s, g->watchseen) ? g->watchseen : 0;
    if (g->watchfocus) {
        ImGui::SetNextWindowFocus();
    } else if (g->watchseen) {
        selecttab("Watch");
    }
    if (!ImGui::Begin("Watch", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    VarRows *v   = sessionvars(g->s, VARS_WATCHES);
    i32      sel = g->varsel[VARS_WATCHES];
    b32      key = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
                   !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Delete, false);
    if (key && sel && sel<=v->rows.len) {
        for (; v->rows[sel-1].depth || v->rows[sel-1].more; sel--) {}
        watchremove(g->s, v->rows[sel-1].entry);
        v = sessionvars(g->s, VARS_WATCHES);
        g->watchnext = sel;  // the next one's turn, or the last row's
    }
    drawtable(g, a, VARS_WATCHES, v);
    ImGui::End();
}

static void copystack(Gui *g, Arena a)  // a line for each frame
{
    Stop *s = &g->s->stop;
    Buf   b(&a, 1<<12);
    for (iz i = 0; i < s->frames.len; i++) {
        print(&b, s->names[i]);
        print(&b, "  ");
        printframe(&b, g->s, &s->frames[i]);
        print(&b, "\n");
    }
    ImGui::SetClipboardText(cstr(&a, finish(&b)));
}

static void drawframe(Gui *g, Arena a, i32 i, b32 old)
{
    Stop     *s = &g->s->stop;
    DbgFrame *f = &s->frames[i];
    ImGui::PushID(i);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    if (!old && (!i || i==s->frame)) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        f32    h = ImGui::GetTextLineHeight();
        listmarks(g->pal, ImGui::GetWindowDrawList(), p.x+h/2-1, p.y+h/2, h, g->scale,
                  i ? (u32)MARK_CALLER : (u32)MARK_STOP, 0);
    }
    ImGui::TableNextColumn();
    u32  color = f->own ? g->pal->text : g->pal->dim;
    char row[] = "##f";
    if (rowitem(g, row, i==s->frame, ImGuiSelectableFlags_AllowOverlap)) {
        sessionlook(g->s, i);
    }
    if (i==s->frame && (g->stackat!=s->n || g->stackframe!=i)) {
        g->stackat    = s->n;
        g->stackframe = i;
        ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
    }
    if (beginrowmenu(g)) {
        if (ImGui::MenuItem("Copy Call Stack", CTRLKEY "+C")) {
            copystack(g, a);
        }
        endrowmenu();
    }
    ImGui::SameLine(0, 0);
    Str t = stopnote(s, i);
    if (t.len) {  // the name leaves room for that, or at least for the line in it
        f32 room  = ImGui::GetContentRegionAvail().x - u(g, 12);
        f32 most  = room - textwidth(t);
        f32 least = room - textwidth(cut(t, ',').head) - u(g, 12);
        least = least<room/3 ? least : room/3;
        cell(g, color, s->names[i], most>least ? most : least);
        ImGui::SameLine(0, u(g, 12));
        cell(g, old ? g->pal->dim : g->pal->green, t);
    } else {
        cell(g, color, s->names[i]);
    }
    ImGui::TableNextColumn();
    Buf at(&a, 128);
    printframe(&at, g->s, f);
    placecell(g, a, color, finish(&at));
    ImGui::PopID();
}

static void drawstack(Gui *g, Arena a)
{
    Stop *s = &g->s->stop;
    if (!ImGui::Begin("Call Stack", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    b32 old = outdated(g);
    ImGui::BeginDisabled(old);
    if (!sessionshows(g->s)) {
        emptytext(g, "The call stack shows here while the program is paused");
    } else if (ImGui::BeginTable("##stack", 3, tableflags)) {
        i32 fixed = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##at",     fixed, u(g, 16));
        ImGui::TableSetupColumn("Function", 0, 0.62f);
        ImGui::TableSetupColumn("Location", 0, 0.38f);
        ImGui::TableHeadersRow();
        pushmono(g);
        ImGuiListClipper clip;
        clip.Begin((i32)s->frames.len);
        clip.IncludeItemByIndex((i32)s->frame);
        while (clip.Step()) {
            for (i32 i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                drawframe(g, a, i, old);
            }
        }
        ImGui::PopFont();
        if (s->more > 0) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(1);
            textcol(g->pal->dim, concat(&a, decimal(&a, s->more), " more, not shown"));
        }
        ImGui::EndTable();
        if (copies()) {
            copystack(g, a);
        }
    }
    ImGui::EndDisabled();
    ImGui::End();
}

static Str breaktext(Gui *g, Arena scratch, Break *b)  // what is there
{
    Module *m = module(g);
    if (b->at && m->rows.len) {
        return trim(fromswashm(guestline(m->guest, m->rows[coderow(m, b->at)].ref)));
    } else if (b->at) {
        return {};
    } else if (b->func.data && !b->points.len) {
        return "This module has no such function";
    } else if (b->func.data && b->file<0) {
        return "It has no debug info";
    } else if (b->func.data) {
        return dbgtext(sourceline(sourceof(g, scratch, b->file), b->line));
    } else if (!b->stop) {
        return "There is no code here";
    } else if (b->file < 0) {
        return b->text;
    }
    return dbgtext(sourceline(sourceof(g, scratch, b->file), b->stop));
}

// Where a breakpoint on a function stops: "fib.cpp:12, and 2 more places".
static Str breakwhere(Gui *g, Arena *a, Break *b)
{
    Buf r(a, 256);
    Str path = b->file<0 ? Str{} : module(g)->dbg.src.files[b->file].path;
    printplace(&r, path, b->line, b->points[0].at);
    if (b->points.len > 1) {
        print(&r, ", in ");
        print(&r, (i64)b->points.len);
        print(&r, " places");  // of overloads, and where it's inline
    }
    return finish(&r);
}

// Whether the row of a breakpoint or an answer is to go: by its key.
static b32 rowdeleted(Gui *g, i32 id)
{
    return g->breaksel==id && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
           ImGui::IsKeyPressed(ImGuiKey_Delete, false);
}

static b32 drawbreak(Gui *g, Arena a, Break *b)  // 1 if it's to be removed
{
    Palette *pal    = g->pal;
    Session *s      = g->s;
    b32      remove = 0;
    bool     on     = !b->off;
    ImGui::PushID(b->id);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(u(g, 1), u(g, 1)));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, 1);  // the arrows go from row to row
    if (checkbox(g, "##on", &on)) {
        breakset(s, b, on);
    }
    ImGui::PopItemFlag();
    ImGui::PopStyleVar();
    ImGui::TableNextColumn();
    Buf p(&a, 128);
    printbreak(&p, b);
    print(&p, "##place");
    pushmono(g);
    ImGui::PushStyleColor(ImGuiCol_Text, b->off || !breakstops(b) ? pal->dim : pal->text);
    if (rowitem(g, cstr(&a, finish(&p)), g->breaksel==b->id,
                ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_SelectOnNav)) {
        g->breaksel = b->id;
        i64 at = b->points.len && b->file<0 ? b->points[0].at : b->at;
        jump(g, a, {b->file, breakline(b), at}, 0);
    }
    if (b->func.data && b->points.len) {
        tooltip(breakwhere(g, &a, b));
    } else if (b->path.data) {
        tooltip(b->path);
    }
    if (beginrowmenu(g)) {
        g->breaksel = b->id;
        remove |= ImGui::MenuItem("Remove Breakpoint", "Delete");
        if (ImGui::MenuItem(b->off ? "Enable Breakpoint" : "Disable Breakpoint")) {
            breakset(s, b, b->off);
        }
        endrowmenu();
    }
    remove |= rowdeleted(g, b->id);
    ImGui::TableNextColumn();
    cell(g, b->off || !breakstops(b) ? pal->dim : pal->text, breaktext(g, a, b));
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::PopID();
    return remove;
}

static b32 drawreturns(Gui *g, Arena a, Answer *r)  // the row of an answer. 1 if it's to be removed
{
    b32   remove = 0;
    ImGui::PushID(r->id);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(1);
    pushmono(g);
    Buf p(&a, 128);
    printimport(&p, r->module, r->name);
    print(&p, "##import");
    if (rowitem(g, cstr(&a, finish(&p)), g->breaksel==r->id, ImGuiSelectableFlags_SelectOnNav)) {
        g->breaksel = r->id;
    }
    if (beginrowmenu(g)) {
        g->breaksel = r->id;
        remove |= ImGui::MenuItem("Stop at Its Calls Again", "Delete");
        endrowmenu();
    }
    remove |= rowdeleted(g, r->id);
    ImGui::TableNextColumn();
    textcol(g->pal->dim, r->values.len ? Str("returns ") : "returns");
    ImGui::SameLine(0, 0);
    text(r->values);
    ImGui::PopFont();
    ImGui::PopID();
    return remove;
}

static void drawbreaks(Gui *g, Arena a)
{
    Session *s = g->s;
    if (!ImGui::Begin("Breakpoints", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    if (!s->breaks.len && !s->answers.len) {
        emptytext(g, "F9, or a click beside a line, sets a breakpoint, and "
                     CTRLKEY "+B one on a function");
    } else if (ImGui::BeginTable("##breaks", 3, tableflags)) {
        i32 fixed = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##on",     fixed);
        ImGui::TableSetupColumn("Location", 0, 0.35f);
        ImGui::TableSetupColumn("Code",     0, 0.65f);
        ImGui::TableHeadersRow();
        Break *remove = 0;
        for (iz i = 0; i < s->breaks.len; i++) {
            Break *b = &s->breaks[i];
            remove = drawbreak(g, a, b) ? b : remove;
        }
        i32 again = 0;
        for (iz i = 0; i < s->answers.len; i++) {
            again = drawreturns(g, a, &s->answers[i]) ? s->answers[i].id : again;
        }
        ImGui::EndTable();
        if (remove) {
            iz i = remove - s->breaks.data;
            breakremove(s, remove);
            i = i<s->breaks.len ? i : s->breaks.len-1;
            g->breaksel = i<0 ? 0 : s->breaks[i].id;  // the next one's turn
        }
        if (again) {
            answerremove(s, again);
        }
    }
    ImGui::End();
}


// Exceptions

static void printthrow(Buf *b, LineInfo *li, RunThrown *e, b32 all)  // what it is, or its row
{
    Thrown *t = &e->what;
    printthrown(b, t);
    print(b, t->again ? Str(", rethrown") : Str{});
    if (all) {
        print(b, "  ");
        printspot(b, li, &t->from);
        print(b, "  ");
        printtaker(b, li, t);
        print(b, "  ");
        print(b, e->count);
    }
}

static void copythrows(Gui *g, Arena a, RunThrown *e)  // it, or for null all of them
{
    RunSeen *r = g->s->thrown;
    Buf      b(&a, 1<<12);
    for (iz i = 0; i < r->len; i++) {
        if (!e || e==r->sorted[i]) {
            placecatch(g->os, module(g), newarena(g->s->work), &r->sorted[i]->what);
            printthrow(&b, &module(g)->dbg.src, r->sorted[i], 1);
            print(&b, e ? Str{} : Str("\n"));
        }
    }
    ImGui::SetClipboardText(cstr(&a, finish(&b)));
}

static b32 anywhere(DbgSpot *s)  // there is code to go to
{
    return s->file>=0 || s->at>0;
}

static void jumpspot(Gui *g, Arena a, DbgSpot *s)
{
    if (anywhere(s)) {
        putcursor(&g->dis, coderow(module(g), s->at));  // the source may not be here
        jump(g, a, s->file<0 ? Spot{-1, 0, s->at} : Spot{s->file, s->line, 0}, 0);
    }
}

// Have the keyboard be at the last item, if it comes to the list just now.
// Else it would be at the first, or where it was in another list, which may be
// out of view.
static void keyshere()
{
    ImGuiWindow *w  = GImGui->CurrentWindow;
    b32          is = w->Appearing;
    if (!ImGui::IsWindowFocused()) {
        w->NavLastIds[ImGuiNavLayer_Main] = 0;
    }
    w->Appearing = 1;  // or ImGui doesn't care for it
    ImGui::SetItemDefaultFocus();
    w->Appearing = is;
}

static void drawthrow(Gui *g, Arena a, RunThrown *e, i64 id, b32 keys)
{
    Palette  *pal = g->pal;
    LineInfo *li  = &module(g)->dbg.src;
    Thrown   *t   = &e->what;
    b32       at  = g->s->stop.halt==HALT_THROW && e==g->s->thrown->last;
    placecatch(g->os, module(g), a, t);
    ImGui::PushID((i32)e->first);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    if (at) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        f32    h = ImGui::GetTextLineHeight();
        listmarks(pal, ImGui::GetWindowDrawList(), p.x+h/2-1, p.y+h/2, h, g->scale, MARK_STOP, 0);
    }
    ImGui::TableNextColumn();
    char row[] = "##row";
    if (rowitem(g, row, g->throwsel==id, ImGuiSelectableFlags_AllowOverlap |
                                         ImGuiSelectableFlags_SelectOnNav)) {
        g->throwsel = id;
        jumpspot(g, a, &t->from);
    }
    if (keys) {
        keyshere();
    }
    if (beginrowmenu(g)) {
        g->throwsel = id;
        if (ImGui::MenuItem("Go to Throw", 0, false, anywhere(&t->from))) {
            jumpspot(g, a, &t->from);
        }
        if (ImGui::MenuItem("Go to Handler", 0, false, anywhere(&t->to))) {
            jumpspot(g, a, &t->to);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Copy", CTRLKEY "+C")) {
            copythrows(g, a, e);
        }
        if (ImGui::MenuItem("Copy All")) {
            copythrows(g, a, 0);
        }
        endrowmenu();
    }
    if (at && g->throwstop!=g->s->stop.n) {
        g->throwstop = g->s->stop.n;
        ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
    }
    Buf what(&a, 1<<10);
    printthrow(&what, li, e, 0);
    ImGui::SameLine(0, 0);
    cell(g, pal->text, finish(&what));
    ImGui::TableNextColumn();
    Buf from(&a, 128);
    printspot(&from, li, &t->from);
    placecell(g, a, pal->text, finish(&from));
    ImGui::TableNextColumn();
    Buf to(&a, 512);
    printtaker(&to, li, t, t->from.file);
    u32 color = t->will==WILL_CATCH ? pal->text : t->will==WILL_UNKNOWN ? pal->dim : pal->red;
    cell(g, color, finish(&to));
    ImGui::TableNextColumn();
    cell(g, pal->text, decimal(&a, e->count));
    ImGui::PopID();
}

static void drawthrows(Gui *g, Arena a)
{
    static struct { i32 id; char const *label; Str tip; } const choices[] = {
        {ACT_UNCAUGHT, "Uncaught", "Stop at a throw that nothing will catch"},
        {ACT_THROWS,   "All",      "Stop at every throw"},
        {ACT_NOTHROWS, "None",     "Stop at no throw"},
    };
    RunSeen *r = g->s->thrown;
    if (!ImGui::Begin("Exceptions", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    ImGui::AlignTextToFramePadding();
    textcol(g->pal->dim, "Stop at");
    ImGui::BeginDisabled(!module(g));
    for (iz i = 0; i < countof(choices); i++) {
        ImGui::SameLine();
        if (choice(g, choices[i].label, action(g, choices[i].id).on, choices[i].tip)) {
            act(g, a, choices[i].id);
        }
    }
    ImGui::EndDisabled();
    if (r->lost) {
        ImGui::SameLine(0, u(g, 14));
        cell(g, g->pal->dim, concat(&a, decimal(&a, r->lost), r->lost==1 ? Str(" older one isn't kept")
                                                                         : Str(" older ones aren't kept")));
    }
    if (!r->len) {
        emptytext(g, "What the program throws shows here, with the line that throws it and the "
                     "one that will catch it");
    } else if (ImGui::BeginTable("##throws", 5, tableflags)) {
        i32 fixed = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##at",      fixed, u(g, 16));
        ImGui::TableSetupColumn("Exception", 0, 0.42f);
        ImGui::TableSetupColumn("Thrown at", 0, 0.28f);
        ImGui::TableSetupColumn("Handler",   0, 0.30f);
        ImGui::TableSetupColumn("Times",     fixed, u(g, 56));
        ImGui::TableHeadersRow();
        pushmono(g);
        b32        end = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();
        i64        run = r->run << 32;
        RunThrown *sel = 0;
        i32        key = (i32)r->len - 1;  // where the keyboard begins
        ImGuiListClipper clip;
        clip.Begin((i32)r->len);
        for (i32 i = 0; i < r->len; i++) {
            if (r->sorted[i]==r->last && g->throwstop!=g->s->stop.n) {
                clip.IncludeItemByIndex(i);
            }
            if (run+r->sorted[i]->first == g->throwsel) {
                sel = r->sorted[i];
                key = i;
            }
        }
        clip.IncludeItemByIndex(key);
        while (clip.Step()) {
            for (i32 i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                drawthrow(g, a, r->sorted[i], run+r->sorted[i]->first, i==key);
            }
        }
        i64 newest = run + r->sorted[r->len-1]->first;
        if (newest!=g->throwseen && end) {  // it stays at its end
            ImGui::SetScrollHereY(1);
        }
        g->throwseen = newest;
        ImGui::PopFont();
        ImGui::EndTable();
        if (copies()) {
            copythrows(g, a, sel);
        }
    }
    ImGui::End();
}


// The console

// A paste of more than one line into the field for input: its lines go to
// the program, and only what is after the last goes into the field.
static char const *clipboardtext(ImGuiContext *)
{
    Gui        *g = (Gui *)ImGui::GetIO().UserData;
    char const *s = g->clipboard(ImGui::GetCurrentContext());
    Str         t = s ? strof(s) : Str{};
    iz          n = t.len;
    for (; n && t[n-1]!='\n'; n--) {}
    if (!g->infocus || !n) {
        return s;
    }
    Arena a = newarena(g->pastemem);
    Buf   b(&a);
    for (iz i = 0; i < n; i++) {
        if (t[i] != '\r') {
            putbyte(&b, t[i]);
        }
    }
    g->pasted = finish(&b);
    return s + n;
}

static char const *inputhint(Session *s)
{
    return sessiontakes(s)   ? "Standard input"
         : !sessionruns(s)   ? "Standard input, once it runs"
         : s->job.input.data ? "Its standard input is a file"
                             : "Its standard input has ended";
}

static void coninput(Gui *g, Arena a)  // the row below the text
{
    Session *s    = g->s;
    b32      take = sessiontakes(s);
    f32      w    = u(g, 44);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 2*w - u(g, 14));
    ImGui::BeginDisabled(!take);
    if (g->inputfocus && take) {
        ImGui::SetKeyboardFocusHere();
    }
    g->inputfocus = 0;
    Str                  was   = clone(&a, strof(g->input));
    ImGuiInputTextState *state = ImGui::GetInputTextState(ImGui::GetID("##in"));
    if (state && g->infocus) {  // what a paste is to replace
        b32 some = state->HasSelection();
        i32 x    = some ? state->GetSelectionStart() : state->GetCursorPos();
        i32 y    = some ? state->GetSelectionEnd()   : x;
        g->pastebeg = x<y ? x : y;
        g->pasteend = x<y ? y : x;
    }
    pushmono(g);
    ImGui::GetIO().ConfigInputTextEnterKeepActive = 1;  // or what is typed next would be lost
    b32 enter = field(g, "##in", inputhint(s), g->input, countof(g->input),
                      ImGuiInputTextFlags_AllowTabInput);
    ImGui::GetIO().ConfigInputTextEnterKeepActive = 0;
    ImGui::PopFont();
    g->infocus = ImGui::IsItemActive();
    if (g->pasted.len) {
        // What was before it goes with its first line. In the field are now
        // that, its last line, and what was after it, but for an empty last
        // line, when ImGui leaves the field as it was
        Str now  = strof(g->input);
        iz  head = g->pastebeg<was.len ? g->pastebeg : was.len;
        iz  tail = now==was            ? g->pasteend : head;
        Str rest = now.len>=tail ? clone(&a, cuthead(now, tail)) : Str{};
        sessioninput(s, concat(&a, takehead(was, head), g->pasted));
        setfield(g->input, countof(g->input), rest);
        state = ImGui::GetInputTextState(ImGui::GetItemID());
        if (state) {
            state->ReloadUserBufAndMoveToEnd();
        }
        g->pasted = {};
    }
    if (enter) {
        sessioninput(s, concat(&a, strof(g->input), "\n"));
        g->input[0] = 0;
    }
    b32 end = g->infocus && !g->input[0] && !was.len &&  // else it undid that
              ImGui::IsKeyChordPressed(ENDCHORD);
    ImGui::SameLine(0, u(g, 4));
    if (ImGui::Button("EOF", v2(w, 0)) || end) {
        sessioninput(s, strof(g->input));  // without a line's end, as it is
        g->input[0] = 0;
        sessioneof(s);
    }
    tooltip("End its standard input (" ENDKEY ")");
    ImGui::EndDisabled();
    ImGui::SameLine(0, u(g, 2));
    if (ImGui::Button("Clear", v2(w, 0))) {
        conclear(&s->con);
    }
}

// Follow the console's changes: all of it may be gone, or its first rows, and
// there are new ones, to show if the user hasn't scrolled away from the end.
static void confollow(Gui *g)
{
    Console *c = &g->s->con;
    Listing *l = &g->conlist;
    i64      d = c->dropped - g->condropped;
    i64      n = c->lines.len;
    n -= n>1 && !conline(c, n-1).len;  // nothing is on the last one yet
    if (g->concleared != c->cleared) {
        g->constick = 1;
        l->x        = 0;
        l->widest   = 0;
        listgoto(l, 0, 0);
    } else if (d > 0) {
        l->cur    = l->cur>d       ? l->cur-d       : 0;
        l->anchor = l->anchor>d    ? l->anchor-d    : 0;
        l->y      = l->y>d*l->rowh ? l->y-d*l->rowh : 0;
    }
    listrows(l, n);
    if (g->constick && !l->dragging) {
        listreveal(l, n-1, REVEAL_LAST);
    }
    g->condropped = c->dropped;
    g->concleared = c->cleared;
}

static void drawconsole(Gui *g, Arena a)
{
    if (g->inputfocus) {
        ImGui::SetNextWindowFocus();  // which brings it to the front, too
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    b32 on = ImGui::Begin("Console", 0, ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollbar|
                                        ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleVar();
    Console *c = &g->s->con;
    Listing *l = &g->conlist;
    l->focused = 0;
    if (!on) {
        g->infocus = 0;
        ImGui::End();
        return;
    }
    confollow(g);
    l->labelw = -1;  // no gutter
    f32 foot = ImGui::GetFrameHeight() + u(g, 10);
    ImGui::BeginChild("##out", v2(0, -foot));
    pushmono(g);
    drawlisting(g->pal, a, l, g->scale);
    ImGui::PopFont();
    if (l->menu) {
        ImGui::OpenPopup("##conmenu");
    }
    if (ImGui::BeginPopup("##conmenu")) {
        if (ImGui::MenuItem("Copy", CTRLKEY "+C")) {
            copylines(g, a, l);
        }
        if (ImGui::MenuItem("Select All", CTRLKEY "+A")) {
            listall(l, a);
        }
        if (ImGui::MenuItem("Clear")) {
            conclear(c);
        }
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    g->last     = l->focused  ? l : g->last;
    g->constick = l->scrolled ? l->end>=l->nrows : g->constick;
    f32 y = ImGui::GetCursorPosY() + u(g, 4) - ImGui::GetStyle().ItemSpacing.y;
    ImGui::SetCursorPos(v2(u(g, 6), y));
    coninput(g, a);
    ImGui::End();
}


// Popups

static b32 beginpopup(Gui *g, char const *title, i32 which, f32 w, f32 h)
{
    if (g->popup == which) {
        g->popup = POP_NONE;
        ImGui::OpenPopup(title);
    }
    ImGuiViewport *vp   = ImGui::GetMainViewport();
    ImVec2         at   = v2(vp->Pos.x + vp->Size.x/2, vp->Pos.y + u(g, 90));
    f32            room = vp->Size.y - u(g, 98);
    f32            tall = u(g, h);
    ImGui::SetNextWindowPos(at, ImGuiCond_Appearing, v2(0.5f, 0));
    ImGui::SetNextWindowSize(v2(u(g, w), tall<room ? tall : room));
    return ImGui::BeginPopup(title, ImGuiWindowFlags_NoSavedSettings);
}

static b32 popupfield(Gui *g, char const *hint)  // 1 for Enter
{
    if (ImGui::IsWindowAppearing() || g->wantmore) {
        GImGui->NavId = 0;  // or that item, if it's still in the list, undoes this
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-1);
    b32 r = field(g, "##wanted", hint, g->wanted, countof(g->wanted),
                  ImGuiInputTextFlags_AutoSelectAll);
    if (g->wantmore && ImGui::IsItemActive()) {
        ImGui::GetInputTextState(ImGui::GetItemID())->ReloadUserBufAndMoveToEnd();
        g->wantmore = 0;
    }
    g->wantwhy = ImGui::IsItemEdited() ? Str{} : g->wantwhy;
    if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::CloseCurrentPopup();
    }
    return r;
}

static b32 drawfile(Gui *g, Arena a, LineFile *f, i32 i)  // 1 if it was chosen
{
    ImGui::PushID(i);
    b32 r = ImGui::Selectable("##file", false, ImGuiSelectableFlags_AllowOverlap);
    ImGui::SameLine(0, 0);
    textcol(f->own ? g->pal->text : g->pal->dim, basename(f->path));
    ImGui::SameLine(u(g, 200));
    Str path = parentof(f->path);  // the folder's end tells it from others
    f32 room = ImGui::GetContentRegionAvail().x;
    b32 cut  = 0;
    for (iz i; ImGui::CalcTextSize(path.cdata, path.cdata+path.len).x > room; cut = 1) {
        i = find(cuthead(path, 1), "/");
        if (i < 0) {
            break;
        }
        path = cuthead(path, i+1);
        room = cut ? room : room-u(g, 14);
    }
    textcol(g->pal->dim, cut ? concat(&a, "...", path) : path);
    ImGui::PopID();
    return r;
}

static void popfiles(Gui *g, Arena a)  // any of the module's sources
{
    enum : i32 { MOST = 1000 };  // of them that show
    if (!beginpopup(g, "##files", POP_FILES, 640, 420)) {
        return;
    }
    Slice<LineFile> files = {};
    if (module(g)) {
        files = module(g)->dbg.src.files;
    }
    b32 enter = popupfield(g, "Part of a source's name");
    Str want  = strof(g->wanted);
    i32 pick  = -1;
    i32 seen  = 0;
    if (enter) {
        ImGui::SetKeyboardFocusHere(-1);  // for another try, if there's none
    }
    ImGui::BeginChild("##list", v2(0, 0), ImGuiChildFlags_NavFlattened);
    for (i32 own = 1; own >= 0; own--) {  // the user's own come first
        for (i32 i = 0; i<files.len && seen<MOST; i++) {
            if (!files[i].own==!own && findfold(files[i].path, want)>=0) {
                b32 is = drawfile(g, a, &files[i], i) || (enter && !seen);  // the first
                pick = is ? i : pick;
                seen++;
            }
        }
    }
    if (!seen) {
        textcol(g->pal->dim, files.len ? Str("None") : Str("This module has no debug info"));
    }
    ImGui::EndChild();
    if (pick >= 0) {
        jump(g, a, {pick, 0, 0}, 1);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Take an export that the user chose, with the arguments that they typed
// after its name, if they have. If it wants others, they are to type them.
static b32 takeexport(Gui *g, Arena a, swashm_Port *p, Str rest)
{
    Str   name = fromswashm(p->name);
    i64   want = p->type.sig.nparams;
    Words w    = commandwords(&a, rest);
    Buf   call(&a, 256);
    printword(&call, name);
    print(&call, rest.len ? Str(" ") : Str{});
    print(&call, rest);
    if (!w.err.len && w.words.len==want) {
        docall(g, a, finish(&call));
        return 1;
    }
    Str is = finish(&call);
    if (!w.words.len) {
        is = concat(&a, is, " ");
    } else {
        Buf why(&g->perm, 128);
        print(&why, w.err);
        if (!w.err.len) {
            print(&why, name);
            print(&why, " takes ");
            print(&why, want);
            print(&why, want==1 ? Str(" argument") : Str(" arguments"));
        }
        g->wantwhy = finish(&why);
    }
    setfield(g->wanted, countof(g->wanted), is);
    g->wantmore = 1;
    return 0;
}

// The functions that a module exports whose name has a text in it: first the
// one of that name, then those that begin with it. With arguments after it,
// it's only the one, if it's there.
static Slice<i32> exportslike(swashm_Module *m, Arena *a, Str want, b32 args)
{
    Slice<i32> r = {};
    for (i32 pass = 0; pass<3 && !(r.len && pass==1 && args); pass++) {
        for (i32 i = 0; i < swashm_exportcount(m); i++) {
            swashm_Port p    = swashm_exportinfo(m, i);
            Str         name = fromswashm(p.name);
            iz          at   = exportcalls(&p) ? findfold(name, want) : -1;
            i32         fits = at<0 ? -1 : name==want ? 0 : at ? 2 : 1;
            if (fits == pass) {
                r = push(a, r, i);
            }
        }
    }
    return r;
}

// The functions that the module exports, to call one. The field has that as
// a command does: its name, which some of it is enough for, and arguments.
static void popcall(Gui *g, Arena a)
{
    b32 asks = g->calls!=g->s->asked && callable(g);
    g->calls = g->s->asked;
    if (asks) {
        askcall(g, a);
    }
    // Not before the module is there, and its source, which takes the keyboard
    b32 early = sessionstate(g->s)==AT_LOADING || (g->front && g->front->front);
    if ((g->popup==POP_CALL && early) || !beginpopup(g, "##call", POP_CALL, 640, 420)) {
        return;
    } else if (!callable(g)) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    Module        *m  = module(g);
    swashm_Module *sm = m->dbg.module;
    textcol(g->pal->dim, "This module has no _start: what is to be called?");
    pushmono(g);
    b32  enter = popupfield(g, "NAME [ARG]...");
    ImGui::PopFont();
    Str  typed = trimleft(strof(g->wanted));
    iz   past  = 0;
    Str  want  = commandword(&a, typed, &past).text;
    Str  rest  = cuthead(typed, past);
    if (g->wantwhy.len) {
        textcol(g->pal->red, g->wantwhy);
    }

    Slice<i32> list = exportslike(sm, &a, want, rest.len>0);
    i32        pick = enter && list.len ? list[0] : -1;
    b32        none = 0;
    DwView     v    = moduletypes(m, &a);
    f32        foot = ImGui::GetFrameHeightWithSpacing();
    ImGui::BeginChild("##list", v2(0, -foot), ImGuiChildFlags_NavFlattened);
    pushmono(g);
    ImGuiListClipper clip;
    clip.Begin((i32)list.len);
    while (clip.Step()) {
        for (i32 k = clip.DisplayStart; k < clip.DisplayEnd; k++) {
            Arena       t = a;
            Buf         b(&t, 256);
            swashm_Port p = swashm_exportinfo(sm, list[k]);
            ImGui::PushID(k);
            pick = ImGui::Selectable("##export", false, ImGuiSelectableFlags_AllowOverlap)
                 ? list[k] : pick;
            ImGui::SameLine(0, 0);
            text(fromswashm(p.name));
            ImGui::SameLine(0, 0);
            printsignature(&b, m, &v, &p);
            cell(g, g->pal->dim, finish(&b));
            ImGui::PopID();
        }
    }
    ImGui::PopFont();
    if (!list.len) {
        textcol(g->pal->dim, "None");
    } else if (rest.len) {
        ImGui::Spacing();
        textcol(g->pal->dim, "Arguments are numbers, or text, @FILE or [N] zeros, which go in "
                             "its memory.");
    }
    ImGui::EndChild();
    none = ImGui::Selectable("##none", false, ImGuiSelectableFlags_AllowOverlap);
    ImGui::SameLine(0, 0);
    text("Nothing");
    ImGui::SameLine(0, u(g, 10));
    textcol(g->pal->dim, "Only make an instance, which runs its start function and _initialize");

    if (none) {
        docall(g, a, {});
        ImGui::CloseCurrentPopup();
    } else if (pick >= 0) {
        swashm_Port p = swashm_exportinfo(sm, pick);
        if (takeexport(g, a, &p, trim(rest))) {
            ImGui::CloseCurrentPopup();
        }
    } else if (enter) {
        g->wantmore = 1;  // for another try
    }
    ImGui::EndPopup();
}

static void popgoto(Gui *g, Arena a)
{
    if (!beginpopup(g, "##goto", POP_GOTO, 320, 0)) {
        return;
    }
    b32 dis = indisasm(g);
    if (popupfield(g, dis ? "Offset in the module, in hex" : "Line, or 0x and an offset")) {
        Str    want = trim(strof(g->wanted));
        b32    hex  = want.len>2 && want[0]=='0' && lowercase(want[1])=='x';
        Number v    = parsewhole(dis && !hex ? concat(&a, "0x", want) : want, 32);
        if (v.ok && v.bits && module(g)) {
            Spot to = {-1, 0, (i64)v.bits};
            if (!dis && !hex) {
                u64 most = (u64)sourcelines(sourceof(g, a, g->front->file));
                to = {g->front->file, (i32)(v.bits<most ? v.bits : most), 0};
            }
            jump(g, a, to, 1);
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// The functions with what the user typed in their names, the likeliest first.
static Slice<FnName *> funcslike(Module *m, Arena *a, Str want)
{
    enum : iz { MOST = 1000 };  // of them that show
    Slice<FnName>   all = m->funcs.names;
    Slice<FnName *> r   = {};
    Slice<FnName *> by[FN_RANKS] = {};
    Arena           t   = carve(a, (iz)1<<20);
    for (iz i = 0; i < all.len; i++) {
        i32 rank = fnrank(&all[i], want);
        if (rank>=0 && by[rank].len<MOST) {
            by[rank] = push(&t, by[rank], &all[i]);
        }
    }
    for (i32 k = 0; k < FN_RANKS; k++) {
        for (iz i = 0; i<by[k].len && r.len<MOST; i++) {
            r = push(a, r, by[k][i]);
        }
    }
    return r;
}

static void popfunction(Gui *g, Arena a)  // for a breakpoint on one of the module's
{
    if (!beginpopup(g, "##function", POP_FUNC, 640, 420)) {
        return;
    }
    b32             enter = popupfield(g, "Part of a function's name");
    Str             want  = trim(strof(g->wanted));
    Slice<FnName *> list  = {};
    FnName         *pick  = 0;
    if (module(g)) {
        list = funcslike(module(g), &a, endswith(want, "()") ? cuttail(want, 2) : want);
    }
    if (enter) {
        ImGui::SetKeyboardFocusHere(-1);  // for another try, if there's none
        pick = list.len ? list[0] : 0;
    }
    ImGui::BeginChild("##list", v2(0, 0), ImGuiChildFlags_NavFlattened);
    pushmono(g);
    for (iz i = 0; i < list.len; i++) {
        FnName *f = list[i];
        ImGui::PushID((i32)i);
        pick = ImGui::Selectable("##func", false, ImGuiSelectableFlags_AllowOverlap) ? f : pick;
        ImGui::SameLine(0, 0);
        textcol(f->own ? g->pal->text : g->pal->dim, f->name);
        if (f->file >= 0) {
            Arena t = a;
            Buf   b(&t, 128);
            printplace(&b, module(g)->dbg.src.files[f->file].path, f->line, 0);
            ImGui::SameLine(0, u(g, 16));
            textcol(g->pal->dim, finish(&b));
        }
        ImGui::PopID();
    }
    ImGui::PopFont();
    if (!list.len) {
        textcol(g->pal->dim, "None");
    }
    ImGui::EndChild();
    if (pick && module(g)) {
        g->breaksel = breakfunction(g->s, pick->name);
        selecttab("Breakpoints");
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void keyrow(Gui *g, Str key, Str what)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    text(key);
    ImGui::TableNextColumn();
    textcol(g->pal->dim, what);
}

static void popkeys(Gui *g, Arena scratch)
{
    if (!beginpopup(g, "##keys", POP_KEYS, 520, 0)) {
        return;
    }
    if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("##key",  0, 0.45f);
        ImGui::TableSetupColumn("##what", 0, 0.55f);
        for (i32 id = 0; id < ACT_COUNT; id++) {
            Action k = action(g, id);
            if (!k.key) {
                continue;
            }
            Arena a    = scratch;
            Str   keys = strof(k.key);
            for (iz i = 0; i < countof(morekeys); i++) {
                if (morekeys[i].id == id) {
                    keys = concat(&a, keys, ", ");
                    keys = concat(&a, keys, strof(morekeys[i].key));
                }
            }
            keyrow(g, keys, strof(k.help ? k.help : k.name));
        }
        keyrow(g, CTRLKEY "+Wheel", "Zoom");
        keyrow(g, ENDKEY, "End Standard Input, in its field");
        ImGui::EndTable();
    }
    ImGui::EndPopup();
}

static void popabout(Gui *g)
{
    if (!beginpopup(g, "##about", POP_ABOUT, 520, 0)) {
        return;
    }
    ImGui::PushTextWrapPos(0);
    text("wasm-debug " WASM_DEBUG_VERSION ", a debugger for WebAssembly");
    textcol(g->pal->dim, "Part of wasmdevkit, and in the public domain");
    ImGui::Spacing();
    text("Swashm " SWASHM_VERSION " runs the programs. It is in the public domain.");
    text("Dear ImGui " IMGUI_VERSION ", by Omar Cornut and others, draws the window. MIT License.");
    text("Roboto, by Google. Apache License 2.0.");
    text("JetBrains Mono, by its authors. SIL Open Font License 1.1.");
    text("Codicons, by Microsoft. CC BY 4.0.");
    ImGui::Spacing();
    textcol(g->pal->dim, "Drawn by");
    ImGui::SameLine(0, u(g, 6));
    textcol(g->pal->dim, strof(os_guiadapter(g->os)));
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
}


// All of it

// What is where the sources go, while none is open.
static void drawnothing(Gui *g, Arena a, ImGuiDockNode *mid)
{
    Session *s = g->s;
    for (iz i = 0; i < g->views.len; i++) {
        if (g->views[i]->open) {
            return;
        }
    }
    if (!mid || sessionstate(s)==AT_LOADING) {
        return;
    }
    f32 wide = mid->Size.x - u(g, 24);
    if (wide < u(g, 100)) {
        return;
    }
    ImVec2 at = v2(mid->Pos.x + mid->Size.x/2, mid->Pos.y + mid->Size.y/2);
    ImGui::SetNextWindowPos(at, 0, v2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(v2(0, 0), v2(wide, mid->Size.y));
    if (ImGui::Begin("##nothing", 0, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoNavFocus)) {
        Str say = "Open a module (" CTRLKEY "+O), drop one here, or type its command above.";
        if (s->mod && s->mod->dbg.src.rows.len) {
            say = CTRLKEY "+P opens one of the module's sources, if they are here.";
        } else if (s->mod) {
            say = concat(&a, "This module's source can't be shown: ", s->mod->nolines);
        }
        f32 most = u(g, 440);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + (most<wide ? most : wide-u(g, 16)));
        textcol(g->pal->dim, say);
        ImGui::PopTextWrapPos();
        for (iz i = 0; i<s->recent.len && !s->mod; i++) {
            Arena t = a;
            ImGui::PushID((i32)i);
            if (ImGui::TextLink(cstr(&t, s->recent[i]))) {
                sessionchoose(s, s->recent[i]);
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
    }
    ImGui::End();
}

static void drawui(Gui *g, Arena a)
{
    catchup(g, a);
    confollow(g);  // a key may be for what isn't there anymore
    dokeys(g, a);
    dochosen(g, a);
    catchup(g, a);
    drawmenus(g, a);
    drawtoolbar(g, a);
    drawnotice(g);
    drawanswer(g, a);
    drawstatus(g, a);
    ImGuiID dock = ImGui::GetID("dock");
    drawlayout(g, dock);
    sharespace(g, dock);
    ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());
    catchup(g, a);
    ImGuiDockNode *mid = ImGui::DockBuilderGetCentralNode(dock);
    for (iz i = 0; i < g->views.len; i++) {
        drawsource(g, a, i, mid);
    }
    drawdisasm(g, a);
    drawvars(g, a, VARS_LOCALS);
    drawvars(g, a, VARS_GLOBALS);
    drawwatches(g, a);
    drawstack(g, a);
    drawbreaks(g, a);
    drawthrows(g, a);
    drawconsole(g, a);
    drawnothing(g, a, mid);
    popfiles(g, a);
    popgoto(g, a);
    popfunction(g, a);
    popcall(g, a);
    popkeys(g, a);
    popabout(g);
}
