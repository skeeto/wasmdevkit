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
    return g->s->settings.len ? concat(a, clone(a, g->s->settings), "/layout.ini") : Str{};
}

static void printnum(Buf *b, Str key, i64 value)
{
    print(b, key);
    print(b, "=");
    print(b, value);
    print(b, "\n");
}

static void savelayout(Gui *g)
{
    Arena a = g->frame;
    Str   p = layoutfile(g, &a);
    g->savedue = 0;
    if (!p.len) {
        return;
    }
    Buf b(&a);
    if (g->geom.ok) {
        printnum(&b, "x", (i64)g->geom.x);
        printnum(&b, "y", (i64)g->geom.y);
        printnum(&b, "w", (i64)g->geom.w);
        printnum(&b, "h", (i64)g->geom.h);
        printnum(&b, "max", (i64)g->geom.max);
    }
    printnum(&b, "theme", (i64)g->theme);
    printnum(&b, "zoom", (i64)(g->zoom*100 + 0.5f));
    printnum(&b, "follow", (i64)g->follow);
    for (iz i = 0; i < g->s->recent.len; i++) {
        printpair(&b, "recent", g->s->recent[i]);
    }
    uz          n     = 0;
    char const *panes = ImGui::SaveIniSettingsToMemory(&n);
    print(&b, LAYOUT_PANES);
    print(&b, Str{(u8 *)panes, (iz)n});
    os_writefile(g->os, a, p, finish(&b));
}

// Returns what ImGui is to have, null if nothing was saved.
static Str loadlayout(Gui *g, Arena *a)
{
    Str p = layoutfile(g, a);
    Str t = p.len ? os_readfile(g->os, a, p) : Str{};
    while (t.len && !startswith(t, LAYOUT_PANES)) {
        Cut line = cut(t, '\n');
        Cut pair = cut(line.head, '=');
        i32 v    = (i32)parseint(pair.tail).val;
        t = line.tail;
        if (pair.head == "x") {
            g->geom.x = v;
        } else if (pair.head == "y") {
            g->geom.y = v;
        } else if (pair.head == "w") {
            g->geom.w = v;
        } else if (pair.head == "h") {
            g->geom.h  = v;
            g->geom.ok = g->geom.w>=200 && v>=200;
        } else if (pair.head == "max") {
            g->geom.max = v;
        } else if (pair.head == "theme") {
            g->theme = v>=0 && v<THEME_COUNT ? v : (i32)THEME_SYSTEM;
        } else if (pair.head == "zoom") {
            g->zoom = v>=50 && v<=300 ? (f32)v/100 : 1;
        } else if (pair.head == "follow") {
            g->follow = v != 0;
        } else if (pair.head == "recent") {
            g->s->recent = push(&g->s->perm, g->s->recent, clone(&g->s->perm, pair.tail));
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
    ImGui::NewFrame();
    drawui(g);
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
    os_guipresent(g->os, f.present, g->pal->clear, 1);
}

static void gui_input(Gui *g, i32 kind)
{
    g->sched.now = os_ticks(g->os);
    schedinput(&g->sched);
    if (kind == 3) {
        schedkey(&g->sched, g->sched.now);
        g->timers.lastkey = g->sched.now;
        ImGui::GetIO().ConfigInputTextCursorBlink = 1;
    }
}

// What isn't only for a frame: the session's work, which goes on though
// nothing is drawn, and the settings.
static void work(Gui *g)
{
    i64 now = os_ticks(g->os);
    if (g->s->due && now>=g->s->due) {
        sessiontick(g->s, now);
        scheddirty(&g->sched);
    }
    if (g->savedue && now>=g->savedue) {
        savelayout(g);
    }
}

static i64 timeout(Gui *g)  // microseconds to wait for an event, -1 for good
{
    i64 us    = schedtimeout(&g->sched);
    i64 now   = g->sched.now;
    i64 due[] = {g->s->due, g->savedue};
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
        sessionlook(g->s);
        scheddirty(&g->sched);
    }
}

static void gui_scale(Gui *g, f32 scale)
{
    g->scale = scale;
    applytheme(g);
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

static void gui_open(Gui *g, Str path)  // a file, dropped on the window
{
    sessionchoose(g->s, path);
    scheddirty(&g->sched);
}

static void gui_force(Gui *g)              { schedforce(&g->sched); }
static void gui_minimized(Gui *g, b32 on)  { schedminimize(&g->sched, on); }
static void gui_modal(Gui *, b32)          {}
static void gui_close(Gui *g)              { g->quit = 1; }

static Str titleof(Gui *g, Arena *a)
{
    static Str const what[] = {"", " (loading)", "", " (running)", " (stopped)", " (ending)"};
    Module *m = g->s->mod;
    Str     r = m ? concat(a, basename(m->path), what[sessionstate(g->s)]) : Str{};
    return r.len ? concat(a, r, " - wasm-debug") : Str("wasm-debug");
}

static void loop(Gui *g)
{
    static u8 title[1<<10];
    iz        len = 0;
    Sched    *s   = &g->sched;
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
        Arena a  = g->frame;
        Str   is = utf8head(titleof(g, &a), countof(title));
        if (Str{title, len} != is) {
            copybytes(title, is.data, is.len);
            len = is.len;
            os_guititle(g->os, a, is);
        }
    }
}

#if WASM_DEBUG_SCRIPT
static void script(Gui *g);
#endif

// Run it all, with a command to begin with, or null.
static void wasmdebug(Os *os, Str command)
{
    Arena perm = newarena(os_reserve((iz)1<<34));
    Gui  *g    = alloc<Gui>(&perm);
    g->perm     = perm;
    g->os       = os;
    g->s        = newsession(os);
    g->frame    = newarena(os_reserve((iz)1<<32));
    g->linkmem  = os_reserve((iz)1<<32);
    g->pastemem = os_reserve((iz)1<<32);
    g->dropmem  = os_reserve((iz)1<<30);
    g->hovermem = os_reserve((iz)1<<30);
    g->scale    = 1;
    g->zoom     = 1;
    g->follow   = 1;
    g->view     = LEAD_SRC;
    g->linkfile = -1;
    g->breaksel = -1;
    g->constick = 1;
    g->dis.row  = disrow;
    g->dis.ctx  = g;
    g->con.row  = conrow;
    g->con.ctx  = g;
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
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
    g->clipboard = pio.Platform_GetClipboardTextFn;
    pio.Platform_GetClipboardTextFn = clipboardtext;

    Arena a     = g->frame;
    Str   panes = loadlayout(g, &a);
    if (panes.data) {
        ImGui::LoadIniSettingsFromMemory(panes.cdata, (uz)panes.len);
    }
    g->relayout = !panes.data;
    loadfonts(g);
    applytheme(g);
    if (!os_guiopen(os, g, g->frame, "wasm-debug", g->geom)) {
        return;
    }
    g->opened = 1;
    applytheme(g);  // the first time was before there was a window
    g->sched.pace = os_guirefresh(os);

    sessioncommand(g->s, command);
    if (g->s->cmd.path.len) {
        sessionready(g->s);
    } else if (command.len) {
        sessiontell(g->s, g->s->cmd.err);
    }
    #if WASM_DEBUG_SCRIPT
    script(g);
    #else
    os_guishow(os);
    loop(g);
    savelayout(g);
    #endif
    g->opened = 0;
    os_guiclose(os);
    sessionclose(g->s, 300);
}
