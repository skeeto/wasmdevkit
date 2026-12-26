// panes.cpp: the window's panes, from the menus to the status bar
//
// Each is drawn from the session as it is, once a frame, and calls it or
// gui.cpp for what the user does there.
//
// This is free and unencumbered software released into the public domain.

static b32 iconbutton(Gui *g, char const *icon, char const *tip, u32 color, b32 can = 1)
{
    ImGui::BeginDisabled(!can);
    ImGui::PushStyleColor(ImGuiCol_Text, color && can ? color : g->pal->text);
    b32 r = ImGui::Button(icon, v2(u(g, 28), u(g, 24)));
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", tip);
    return r;
}

static void toolgap(Gui *g)
{
    ImGui::SameLine(0, u(g, 6));
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(v2(p.x, p.y+u(g, 4)), v2(p.x, p.y+u(g, 20)),
                                        g->pal->border, u(g, 1));
    ImGui::SameLine(0, u(g, 13));
}

static b32 toggle(Gui *g, char const *label, b32 on, char const *tip)
{
    if (on) {
        ImGui::PushStyleColor(ImGuiCol_Button, g->pal->btnon);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, g->pal->btnon);
    }
    b32 r = ImGui::Button(label, v2(0, u(g, 24)));
    if (on) {
        ImGui::PopStyleColor(2);
    }
    ImGui::SetItemTooltip("%s", tip);
    return r;
}

struct Can {  // what makes sense now
    b32 go;
    b32 pause;
    b32 stop;
    b32 step;
    b32 out;
    b32 mark;
};

static Can can(Gui *g)
{
    i32 at = sessionstate(g->s);
    Can r  = {};
    r.go    = at!=AT_LOADING && at!=AT_RUNNING && at!=AT_ENDING && g->command[0];
    r.pause = at==AT_RUNNING && !g->s->pausing;
    r.stop  = at==AT_RUNNING || at==AT_STOPPED;
    r.step  = r.go;
    r.out   = at==AT_STOPPED;
    Spot c  = cursor(g);
    r.mark  = c.at || c.file>=0;
    return r;
}


// Menus

static void begintext(Gui *g, i32 popup)  // open one that asks for a text
{
    g->popup     = popup;
    g->wanted[0] = 0;
}

static void beginfind(Gui *g)
{
    g->finding   = g->view;
    g->findfocus = 1;
}

static Listing *viewlist(Gui *g)  // the listing that had the focus last, or null
{
    return !module(g)         ? 0
         : g->view==LEAD_DIS  ? &g->dis
         : g->front           ? &g->front->list : 0;
}

static void copyselected(Gui *g, Listing *l)
{
    if (l && listselecting(l)) {
        Arena a = g->frame;
        ImGui::SetClipboardText(cstr(&a, listselected(&a, l)));
    }
}

static void docopy(Gui *g)
{
    copyselected(g, g->con.focused ? &g->con : viewlist(g));
}

static void findnext(Gui *g, i32 dir);

static void drawmenus(Gui *g)
{
    Session *s = g->s;
    Can      c = can(g);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(u(g, 7), u(g, 5)));
    if (!ImGui::BeginMainMenuBar()) {
        ImGui::PopStyleVar();
        return;
    }
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Open Module...", "Ctrl+O")) doopen(g);
        if (ImGui::MenuItem("Open Source...", "Ctrl+P", false, module(g)!=0)) begintext(g, POP_FILES);
        if (ImGui::BeginMenu("Recent", s->recent.len>0)) {
            for (iz i = 0; i < s->recent.len; i++) {
                Arena a = g->frame;
                if (ImGui::MenuItem(cstr(&a, s->recent[i]))) {
                    sessionchoose(s, s->recent[i]);
                    break;
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit", "Alt+F4")) g->quit = 1;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Copy", "Ctrl+C")) docopy(g);
        ImGui::Separator();
        if (ImGui::MenuItem("Find...", "Ctrl+F", false, viewlist(g)!=0)) beginfind(g);
        if (ImGui::MenuItem("Find Next", "F3", false, g->find[0]!=0)) findnext(g, 1);
        if (ImGui::MenuItem("Find Previous", "Shift+F3", false, g->find[0]!=0)) findnext(g, -1);
        if (ImGui::MenuItem("Go to Line or Offset...", "Ctrl+G", false, viewlist(g)!=0)) begintext(g, POP_GOTO);
        ImGui::Separator();
        if (ImGui::MenuItem("Edit the Command", "Ctrl+L")) g->cmdfocus = 1;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("Other View", "Ctrl+F11", false, c.mark)) doswitch(g);
        if (ImGui::MenuItem("Standard Input", "Ctrl+`", false, sessiontakes(s))) g->inputfocus = 1;
        if (ImGui::MenuItem("Views Follow Each Other", 0, g->follow)) g->follow = !g->follow, savesoon(g);
        if (ImGui::MenuItem("Where It Stopped", "Alt+Num *", false, s->stop.halt!=0)) {
            sessionframe(s, s->stop.frame);
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Theme")) {
            if (ImGui::MenuItem("As Windows Has It", 0, g->theme==THEME_SYSTEM)) dotheme(g, THEME_SYSTEM);
            if (ImGui::MenuItem("Dark",  0, g->theme==THEME_DARK))  dotheme(g, THEME_DARK);
            if (ImGui::MenuItem("Light", 0, g->theme==THEME_LIGHT)) dotheme(g, THEME_LIGHT);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Larger",   "Ctrl+="))  dozoom(g, g->zoom+0.1f);
        if (ImGui::MenuItem("Smaller",  "Ctrl+-"))  dozoom(g, g->zoom-0.1f);
        if (ImGui::MenuItem("As It Was", "Ctrl+0")) dozoom(g, 1);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset the Panes")) g->relayout = 1;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Debug")) {
        if (ImGui::MenuItem(s->stop.halt ? "Continue" : "Go", "F5", false, c.go)) dogo(g, GO_ON);
        if (ImGui::MenuItem("Break", "F6", false, c.pause)) sessionpause(s);
        if (ImGui::MenuItem("Stop", "Shift+F5", false, c.stop)) sessionstop(s);
        if (ImGui::MenuItem("Restart", "Ctrl+Shift+F5", false, g->command[0]!=0)) dorestart(g);
        ImGui::Separator();
        if (ImGui::MenuItem("Step Into", "F11", false, c.step))      dogo(g, GO_INTO);
        if (ImGui::MenuItem("Step Over", "F10", false, c.step))      dogo(g, GO_OVER);
        if (ImGui::MenuItem("Step Out", "Shift+F11", false, c.out))  dogo(g, GO_OUT);
        if (ImGui::MenuItem("Run to Cursor", "Ctrl+F10", false, c.step && c.mark)) dorunto(g);
        if (ImGui::MenuItem("Step by Instruction", 0, g->byinstr)) g->byinstr = !g->byinstr;
        ImGui::Separator();
        Break *b = cursorbreak(g);
        if (ImGui::MenuItem("Toggle Breakpoint", "F9", false, c.mark)) dotoggle(g);
        if (ImGui::MenuItem(b && b->off ? "Enable Breakpoint" : "Disable Breakpoint", "Ctrl+F9", false, b!=0)) {
            breakoff(s, b, !b->off);
        }
        if (ImGui::MenuItem("Remove All Breakpoints", "Ctrl+Shift+F9", false, s->breaks.len>0)) breaksclear(s);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("Keys", "F1")) g->popup = POP_KEYS;
        if (ImGui::MenuItem("About"))      g->popup = POP_ABOUT;
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
    ImGui::PopStyleVar();
}


// Bars

static ImGuiWindowFlags const barflags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNavInputs |
                                         ImGuiWindowFlags_NoSavedSettings |
                                         ImGuiWindowFlags_NoScrollWithMouse;

static void drawtoolbar(Gui *g)
{
    Palette *pal = g->pal;
    Session *s   = g->s;
    Can      c   = can(g);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, pal->menubar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 8), u(g, 3)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, v2(u(g, 2), 0));
    if (ImGui::BeginViewportSideBar("##toolbar", ImGui::GetMainViewport(), ImGuiDir_Up,
                                    u(g, 31), barflags)) {
        if (iconbutton(g, ICON_CONTINUE, s->stop.halt ? "Continue (F5)" : "Go (F5)", pal->green, c.go)) {
            dogo(g, GO_ON);
        }
        ImGui::SameLine();
        if (iconbutton(g, ICON_PAUSE, "Break (F6)", pal->accent, c.pause)) sessionpause(s);
        ImGui::SameLine();
        if (iconbutton(g, ICON_STOP, "Stop (Shift+F5)", pal->red, c.stop)) sessionstop(s);
        ImGui::SameLine();
        if (iconbutton(g, ICON_RESTART, "Restart (Ctrl+Shift+F5)\nLoads the module again if you rebuilt it",
                       pal->green, g->command[0]!=0)) {
            dorestart(g);
        }
        toolgap(g);
        if (iconbutton(g, ICON_STEPOVER, "Step over (F10)", pal->accent, c.step)) dogo(g, GO_OVER);
        ImGui::SameLine();
        if (iconbutton(g, ICON_STEPINTO, "Step into (F11)", pal->accent, c.step)) dogo(g, GO_INTO);
        ImGui::SameLine();
        if (iconbutton(g, ICON_STEPOUT, "Step out (Shift+F11)", pal->accent, c.out)) dogo(g, GO_OUT);
        toolgap(g);
        if (toggle(g, "Line", !g->byinstr, "Step by line, as after a click in a source")) {
            g->byinstr = 0;
        }
        ImGui::SameLine();
        if (toggle(g, "Instruction", g->byinstr, "Step by instruction, as after a click in Disassembly")) {
            g->byinstr = 1;
        }
        toolgap(g);
        if (g->cmdfocus) {
            ImGui::SetKeyboardFocusHere();
            g->cmdfocus = 0;
        }
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        pushmono(g);
        b32 enter = ImGui::InputTextWithHint("##command", "[OPTION]... FILE.wasm [ARG]... [<FILE]",
                                             g->command, sizeof(g->command),
                                             ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopFont();
        if (ImGui::IsItemDeactivatedAfterEdit() || enter) {
            commit(g);
        }
        Module *m   = module(g);
        Str     now = s->cmd.path;
        if (enter && (!m || !equalfold(m->path, now)) && sessionstate(s)!=AT_STOPPED) {
            sessionready(s);
        }
        if (ImGui::BeginItemTooltip()) {
            text("What Go and Restart run, as a command for wasm-run:");
            textcol(pal->dim, "-d DIR[::GUEST]  mount a folder      -r DIR  read-only\n"
                              "-e NAME[=VALUE]  set a variable      -E      all of them\n"
                              "-p N  most pages of memory           <FILE   standard input");
            textcol(pal->dim, "Without a _start, the first ARG names an export, and the others\n"
                              "are its arguments: numbers, or text, @FILE or [N] zeros in memory.");
            ImGui::Spacing();
            textcol(pal->dim, "It runs in");
            ImGui::SameLine(0, u(g, 6));
            text(s->folder);
            ImGui::EndTooltip();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

static void printimport(Buf *b, Module *m, iz i)
{
    swashm_Port p = swashm_importinfo(m->dbg.module, i);
    print(b, fromswashm(p.module));
    print(b, ".");
    print(b, fromswashm(p.name));
}

static Str saystop(Gui *g, Arena *a)  // why it's stopped
{
    Session    *s  = g->s;
    GuestStatus st = sessionguest(s);
    switch (s->stop.halt) {
    case HALT_BREAK: return s->stop.once ? Str("Stopped") : Str("Stopped at a breakpoint");
    case HALT_PAUSE: return st.why==STOP_WAIT ? Str("Stopped, as it waited in a call of the system")
                                              : Str("Stopped, where it was");
    case HALT_THROW: return "An exception is thrown";
    case HALT_EXIT:  return "It exits";
    case HALT_TRAP: {
        return s->stop.fault.len ? concat(a, "Trap: ", s->stop.fault)
                                 : Str("An exception is thrown that nothing catches");
    }
    case HALT_IMPORT: {
        Buf b(a, 128);
        print(&b, "It calls ");
        printimport(&b, module(g), st.import);
        print(&b, ", which nothing defines");
        return finish(&b);
    }
    }
    return "Stopped";
}

static Str saystate(Gui *g, Arena *a)
{
    Session *s = g->s;
    switch (sessionstate(s)) {
    case AT_LOADING: return concat(a, concat(a, "Loading ", basename(s->loader.path)), " ...");
    case AT_ENDING:  return "Ending it, as it's in a call of the system ...";
    case AT_STOPPED: return saystop(g, a);
    case AT_READY:   return s->result.len ? s->result : Str("Ready");
    case AT_NOTHING: return "No module";
    }
    i32 waits = sessionguest(s).waits;
    return s->pausing          ? Str("Running, until its next instruction")
         : waits==WAIT_INPUT   ? Str("Running: it waits for input")
         : waits==WAIT_SLEEP   ? Str("Running: it sleeps") : Str("Running");
}

static void drawstatus(Gui *g)
{
    Palette *pal     = g->pal;
    Session *s       = g->s;
    b32      stopped = sessionstate(s) == AT_STOPPED;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, stopped ? pal->statusstop : pal->status);
    ImGui::PushStyleColor(ImGuiCol_Text, stopped ? pal->statustext : pal->text);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 10), u(g, 3)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, v2(u(g, 22), 0));
    if (ImGui::BeginViewportSideBar("##status", ImGui::GetMainViewport(), ImGuiDir_Down,
                                    u(g, 22), barflags)) {
        Arena     a = g->frame;
        DbgFrame *f = sessionlooks(s);
        Buf       b(&a, 256);
        Str       now = saystate(g, &a);
        print(&b, now);
        if (f && f->file>=0) {
            print(&b, "  \xc2\xb7  ");
            print(&b, basename(module(g)->dbg.src.files[f->file].path));
            print(&b, ":");
            print(&b, (i64)f->line);
        }
        if (f) {
            i64 at = module(g)->dbg.frames[f->frame].frame.offset;
            print(&b, at>0 ? Str("  \xc2\xb7  0x") : Str{});
            if (at > 0) {
                printhex(&b, (u64)at, 6);
            }
        }
        text(finish(&b));

        Buf r(&a, 128);
        Module *m = module(g);
        if (m && m->nolines.len) {
            print(&r, "No debug info: compile it with -g");
        }
        Str  say = finish(&r);
        f32  w   = ImGui::CalcTextSize(say.cdata, say.cdata+say.len).x;
        ImGui::SameLine(ImGui::GetWindowWidth() - w - u(g, 12));
        text(say);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

// What the user is to be told, until they do something else.
static void drawnotice(Gui *g)
{
    Session *s = g->s;
    if (!s->notice.len) {
        return;
    }
    Palette *pal  = g->pal;
    f32      wrap = ImGui::GetMainViewport()->WorkSize.x - u(g, 60);
    f32      h    = ImGui::CalcTextSize(s->notice.cdata, s->notice.cdata+s->notice.len, 0, wrap).y;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, pal->frameactive);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 10), u(g, 5)));
    if (ImGui::BeginViewportSideBar("##notice", ImGui::GetMainViewport(), ImGuiDir_Up,
                                    h + u(g, 12), barflags)) {
        ImGui::PushTextWrapPos(wrap);
        text(s->notice);
        ImGui::PopTextWrapPos();
        ImGui::SameLine(ImGui::GetWindowWidth() - u(g, 38));
        ImGui::SetCursorPosY(u(g, 1));
        if (iconbutton(g, ICON_CLOSE, "Close", 0)) {
            s->notice = {};
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

// Ask what an import that nothing defines is to give.
static void drawanswer(Gui *g)
{
    Session    *s  = g->s;
    GuestStatus st = sessionguest(s);
    if (sessionstate(s)!=AT_STOPPED || s->stop.halt!=HALT_IMPORT || st.why!=STOP_IMPORT) {
        return;
    }
    Palette         *pal = g->pal;
    Module          *m   = module(g);
    swashm_Signature sig = swashm_importinfo(m->dbg.module, st.import).type.sig;
    if (g->answersof != s->stop.n) {
        g->answersof = s->stop.n;
        g->always    = 0;
        for (i32 i = 0; i < countof(g->answers); i++) {
            setfield(g->answers[i], countof(g->answers[i]), "0");
        }
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, pal->frameactive);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(u(g, 10), u(g, 4)));
    if (ImGui::BeginViewportSideBar("##answer", ImGui::GetMainViewport(), ImGuiDir_Up,
                                    u(g, 34), barflags)) {
        Arena a = g->frame;
        Buf   b(&a, 256);
        printimport(&b, m, st.import);
        print(&b, "(");
        printvals(&b, st.args, st.nargs, 0);
        print(&b, sig.nparams>st.nargs ? Str(", ...)") : Str(")"));
        ImGui::AlignTextToFramePadding();
        text("It calls");
        ImGui::SameLine();
        pushmono(g);
        text(finish(&b));
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        text(sig.nresults ? Str("which nothing defines. It's to give") : Str("which nothing defines."));

        swashm_Val vals[countof(g->answers)] = {};
        b32        ok    = 1;
        b32        enter = 0;
        i32        n     = sig.nresults<=countof(vals) ? sig.nresults : 0;
        for (i32 i = 0; i < n; i++) {
            Number v = parsenumber(strof(g->answers[i]), sig.results[i]);
            b32 num  = parsenumber("0", sig.results[i]).ok;
            vals[i]  = numberval(sig.results[i], v.bits);
            ok      &= v.ok || !num;
            if (!num) {
                continue;  // it's null
            }
            ImGui::SameLine();
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(u(g, 90));
            if (!v.ok) {
                ImGui::PushStyleColor(ImGuiCol_Text, pal->red);
            }
            pushmono(g);
            enter |= ImGui::InputText("##value", g->answers[i], sizeof(g->answers[i]),
                                      ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::PopFont();
            if (!v.ok) {
                ImGui::PopStyleColor();
            }
            ImGui::SetItemTooltip("%s", cstr(&a, typenameof(sig.results[i])));
            ImGui::PopID();
        }
        ImGui::SameLine();
        ImGui::Checkbox("every time", &g->always);
        ImGui::SetItemTooltip("Go on at each later call of it, without a stop");
        ImGui::SameLine();
        ImGui::BeginDisabled(!ok);
        if (toggle(g, "Go on", 1, "With this (Enter), while Continue gives zeros") || (enter && ok)) {
            sessionanswer(s, vals, n, g->always);
        }
        ImGui::EndDisabled();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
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
    ImGui::DockBuilderSplitNode(dock, ImGuiDir_Down, 0.34f, &low, &top);
    ImGui::DockBuilderSplitNode(top, ImGuiDir_Right, 0.44f, &dis, &src);
    ImGui::DockBuilderSplitNode(low, ImGuiDir_Left, 0.36f, &vars, &rest);
    ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, 0.48f, &con, &stack);
    for (iz i = 0; i < g->views.len; i++) {
        g->views[i]->docked = 0;
    }
    ImGui::DockBuilderDockWindow("Disassembly", dis);
    ImGui::DockBuilderDockWindow("Locals", vars);
    ImGui::DockBuilderDockWindow("Call Stack", stack);
    ImGui::DockBuilderDockWindow("Breakpoints", stack);
    ImGui::DockBuilderDockWindow("Console", con);
    ImGui::DockBuilderFinish(dock);
    savesoon(g);
}


// Code

// The user moved a view's cursor: the other view follows.
static void lead(Gui *g, View *v)
{
    if (v) {
        g->byinstr = 0;
        leadsource(g, v->file, (i32)v->list.cur+1);
    } else {
        g->byinstr = 1;
        leaddis(g, module(g)->rows[g->dis.cur].at);
    }
}

static void findnext(Gui *g, i32 dir)
{
    Listing *l   = viewlist(g);
    Str      pat = strof(g->find);
    if (l && pat.len) {
        i64 row = listfind(l, g->frame, pat, l->cur, dir);
        if (row >= 0) {
            listgoto(l, row, 0);
            listreveal(l, row, REVEAL_EDGE);
            lead(g, l==&g->dis ? 0 : g->front);
        }
    }
}

static void findbar(Gui *g, Listing *l, b32 on)  // a row above a view's
{
    if (!on) {
        l->find = {};
        return;
    }
    l->find = strof(g->find);
    ImGui::SetCursorPos(v2(ImGui::GetCursorPosX() + u(g, 6), ImGui::GetCursorPosY() + u(g, 4)));
    if (g->findfocus) {
        ImGui::SetKeyboardFocusHere();
        g->findfocus = 0;
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - u(g, 112));
    if (ImGui::InputTextWithHint("##pat", "Find", g->find, sizeof(g->find),
                                 ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll)) {
        findnext(g, ImGui::GetIO().KeyShift ? -1 : 1);
        ImGui::SetKeyboardFocusHere(-1);
    }
    b32 esc = ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape);
    ImGui::SameLine(0, u(g, 2));
    if (iconbutton(g, ICON_UP, "Previous (Shift+F3)", 0)) findnext(g, -1);
    ImGui::SameLine(0, u(g, 2));
    if (iconbutton(g, ICON_DOWN, "Next (F3)", 0)) findnext(g, 1);
    ImGui::SameLine(0, u(g, 2));
    if (iconbutton(g, ICON_CLOSE, "Close (Esc)", 0) || esc) {
        g->finding = 0;
    }
}

static void rowmenu(Gui *g, Listing *l, b32 dis)
{
    if (l->menu) {
        ImGui::OpenPopup("##rowmenu");
    }
    if (ImGui::BeginPopup("##rowmenu")) {
        Can    c = can(g);
        Break *b = cursorbreak(g);
        if (ImGui::MenuItem(dis ? "Go to Source" : "Go to Disassembly", "Ctrl+F11", false, c.mark)) doswitch(g);
        ImGui::Separator();
        if (ImGui::MenuItem("Toggle Breakpoint", "F9", false, c.mark)) dotoggle(g);
        if (b && ImGui::MenuItem(b->off ? "Enable Breakpoint" : "Disable Breakpoint", "Ctrl+F9")) {
            breakoff(g->s, b, !b->off);
        }
        if (ImGui::MenuItem("Run to Cursor", "Ctrl+F10", false, c.step && c.mark)) dorunto(g);
        ImGui::Separator();
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, listselecting(l))) docopy(g);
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
    if (s->stop.halt && s->stop.frames.len) {
        i64 at = m->dbg.frames[s->stop.frames[0].frame].frame.offset;
        r = push(a, r, ListMark{coderow(m, at), g->pal->amber});
    }
    return r;
}

// The path whose last name is under the mouse: of a->b[i].c, a->b if it's
// b. Null if it's no name.
static Str hoverpath(Str s, i32 off)
{
    i32 beg = off;
    i32 end = off;
    if (off<0 || off>=s.len || !hlidchar(s[off])) {
        return {};
    }
    listword(s, &beg, &end);
    if (!hlidstart(s[beg])) {
        return {};  // a number
    }
    for (iz i = beg;;) {
        iz k = i;
        if (k>=2 && s[k-1]==':' && s[k-2]==':') {
            k -= 2;
        } else if (k>=2 && s[k-1]=='>' && s[k-2]=='-') {
            k -= 2;
        } else if (k>=1 && s[k-1]=='.') {
            k -= 1;
        } else {
            break;
        }
        for (; k && s[k-1]==']';) {  // past its indexes
            i32 depth = 0;
            iz  j     = k;
            do {
                j--;
                depth += s[j]==']' ? 1 : s[j]=='[' ? -1 : 0;
            } while (j && depth);
            if (depth) {
                return span(s.data+beg, s.data+end);
            }
            k = j;
        }
        iz n = k;
        for (; n && hlidchar(s[n-1]); n--) {}
        if (n==k || !hlidstart(s[n])) {
            break;
        }
        i   = n;
        beg = (i32)n;
    }
    return span(s.data+beg, s.data+end);
}

static void hovervalue(Gui *g, Listing *l)  // of the name under the mouse
{
    Session *s  = g->s;
    Hover   *h  = &g->hover;
    ImVec2   by = ImGui::GetIO().MouseDelta;
    h->moved = (h->seen==s->stop.n && h->moved) || by.x!=0 || by.y!=0;
    h->seen  = s->stop.n;
    if (!l->hover || l->hoveroff<0 || !h->moved || sessionstate(s)!=AT_STOPPED ||
            !ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows|ImGuiHoveredFlags_Stationary)) {
        return;
    }
    Arena  a    = g->frame;
    Str    row  = l->row(l->ctx, &a, l->hover-1).text;
    Str    path = hoverpath(row, l->hoveroff);
    if (!path.len) {
        return;
    }
    if (h->stop!=s->stop.n || h->frame!=s->stop.frame || h->path!=path) {
        h->mem   = newarena(g->hovermem);
        h->stop  = s->stop.n;
        h->frame = s->stop.frame;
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
        textcol(r->why.len ? g->pal->dim : g->pal->hl[HL_NUMBER], r->why.len ? r->why : r->value);
        textcol(g->pal->dim, r->type);
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// Bring a source to the front. It takes the focus only from another source:
// a step from the disassembly leaves the focus there. (A dock node also
// selects the tab of the window with the focus, over this.)
static void showtab(Gui *g, char const *title)
{
    ImGuiWindow *w = ImGui::FindWindowByName(title);
    if (g->view==LEAD_SRC && !g->con.focused && !ImGui::GetIO().WantTextInput) {
        ImGui::SetNextWindowFocus();
    }
    if (w && w->DockNode && w->DockNode->TabBar) {
        w->DockNode->TabBar->NextSelectedTabId = w->TabId;
    }
}

static void drawsource(Gui *g, iz i, ImGuiDockNode *mid)
{
    View *v = g->views[i];
    if (!v->open || v->file<0) {
        v->docked = v->open = 0;
        g->front  = g->front==v ? 0 : g->front;
        return;
    }
    if (!v->docked && mid) {
        ImGui::SetNextWindowDockID(mid->ID, ImGuiCond_Always);
        v->docked = 1;
    }
    Arena   a = g->frame;
    Source *s = sourceof(g, v->file);
    Buf     b(&a, 64);
    print(&b, basename(v->path));
    print(&b, s->newer ? Str(" (newer)") : Str{});
    print(&b, "###src");
    print(&b, (i64)i);
    char *title = cstr(&a, finish(&b));
    bool  open  = 1;
    if (v->front) {
        v->front = 0;
        g->front = v;
        showtab(g, title);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    b32 on = ImGui::Begin(title, &open, ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollbar|
                          ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    if (ImGui::BeginItemTooltip()) {
        text(s->path);
        if (s->newer) {
            textcol(g->pal->dim, "It was changed after the module was built, so lines may be off.");
        }
        ImGui::EndTooltip();
    }
    if (on) {
        Listing *l = &v->list;
        l->nrows  = sourcelines(s);
        l->labelw = 4;
        for (i64 n = l->nrows; n >= 10000; n /= 10) {
            l->labelw++;
        }
        l->ruler = srcruler(g, &a, v->file);
        if (l->cur >= l->nrows) {
            listgoto(l, 0, 0);
        }
        findbar(g, l, g->finding==LEAD_SRC && g->front==v);
        pushmono(g);
        i64 was = l->cur;
        drawlisting(g->pal, a, l, "##rows", g->scale);
        ImGui::PopFont();
        hovervalue(g, l);
        if (l->focused) {
            g->front = v;
            g->view  = LEAD_SRC;
        }
        if (l->toggle) {
            breaktoggle(g->s, v->file, (i32)l->toggle);
        }
        if (l->moved && (l->cur!=was || g->lead!=LEAD_SRC)) {
            lead(g, v);
        }
        rowmenu(g, l, 0);
    }
    ImGui::End();
    if (!open) {
        v->open = 0;
        g->front = g->front==v ? 0 : g->front;
    }
}

static void drawdisasm(Gui *g)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    b32 on = ImGui::Begin("Disassembly", 0, ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    Module *m = module(g);
    if (on && m) {
        Arena    a = g->frame;
        Listing *l = &g->dis;
        l->nrows  = m->rows.len;
        l->labelw = hexdigits((u64)m->dbg.wasm.len)>6 ? hexdigits((u64)m->dbg.wasm.len) : 6;
        l->ruler  = disruler(g, &a);
        findbar(g, l, g->finding==LEAD_DIS);
        pushmono(g);
        i64 was = l->cur;
        drawlisting(g->pal, a, l, "##rows", g->scale);
        ImGui::PopFont();
        g->view = l->focused ? (i32)LEAD_DIS : g->view;
        if (l->toggle && m->rows[l->toggle-1].kind==CODE_INSN) {
            breaktoggleat(g->s, m->rows[l->toggle-1].at);
        }
        if (l->moved && (l->cur!=was || g->lead!=LEAD_DIS)) {
            lead(g, 0);
        }
        rowmenu(g, l, 1);
    }
    ImGui::End();
}


// Lists

static ImGuiTableFlags const tableflags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_Resizable |
                                          ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY;

// A cell's text, which shows whole under the mouse if it doesn't fit.
static void cell(Gui *g, u32 color, Str s)
{
    f32 room = ImGui::GetContentRegionAvail().x;
    textcol(color, s);
    if (ImGui::GetItemRectSize().x>room && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(u(g, 700));
        text(s);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

static void drawvar(Gui *g, VarRows *v, iz i)
{
    Palette *pal = g->pal;
    Arena    a   = g->frame;
    DwRow   *r   = &v->rows[i];
    ImGui::PushID((i32)i);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGuiTreeNodeFlags nf = ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_NoTreePushOnOpen |
        ImGuiTreeNodeFlags_FramePadding |
        (r->kids ? ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_OpenOnDoubleClick
                 : ImGuiTreeNodeFlags_Leaf);
    f32 in = (f32)r->depth*u(g, 16) + 1;
    ImGui::Indent(in);
    if (r->more) {
        ImGui::BeginDisabled(!r->path.data);
        if (ImGui::SmallButton(r->path.data ? "More..." : "There is more than fits here")) {
            iz most = 0;
            for (iz k = 0; k < g->s->open.len; k++) {
                most = g->s->open[k].path==r->path ? g->s->open[k].most : most;
            }
            sessionexpand(g->s, r->path, most + 4*DW_LEVEL);
        }
        ImGui::EndDisabled();
        ImGui::Unindent(in);
        ImGui::PopID();
        return;
    }
    ImGui::SetNextItemOpen(r->open);
    b32 open = ImGui::TreeNodeEx("##row", nf, "%s", cstr(&a, r->name));
    if (r->kids && open!=!!r->open) {
        sessionexpand(g->s, r->path, open ? (iz)DW_LEVEL : 0);
    }
    if (ImGui::BeginPopupContextItem("##menu")) {
        if (ImGui::MenuItem("Copy Value")) ImGui::SetClipboardText(cstr(&a, r->value));
        if (ImGui::MenuItem("Copy Name"))  ImGui::SetClipboardText(cstr(&a, r->path.data ? r->path : r->name));
        ImGui::EndPopup();
    }
    ImGui::Unindent(in);
    ImGui::TableNextColumn();
    cell(g, r->why.len ? pal->dim : v->changed[i] ? pal->changed : pal->text, r->why.len ? r->why : r->value);
    ImGui::TableNextColumn();
    cell(g, pal->dim, r->type);
    ImGui::PopID();
}

static void drawlocals(Gui *g)
{
    if (!ImGui::Begin("Locals", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    VarRows  *v = sessionvars(g->s);
    DbgFrame *f = sessionlooks(g->s);
    if (!f) {
        textcol(g->pal->dim, "The variables, once it's stopped");
    } else if (!v->rows.len) {
        textcol(g->pal->dim, f->call<0 && !f->name.len ? Str("No variables") : Str("No variables here"));
    } else if (ImGui::BeginTable("##vars", 3, tableflags|ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Name",  0, 0.32f);
        ImGui::TableSetupColumn("Value", 0, 0.42f);
        ImGui::TableSetupColumn("Type",  0, 0.26f);
        ImGui::TableHeadersRow();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(u(g, 2), u(g, 1)));
        pushmono(g);
        ImGuiListClipper clip;
        clip.Begin((i32)v->rows.len);
        while (clip.Step()) {
            for (i32 i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                drawvar(g, v, i);
            }
        }
        ImGui::PopFont();
        ImGui::PopStyleVar();
        ImGui::EndTable();
    }
    ImGui::End();
}

static void drawstack(Gui *g)
{
    Stop *s = &g->s->stop;
    if (!ImGui::Begin("Call Stack", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    if (!s->halt) {
        textcol(g->pal->dim, "The functions that it's in, once it's stopped");
    } else if (ImGui::BeginTable("##stack", 3, tableflags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##at", ImGuiTableColumnFlags_WidthFixed|ImGuiTableColumnFlags_NoResize, u(g, 16));
        ImGui::TableSetupColumn("Function", 0, 0.62f);
        ImGui::TableSetupColumn("Place", 0, 0.38f);
        ImGui::TableHeadersRow();
        pushmono(g);
        ImGuiListClipper clip;
        clip.Begin((i32)s->frames.len);
        while (clip.Step()) {
            for (i32 i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                Arena             a  = g->frame;
                DbgFrame         *f  = &s->frames[i];
                swashm_DebugFrame *w = &module(g)->dbg.frames[f->frame];
                ImGui::PushID(i);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (!i || i==s->frame) {
                    ImVec2 p = ImGui::GetCursorScreenPos();
                    f32    h = ImGui::GetTextLineHeight();
                    listmarks(g->pal, ImGui::GetWindowDrawList(), p.x+h/2-1, p.y+h/2, h, g->scale,
                              i ? (u32)MARK_CALLER : (u32)MARK_STOP, 0);
                }
                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_Text, f->own ? g->pal->text : g->pal->dim);
                Str name = concat(&a, clone(&a, framename(g->s, &a, i)), "##f");
                if (ImGui::Selectable(cstr(&a, name), i==s->frame, ImGuiSelectableFlags_SpanAllColumns)) {
                    sessionframe(g->s, i);
                }
                ImGui::TableNextColumn();
                Buf p(&a, 128);
                if (f->file >= 0) {
                    print(&p, basename(module(g)->dbg.src.files[f->file].path));
                    print(&p, ":");
                    print(&p, (i64)f->line);
                } else if (w->frame.offset > 0) {
                    print(&p, "0x");
                    printhex(&p, (u64)w->frame.offset, 6);
                }
                text(finish(&p));
                ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        ImGui::PopFont();
        ImGui::EndTable();
    }
    ImGui::End();
}

static void drawbreaks(Gui *g)
{
    Palette *pal = g->pal;
    Session *s   = g->s;
    if (!ImGui::Begin("Breakpoints", 0, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    if (!s->breaks.len) {
        textcol(pal->dim, "F9, or a click beside a line, sets a breakpoint");
    } else if (ImGui::BeginTable("##breaks", 3, tableflags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##on", ImGuiTableColumnFlags_WidthFixed|ImGuiTableColumnFlags_NoResize);
        ImGui::TableSetupColumn("Place", 0, 0.35f);
        ImGui::TableSetupColumn("Line", 0, 0.65f);
        ImGui::TableHeadersRow();
        Break *remove = 0;
        for (iz i = 0; i < s->breaks.len; i++) {
            Arena  a = g->frame;
            Break *b = &s->breaks[i];
            ImGui::PushID(b->id);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool on = !b->off;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, v2(u(g, 1), u(g, 1)));
            if (ImGui::Checkbox("##on", &on)) {
                breakoff(s, b, !on);
            }
            ImGui::PopStyleVar();
            ImGui::TableNextColumn();
            Buf p(&a, 128);
            if (b->at) {
                print(&p, "0x");
                printhex(&p, (u64)b->at, 6);
            } else {
                print(&p, basename(b->path));
                print(&p, ":");
                print(&p, (i64)breakline(b));
            }
            print(&p, "##place");
            pushmono(g);
            b32 dim = b->off || (!b->at && !b->stop);
            ImGui::PushStyleColor(ImGuiCol_Text, dim ? pal->dim : pal->text);
            if (ImGui::Selectable(cstr(&a, finish(&p)), g->breaksel==b->id,
                                  ImGuiSelectableFlags_SpanAllColumns|ImGuiSelectableFlags_AllowOverlap)) {
                g->breaksel = b->id;
                if (b->at) {
                    gotocode(g, b->at);
                    lead(g, 0);
                } else {
                    gotosource(g, b->file, breakline(b));
                    setlinks(g, b->file, breakline(b));
                }
            }
            if (ImGui::BeginPopupContextItem("##menu")) {
                if (ImGui::MenuItem("Remove", "Delete")) remove = b;
                if (ImGui::MenuItem(b->off ? "Enable" : "Disable")) breakoff(s, b, !b->off);
                ImGui::EndPopup();
            }
            if (g->breaksel==b->id && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
                    ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
                remove = b;
            }
            ImGui::TableNextColumn();
            if (b->at) {
                text(trim(fromswashm(guestline(module(g)->guest,
                     module(g)->rows[coderow(module(g), b->at)].ref))));
            } else if (!b->stop) {
                text("There is no code here");
            } else {
                Source *src = b->file<0 ? 0 : sourceof(g, b->file);
                text(src ? dbgtext(sourceline(src, b->stop)) : b->text);
            }
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (remove) {
            breakremove(s, remove);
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
    if (g->infocus && n) {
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
    return s;
}

static void coninput(Gui *g)  // the row below the text
{
    Session *s    = g->s;
    b32      take = sessiontakes(s);
    f32      w    = u(g, 44);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 2*w - u(g, 14));
    pushmono(g);
    ImGui::BeginDisabled(!take);
    char const *hint = take                                      ? "Standard input"
                     : s->phase==PHASE_NONE || s->phase==PHASE_OVER ? "Standard input, once it runs"
                     : s->cmd.input.data ? "Its standard input is a file" : "Its standard input is at its end";
    if (g->inputfocus && take) {
        ImGui::SetKeyboardFocusHere();
    }
    g->inputfocus = 0;
    Arena a    = g->frame;
    Str   was  = clone(&a, strof(g->input));
    b32  enter = ImGui::InputTextWithHint("##in", hint, g->input, sizeof(g->input),
                                          ImGuiInputTextFlags_EnterReturnsTrue);
    g->infocus = ImGui::IsItemActive();
    ImGuiInputTextState *state = ImGui::GetInputTextState(ImGui::GetItemID());
    if (g->pasted.len) {
        Str line = strof(g->input);  // what was there, and then the paste's rest
        sessioninput(s, concat(&a, was, g->pasted));
        setfield(g->input, countof(g->input), clone(&a, line.len>=was.len ? cuthead(line, was.len) : Str{}));
        if (state) {
            state->ReloadUserBufAndMoveToEnd();
        }
        g->pasted = {};
    }
    if (enter) {
        sessioninput(s, concat(&a, clone(&a, strof(g->input)), "\n"));
        g->input[0] = 0;
        ImGui::SetKeyboardFocusHere(-1);
    }
    b32 end = g->infocus && !g->input[0] && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_Z);
    ImGui::PopFont();
    ImGui::SameLine(0, u(g, 4));
    if (ImGui::Button("EOF", v2(w, 0)) || end) {
        sessioneof(s);
    }
    ImGui::SetItemTooltip("%s", "End its standard input (Ctrl+Z)");
    ImGui::EndDisabled();
    ImGui::SameLine(0, u(g, 2));
    if (ImGui::Button("Clear", v2(w, 0))) {
        conclear(&s->con);
    }
}

static void drawconsole(Gui *g)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, v2(0, 0));
    b32 on = ImGui::Begin("Console", 0, ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    if (!on) {
        g->infocus = 0;
        ImGui::End();
        return;
    }
    Listing *l = &g->con;
    Console *c = &g->s->con;
    i64      n = c->lines.len;
    n -= n>1 && !conline(c, n-1).len;  // nothing is on the last one yet
    if (c->dropped != g->condropped) {
        i64 d = c->dropped - g->condropped;
        g->condropped = c->dropped;
        l->cur    = l->cur>d    ? l->cur-d    : 0;
        l->anchor = l->anchor>d ? l->anchor-d : 0;
        l->y      = l->y>d*l->rowh ? l->y-d*l->rowh : 0;
    }
    if (l->cur>=n || l->anchor>=n) {
        listgoto(l, 0, 0);
    }
    if (g->conlines!=c->changes && (g->constick || n<g->con.end)) {
        listreveal(l, n-1, REVEAL_LAST);
    }
    g->conlines = c->changes;
    l->nrows  = n;
    l->labelw = -1;  // no gutter
    f32 foot = ImGui::GetFrameHeight() + u(g, 8);
    ImGui::BeginChild("##out", v2(0, -foot));
    pushmono(g);
    drawlisting(g->pal, g->frame, l, "##rows", g->scale);
    ImGui::PopFont();
    if (l->menu) {
        ImGui::OpenPopup("##conmenu");
    }
    if (ImGui::BeginPopup("##conmenu")) {
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, listselecting(l))) copyselected(g, l);
        if (ImGui::MenuItem("Select All")) {
            l->anchor    = 0;
            l->anchoroff = 0;
            l->cur       = n - 1;
            l->off       = (i32)conline(c, n-1).len;
        }
        if (ImGui::MenuItem("Clear")) conclear(c);
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    g->constick = l->end >= l->nrows;
    f32 y = ImGui::GetCursorPosY() + u(g, 4) - ImGui::GetStyle().ItemSpacing.y;
    ImGui::SetCursorPos(v2(u(g, 6), y));
    coninput(g);
    ImGui::End();
}


// Popups

static b32 beginpopup(Gui *g, char const *title, i32 which, f32 w, f32 h)
{
    if (g->popup == which) {
        g->popup = POP_NONE;
        ImGui::OpenPopup(title);
    }
    ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(v2(vp->Pos.x+vp->Size.x/2, vp->Pos.y+u(g, 90)), ImGuiCond_Appearing, v2(0.5f, 0));
    ImGui::SetNextWindowSize(v2(u(g, w), h>0 ? u(g, h) : 0));
    return ImGui::BeginPopup(title, ImGuiWindowFlags_NoSavedSettings);
}

static void popfiles(Gui *g)  // any of the module's sources
{
    if (!beginpopup(g, "##files", POP_FILES, 640, 420)) {
        return;
    }
    Module *m = module(g);
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-1);
    b32 enter = ImGui::InputTextWithHint("##name", "Part of a source's name", g->wanted, sizeof(g->wanted),
                                         ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::BeginChild("##list");
    Str want = strof(g->wanted);
    i32 pick = -1;
    i32 seen = 0;
    for (i32 pass = 0; m && pass<2; pass++) {  // the user's own come first
        for (iz i = 0; i<m->dbg.src.files.len && seen<1000; i++) {
            LineFile *f  = &m->dbg.src.files[i];
            Arena     a  = g->frame;
            b32       is = !want.len;
            for (iz k = 0; k+want.len<=f->path.len && !is; k++) {
                is = equalfold(takehead(cuthead(f->path, k), want.len), want);
            }
            if (!is || f->own!=!pass) {
                continue;
            }
            seen++;
            pick = enter && pick<0 ? (i32)i : pick;
            ImGui::PushID((i32)i);
            ImGui::PushStyleColor(ImGuiCol_Text, f->own ? g->pal->text : g->pal->dim);
            if (ImGui::Selectable("##file", false, ImGuiSelectableFlags_AllowOverlap)) {
                pick = (i32)i;
            }
            ImGui::SameLine(0, 0);
            text(basename(f->path));
            ImGui::PopStyleColor();
            ImGui::SameLine(u(g, 200));
            textcol(g->pal->dim, f->path);
            ImGui::PopID();
            (void)a;
        }
    }
    if (!seen) {
        textcol(g->pal->dim, m && !m->dbg.src.files.len ? Str("This module has no debug info") : Str("None"));
    }
    ImGui::EndChild();
    if (pick >= 0) {
        View *v = opensource(g, pick, 1, 1);
        g->view = v ? (i32)LEAD_SRC : g->view;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void popgoto(Gui *g)
{
    if (!beginpopup(g, "##goto", POP_GOTO, 320, 0)) {
        return;
    }
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-1);
    b32 dis = g->view == LEAD_DIS;
    if (ImGui::InputTextWithHint("##where", dis ? "Offset in the module, in hex" : "Line, or 0x and an offset",
                                 g->wanted, sizeof(g->wanted), ImGuiInputTextFlags_EnterReturnsTrue)) {
        Arena  a    = g->frame;
        Str    want = trim(strof(g->wanted));
        b32    hex  = want.len>2 && want[0]=='0' && lowercase(want[1])=='x';
        Number v    = parsewhole(dis && !hex ? concat(&a, "0x", want) : want, 32);
        if (v.ok && (dis || hex)) {
            gotocode(g, (i64)v.bits);
            lead(g, 0);
        } else if (v.ok && g->front && v.bits) {
            i32 most = sourcelines(sourceof(g, g->front->file));
            i32 line = v.bits<(u64)most ? (i32)v.bits : most;
            gotosource(g, g->front->file, line);
            leadsource(g, g->front->file, line);
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void popkeys(Gui *g)
{
    static struct { char const *key; char const *what; } keys[] = {
        {"F5", "Go, or continue"},          {"F6, Ctrl+Break", "Break: stop where it is"},
        {"Shift+F5", "Stop: end it"},       {"Ctrl+Shift+F5", "Restart, with the module as it is now"},
        {"F10", "Step over"},               {"F11", "Step into"},
        {"Shift+F11", "Step out"},          {"Ctrl+F10", "Run to the cursor"},
        {"F9", "Set or remove a breakpoint"}, {"Ctrl+F9", "Switch it off or on"},
        {"Ctrl+Shift+F9", "Remove them all"}, {"Ctrl+F11", "Go to the other view, at the same place"},
        {"Ctrl+F, F3, Shift+F3", "Find, next, previous"}, {"Ctrl+G", "Go to a line or an offset"},
        {"Ctrl+O, Ctrl+P", "Open a module, a source of it"}, {"Ctrl+L", "Edit the command"},
        {"Ctrl+`", "Type into standard input"}, {"Ctrl+Z", "End it, in that field"},
        {"Ctrl+=, Ctrl+-, Ctrl+0", "Larger, smaller, as it was"},
    };
    if (!beginpopup(g, "##keys", POP_KEYS, 520, 0)) {
        return;
    }
    if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("##key", 0, 0.42f);
        ImGui::TableSetupColumn("##what", 0, 0.58f);
        for (iz i = 0; i < countof(keys); i++) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            text(strof(keys[i].key));
            ImGui::TableNextColumn();
            textcol(g->pal->dim, strof(keys[i].what));
        }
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

static void dokeys(Gui *g)
{
    ImGuiInputFlags all = ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverActive;
    ImGuiInputFlags rep = all | ImGuiInputFlags_Repeat;
    ImGuiInputFlags low = ImGuiInputFlags_RouteGlobal;
    Session        *s   = g->s;
    Can             c   = can(g);
    if (ImGui::Shortcut(ImGuiKey_F5, all) && c.go) dogo(g, GO_ON);
    if (ImGui::Shortcut(ImGuiMod_Shift|ImGuiKey_F5, all) && c.stop) sessionstop(s);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_F5, all) && g->command[0]) dorestart(g);
    if (ImGui::Shortcut(ImGuiKey_F6, all) && c.pause) sessionpause(s);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Pause, all) && c.pause) sessionpause(s);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Alt|ImGuiKey_Pause, all) && c.pause) sessionpause(s);
    if (ImGui::Shortcut(ImGuiKey_F10, rep) && c.step) dogo(g, GO_OVER);
    if (ImGui::Shortcut(ImGuiKey_F11, rep) && c.step) dogo(g, GO_INTO);
    if (ImGui::Shortcut(ImGuiMod_Shift|ImGuiKey_F11, rep) && c.out) dogo(g, GO_OUT);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_F10, all) && c.step) dorunto(g);
    if (ImGui::Shortcut(ImGuiKey_F9, all)) dotoggle(g);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_F9, all)) {
        Break *b = cursorbreak(g);
        if (b) {
            breakoff(s, b, !b->off);
        }
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_F9, all)) breaksclear(s);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_F11, all)) doswitch(g);
    if (ImGui::Shortcut(ImGuiMod_Alt|ImGuiKey_KeypadMultiply, all)) sessionframe(s, s->stop.frame);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_O, all)) doopen(g);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_P, all) && module(g)) begintext(g, POP_FILES);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_G, all) && viewlist(g)) begintext(g, POP_GOTO);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_L, all)) g->cmdfocus = 1;
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_GraveAccent, all)) g->inputfocus = 1;
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_F, all) && viewlist(g)) beginfind(g);
    if (ImGui::Shortcut(ImGuiKey_F1, all)) g->popup = POP_KEYS;
    if (ImGui::Shortcut(ImGuiKey_F3, rep)) findnext(g, 1);
    if (ImGui::Shortcut(ImGuiMod_Shift|ImGuiKey_F3, rep)) findnext(g, -1);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_C, low)) docopy(g);
    f32 z = ImGui::GetIO().KeyCtrl ? ImGui::GetIO().MouseWheel : 0;
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Equal, rep) || z>0) dozoom(g, g->zoom+0.1f);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Minus, rep) || z<0) dozoom(g, g->zoom-0.1f);
    if (ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_0, all)) dozoom(g, 1);
}

// What is where the sources go, while none is open.
static void drawnothing(Gui *g, ImGuiDockNode *mid)
{
    i32 at = sessionstate(g->s);
    for (iz i = 0; i < g->views.len; i++) {
        if (g->views[i]->open) {
            return;
        }
    }
    if (!mid || at==AT_LOADING) {
        return;
    }
    ImGui::SetNextWindowPos(v2(mid->Pos.x+mid->Size.x/2, mid->Pos.y+mid->Size.y/2), 0, v2(0.5f, 0.5f));
    if (ImGui::Begin("##nothing", 0, ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoDocking|
                     ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_AlwaysAutoResize|
                     ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoBackground)) {
        Session *s = g->s;
        Module  *m = module(g);
        if (m) {
            textcol(g->pal->dim, m->nolines.len ? Str("This module has no debug info. Compile it and link it with -g\n"
                                                      "to see its source here.")
                                                : Str("Ctrl+P opens one of the module's sources."));
        } else {
            textcol(g->pal->dim, "Open a module (Ctrl+O), drop one here, or type its command above.");
        }
        for (iz i = 0; i<s->recent.len && !m; i++) {
            Arena a = g->frame;
            if (ImGui::TextLink(cstr(&a, s->recent[i]))) {
                sessionchoose(s, s->recent[i]);
                break;
            }
        }
    }
    ImGui::End();
}

static void drawui(Gui *g)
{
    catchup(g);
    dokeys(g);
    catchup(g);
    drawmenus(g);
    drawtoolbar(g);
    drawnotice(g);
    drawanswer(g);
    drawstatus(g);
    ImGuiID dock = ImGui::GetID("dock");
    drawlayout(g, dock);
    ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());
    catchup(g);
    ImGuiDockNode *mid = ImGui::DockBuilderGetCentralNode(dock);
    for (iz i = 0; i < g->views.len; i++) {
        drawsource(g, i, mid);
    }
    drawdisasm(g);
    drawlocals(g);
    drawstack(g);
    drawbreaks(g);
    drawconsole(g);
    drawnothing(g, mid);
    popfiles(g);
    popgoto(g);
    popkeys(g);
    popabout(g);
}
