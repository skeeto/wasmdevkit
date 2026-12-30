// window.cpp: the window's frames and events, and what is kept of it
//
// A frame is drawn as there is something new to show, and otherwise none
// (sched.cpp). The platform calls the gui_* functions for what happens.
//
// This is free and unencumbered software released into the public domain.


// Settings
//
// The window's are in layout.ini: what is ours in lines of KEY=VALUE, then
// what ImGui has of the panes. A module's own are elsewhere (session.cpp).

static Str const LAYOUT_PANES = "[panes]\n";

static Str layoutfile(Gui *g, Arena *a)
{
    return g->s->settings.len ? join(a, g->s->settings, "layout.ini") : Str{};
}

static void savelayout(Gui *g)
{
    Arena a    = g->frame;
    Str   file = layoutfile(g, &a);
    g->save.due = 0;
    if (!file.len) {
        return;
    }
    // Another window may have added recent modules meanwhile
    for (Str t = os_readfile(g->os, &a, file); t.len && !startswith(t, LAYOUT_PANES);) {
        Pair p = cutpair(&a, t);
        if (p.key == "recent") {
            sessionrecent(g->s, p.value);
        }
        t = p.rest;
    }
    Buf b(&a);
    if (g->geom.ok) {
        printpair(&b, "x",   (i64)g->geom.x);
        printpair(&b, "y",   (i64)g->geom.y);
        printpair(&b, "w",   (i64)g->geom.w);
        printpair(&b, "h",   (i64)g->geom.h);
        printpair(&b, "max", (i64)g->geom.max);
    }
    printpair(&b, "inw",    (i64)g->size.x);
    printpair(&b, "inh",    (i64)g->size.y);
    printpair(&b, "theme",  (i64)g->theme);
    printpair(&b, "zoom",   (i64)g->zoom);
    printpair(&b, "follow", (i64)g->follow);
    printpair(&b, "hex",    (i64)g->s->hex);
    for (iz i = 0; i < g->s->recent.len; i++) {
        printpair(&b, "recent", g->s->recent[i]);
    }
    uz          n     = 0;
    char const *panes = ImGui::SaveIniSettingsToMemory(&n);
    print(&b, LAYOUT_PANES);
    print(&b, Str{(u8 *)panes, (iz)n});
    b32 ok = os_writefile(g->os, a, file, finish(&b));
    retried(&g->save, ok, os_ticks(g->os));
}

// Returns what ImGui is to have, null if nothing was saved.
static Str loadlayout(Gui *g, Arena *a)
{
    Str file = layoutfile(g, a);
    Str t    = file.len ? os_readfile(g->os, a, file) : Str{};
    while (t.len && !startswith(t, LAYOUT_PANES)) {
        Pair p = cutpair(a, t);
        i32  v = (i32)parseint(p.value).val;
        t = p.rest;
        if (p.key == "x") {
            g->geom.x = v;
        } else if (p.key == "y") {
            g->geom.y = v;
        } else if (p.key == "w") {
            g->geom.w = v;
        } else if (p.key == "h") {
            g->geom.h  = v;
            g->geom.ok = g->geom.w>=200 && v>=200;
        } else if (p.key == "max") {
            g->geom.max = v;
        } else if (p.key == "inw") {
            g->size.x = (f32)v;
        } else if (p.key == "inh") {
            g->size.y = (f32)v;
        } else if (p.key == "theme") {
            g->theme = v>=0 && v<THEME_COUNT ? v : (i32)THEME_SYSTEM;
        } else if (p.key == "zoom") {
            g->zoom = zoomfit(v);
        } else if (p.key == "follow") {
            g->follow = v != 0;
        } else if (p.key == "hex") {
            sessionhex(g->s, v!=0);
        } else if (p.key == "recent") {
            sessionrecent(g->s, p.value);
        }
    }
    return t.len ? cuthead(t, LAYOUT_PANES.len) : Str{};
}


// Frames

static void frame(Gui *g)
{
    os_guinewframe(g->os);
    ImGuiIO &io = ImGui::GetIO();
    os_guikeyrepeat(g->os, &io.KeyRepeatDelay, &io.KeyRepeatRate);
    #if WASM_DEBUG_SCRIPT
    io.KeyRepeatDelay = 1e9f;  // a script's key is pressed once, though a frame may take long
    #endif
    io.MouseDoubleClickTime    = os_guidoubleclick(g->os);
    io.MouseSingleClickDelay   = io.MouseDoubleClickTime + 0.1f;  // as ImGui asks for
    io.MouseDoubleClickMaxDist = 6*g->scale;
    ImGui::NewFrame();
    if (MACKEYS && io.KeySuper) {
        io.InputQueueCharacters.resize(0);  // Ctrl types nothing, but Ctrl+` has a character
    }
    drawui(g, g->frame);
    ImGui::Render();
    if (io.WantSaveIniSettings) {
        io.WantSaveIniSettings = 0;
        savesoon(g);
    }
}

static void gui_frame(Gui *g)
{
    Sched *s = &g->sched;
    if (!g->opened || !schedbegin(s)) {
        return;
    }
    s->now = os_ticks(g->os);
    ImGuiIO &io = ImGui::GetIO();
    if (s->now-g->timers.lastkey >= CARET_STOP) {
        io.ConfigInputTextCursorBlink = 0;
    }
    frame(g);
    u32 busy = uiscan();
    g->layoutstreak = busy&BUSY_LAYOUT ? g->layoutstreak+1 : 0;
    if (g->layoutstreak > 4) {
        busy &= ~(u32)BUSY_LAYOUT;
    }
    uideadlines(&g->timers, s);
    Frame f = schedend(s, drawhash(ImGui::GetDrawData()), busy);
    if (f.keyup) {
        uikeysup();
    }
    os_guipresent(g->os, f.present ? PRESENT_SHOW : PRESENT_NONE, g->pal->clear);
}

static void gui_input(Gui *g, i32 kind)
{
    g->sched.now = os_ticks(g->os);
    schedinput(&g->sched);
    if (kind == INPUT_KEY) {
        schedkey(&g->sched, g->sched.now);
        g->timers.lastkey = g->sched.now;
        ImGui::GetIO().ConfigInputTextCursorBlink = 1;
    } else if (kind==INPUT_FOCUS && g->opened) {
        sessionviews(g->s);  // which the user may come from, in an editor
    }
}

// What isn't only for a frame: the session's work, which goes on though
// nothing is drawn, and the settings.
static void work(Gui *g)
{
    i64 now = os_ticks(g->os);
    if (sessiontick(g->s, now)) {
        scheddirty(&g->sched);
    }
    if (g->save.due && now>=g->save.due) {
        savelayout(g);
    }
}

static i64 timeout(Gui *g)  // microseconds to wait for an event, -1 for good
{
    i64 us    = schedtimeout(&g->sched);
    i64 now   = g->sched.now;
    i64 due[] = {sessiondue(g->s, now), g->save.due};
    for (iz i = 0; i < countof(due); i++) {
        i64 left = due[i]>now ? due[i]-now : 0;
        us = due[i] && (us<0 || left<us) ? left : us;
    }
    return us;
}

static void gui_tick(Gui *g)
{
    work(g);
    g->sched.now = os_ticks(g->os);
    if (scheddue(&g->sched)) {
        gui_frame(g);
    }
}

static void gui_wake(Gui *g)
{
    if (g->opened) {
        sessionpoll(g->s);
        scheddirty(&g->sched);
    }
}

static void gui_scale(Gui *g, f32 scale)  // it may be on another display
{
    g->scale = scale;
    applytheme(g);
    if (g->opened) {
        g->sched.pace = os_guirefresh(g->os);
    }
}

static void gui_systheme(Gui *g, b32 dark)
{
    g->sysdark = dark;
    if (g->opened) {
        applytheme(g);
    }
}

static void gui_placed(Gui *g, WinGeom at)
{
    if (g->opened) {
        g->geom = at;
        savesoon(g);
    }
}

static i32 sourceat(Gui *g, Arena a, Str path)  // the module's source that a file is, or -1
{
    for (i32 i = 0; module(g) && i<module(g)->dbg.src.files.len; i++) {
        Str name = basename(module(g)->dbg.src.files[i].path);
        if (samepath(name, basename(path)) && samepath(sourceof(g, a, i)->path, path)) {
            return i;
        }
    }
    return -1;
}

static void gui_open(Gui *g, Str path)  // a file, dropped on the window
{
    i32 source = sourceat(g, g->frame, path);
    if (source >= 0) {
        jump(g, g->frame, {source, 0, 0}, 1);
    } else {
        sessionchoose(g->s, path);
    }
    scheddirty(&g->sched);
}

static void gui_tell(Gui *g, Str text)
{
    sessiontell(g->s, text);
    scheddirty(&g->sched);
}

static void gui_force(Gui *g)              { schedforce(&g->sched); }
static void gui_minimized(Gui *g, b32 on)  { schedminimize(&g->sched, on); }
static void gui_close(Gui *g)              { g->quit = 1; }

enum : i32 { CLOSE_MS = 300 };  // for the guest to end, at the end

static void gui_end(Gui *g)  // at once, as there's no way back to the loop
{
    savelayout(g);
    sessionclose(g->s, CLOSE_MS);
}

static Str titleof(Gui *g, Arena *a)
{
    static Str const what[] = {"", " (loading)", "", " (running)", " (paused)", " (stopping)"};
    Module *m = g->s->mod;
    Str     r = m ? concat(a, basename(m->path), what[sessionstate(g->s)]) : Str{};
    return r.len ? concat(a, r, " - wasm-debug") : Str("wasm-debug");
}

static void settitle(Gui *g, Arena scratch)
{
    Str is = utf8head(titleof(g, &scratch), countof(g->title)-1);
    if (is != strof(g->title)) {
        setfield(g->title, countof(g->title), is);
        os_guititle(g->os, scratch, is);
    }
}

static void loop(Gui *g)
{
    Sched *s = &g->sched;
    while (!g->quit) {
        s->now = os_ticks(g->os);
        if (!os_guiwait(g->os, timeout(g))) {
            break;
        }
        work(g);
        s->now = os_ticks(g->os);
        if (scheddue(s)) {
            gui_frame(g);
        }
        settitle(g, g->frame);
    }
}

#if WASM_DEBUG_SCRIPT
static i32 script(Gui *g);
#endif

// Whether the panes' tree is one that ImGui can build, which it doesn't check
// itself: each node comes after the one that it's a part of, and has two parts
// or none. The file may have been edited, or be damaged.
static b32 goodlayout(Str panes)
{
    enum : i32 { MOST = 64 };
    struct Node { u64 id; i32 parts; b32 split; } nodes[MOST];
    i32 n   = 0;
    b32 mid = 0;
    while (panes.len) {
        Cut line = cut(panes, '\n');
        Str s    = trim(line.head);
        panes = line.tail;
        if (!startswith(s, "DockNode") && !startswith(s, "DockSpace")) {
            continue;
        }
        iz  id   = find(s, " ID=0x");
        iz  up   = find(s, " Parent=0x");
        u64 self = id<0 ? 0 : parsewhole(cut(cuthead(s, id+4), ' ').head, 32).bits;
        u64 of   = up<0 ? 0 : parsewhole(cut(cuthead(s, up+8), ' ').head, 32).bits;
        i32 k    = 0;
        for (; k<n && nodes[k].id!=of; k++) {}
        if (!self || n==MOST || (up>=0 && (k==n || ++nodes[k].parts>2))) {
            return 0;
        }
        for (i32 i = 0; i < n; i++) {
            if (nodes[i].id == self) {
                return 0;
            }
        }
        nodes[n++] = {self, 0, find(s, " Split=X")>=0 || find(s, " Split=Y")>=0};
        mid |= find(s, " CentralNode=1") >= 0;
    }
    for (i32 i = 0; i < n; i++) {
        if (nodes[i].parts!=(nodes[i].split ? 2 : 0)) {
            return 0;
        }
    }
    return mid;
}

static char const *const panes[] = {  // each behind the one before it, or beside that
    "Disassembly", "Locals", "Globals", "Watch", "Call Stack", "Breakpoints", "Exceptions",
    "Console",
};

static ImGuiWindowSettings *placeof(iz i)  // of a pane, or null
{
    return ImGui::FindWindowSettingsByID(ImHashStr(panes[i]));
}

// Whether each pane has a place. One that a version before this didn't have
// gets that of the nearest before it that is docked.
static b32 allplaced()
{
    for (iz i = 0; i < countof(panes); i++) {
        if (placeof(i)) {
            continue;
        }
        ImGuiID dock = 0;
        for (iz k = i; k-- && !dock;) {
            dock = placeof(k)->DockId;
        }
        if (!dock) {
            return 0;
        }
        ImGuiWindowSettings *w = ImGui::CreateNewWindowSettings(panes[i]);
        w->DockId    = dock;
        w->DockOrder = (short)(countof(panes)+i);
    }
    return 1;
}

// The panes, where they were, or if that isn't known, in their first places.
static void placepanes(Gui *g, Arena a)
{
    Str panes = loadlayout(g, &a);
    if (panes.data && !goodlayout(panes)) {
        panes = {};
    }
    if (panes.data) {
        ImGui::LoadIniSettingsFromMemory(panes.cdata, (uz)panes.len);
    }
    g->relayout = !panes.data || !allplaced();
}

// Run it all, with a command to begin with, or null. Returns an exit status.
static i32 wasmdebug(Os *os, Str command)
{
    Arena perm = newarena(os_reserve((iz)1<<34));  // address space, as in newsession
    Gui  *g    = alloc<Gui>(&perm);
    g->perm     = perm;
    g->os       = os;
    g->s        = newsession(os);
    g->s->asks  = 1;
    g->frame    = newarena(os_reserve((iz)1<<32));
    #if PROSPERO_ARENACHECK
    arenaroot(&g->frame);  // whose copies are each a function's own
    arenacheck.rootmode = ARENAROOT_FAULT;
    #endif
    #if WASM_DEBUG_SCRIPT
    if (!os_env(os, &g->frame, "XDG_CONFIG_HOME").len) {
        g->s->settings = {};  // none are read or written
    }
    #endif
    g->linkmem  = os_reserve((iz)1<<32);
    g->pastemem = os_reserve((iz)1<<32);
    g->dropmem  = os_reserve((iz)1<<30);
    g->hovermem = os_reserve((iz)1<<30);
    g->menumem  = os_reserve((iz)1<<30);
    g->scale    = 1;
    g->zoom     = 100;
    g->follow   = 1;
    g->view     = LEAD_SRC;
    g->linkfile = -1;
    g->constick = 1;
    g->dis.row  = disrow;
    g->dis.ctx  = g;
    g->dis.tabs = 4;
    g->conlist.row  = conrow;
    g->conlist.ctx  = g;
    g->conlist.tabs = 8;  // a terminal's
    g->sched    = newsched(os_ticks(os), 1000000/60);

    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename       = 0;
    io.IniSavingRate     = 0.5f;
    io.UserData          = g;
    io.ConfigFlags      |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    io.ConfigErrorRecoveryEnableAssert = 0;
    #if !WASM_DEBUG_SCRIPT
    io.ConfigErrorRecoveryEnableTooltip = 0;
    #endif

    placepanes(g, g->frame);
    loadfonts(g);
    applytheme(g);
    if (!os_guiopen(os, g, g->frame, g->geom)) {
        os_guitell(os, g->frame, "Can't open a window, or draw in it with " DRAWN_WITH ".");
        return 1;
    }
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();  // which may be the window's by now
    g->clipboard = pio.Platform_GetClipboardTextFn;
    pio.Platform_GetClipboardTextFn = clipboardtext;
    g->opened = 1;
    applytheme(g);  // the first time was before there was a window
    g->sched.pace = os_guirefresh(os);

    sessioncommand(g->s, g->s->cmd.folder, command);
    if (g->s->cmd.path.len) {
        sessionopen(g->s);
    } else if (command.len) {
        sessiontell(g->s, g->s->cmd.err);
    }
    i32 status = 0;
    #if WASM_DEBUG_SCRIPT
    status = script(g);
    #else
    os_guishow(os);
    loop(g);
    #endif
    savelayout(g);
    g->opened = 0;
    os_guiclose(os);
    sessionclose(g->s, CLOSE_MS);
    return status;
}
