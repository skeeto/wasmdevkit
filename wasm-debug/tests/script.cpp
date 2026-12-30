// script.cpp: drive the window by a script, though nobody sees it
//
// With WASM_DEBUG_SCRIPT, the program runs the commands of the file that the
// variable of that name has, and ends. Its window is hidden, and drawn as
// any other, at first 1360 by 860 at a scale of 100. It has settings only
// where XDG_CONFIG_HOME says. A command a line:
//
//   # ...              a remark
//   key KEY            press and release one: F10, Ctrl+Shift+F5, Enter, as
//                      Windows has it: on a Mac it's the one for the same.
//                      EOF is what ends the input
//   type TEXT          type into the field that has the keyboard
//   clip TEXT          put it on a clipboard of its own, a | for a line's end
//   move X Y           the mouse, in pixels
//   click X Y [right]  and a button
//   drag X Y X Y       with the left one held
//   wheel N
//   drop FILE          on the window
//   copy FILE FILE     as another program would. Paths are by the folder where
//                      it began, or after @/, by the one of the tests
//   wait STATE         until it's ready, paused, running, or waits for input
//   frames N           draw so many
//   shot FILE          the last frame, a BMP
//   pixels X Y W H COLOR N   of that part of the last shot, at least so many
//                      percent have this color of the theme
//   size W H           of the window's inside
//   scale N            of the display, in percent
//   theme light|dark
//   reset              the panes to where they are at first
//   menu PATH          choose one, as Debug/Step Into
//   focus              the window has the keyboard again
//   say TEXT           print it
//   show WHAT          print: state, place, output, notice, title, command,
//                      steps, vars, globals, watches, stack, breaks, cursor,
//                      views, sources, hover, console, clip, input, find,
//                      wanted, why, exports, functions, look, throws, loose, docks
//   expect WHAT TEXT   the same, compared: the program's exit status is how
//                      many weren't as they should be
//
// This is free and unencumbered software released into the public domain.

struct Script {
    Gui    *g;
    Str     folder;  // where it began, which paths are by
    Region *mem;     // each line's
    i32     failed;
    Str     shot;    // the last one's path
};

// A clipboard of its own, not the user's.
static char clip[1<<20];

static char const *getclip(ImGuiContext *)
{
    return clip;
}

static void setclip(ImGuiContext *, char const *s)
{
    setfield(clip, countof(clip), strof(s));
}

static Str scriptpath(Script *x, Arena *a, Str path)
{
    b32 ours = startswith(path, "@/");
    return ours ? normpath(a, TESTS, cuthead(path, 2), WINPATHS)
                : normpath(a, x->folder, path, WINPATHS);
}

static void scriptfail(Script *x, Arena scratch, Str why, Str what)
{
    Buf b(&scratch, 1<<10);
    print(&b, "FAIL: ");
    print(&b, why);
    print(&b, what);
    print(&b, "\n");
    os_print(x->g->os, finish(&b));
    x->failed++;
}

static i32 le32(Str s, iz at)
{
    i32 r = 0;
    __builtin_memcpy(&r, s.data+at, sizeof(r));
    return r;
}

// How much of a part of a BMP has a color, about, in percent, or -1.
static i32 share(Str bmp, i32 *at, u32 color)
{
    enum { DATA = 10, WIDTH = 18, HEIGHT = 22, HEADER = 54, WITHIN = 8 };
    if (bmp.len < HEADER) {
        return -1;
    }
    iz  beg = le32(bmp, DATA);
    iz  w   = le32(bmp, WIDTH);
    iz  h   = le32(bmp, HEIGHT);
    b32 up  = h > 0;  // its first row is the lowest
    h = up ? h : -h;
    if (bmp.len<beg+w*h*4 || at[0]+at[2]>w || at[1]+at[3]>h) {
        return -1;
    }
    iz n = 0;
    for (iz y = at[1]; y < at[1]+at[3]; y++) {
        u8 *row = bmp.data + beg + (up ? h-1-y : y)*w*4;
        for (iz k = at[0]; k < at[0]+at[2]; k++) {
            b32 same = 1;
            for (i32 c = 0; c < 3; c++) {
                i32 d = row[k*4+c] - (i32)(color>>(16-8*c)&255);
                same &= d>-WITHIN && d<WITHIN;
            }
            n += same;
        }
    }
    return (i32)(100*n / (at[2]*at[3]));
}

static u32 scriptcolor(Palette *p, Str s)  // or 0
{
    struct { Str name; u32 color; } names[] = {
        {"menubar", p->menubar}, {"text", p->text}, {"btnon", p->btnon}, {"codebg", p->codebg},
    };
    for (iz i = 0; i < countof(names); i++) {
        if (s == names[i].name) {
            return names[i].color;
        }
    }
    return 0;
}

static void scriptframe(Gui *g)
{
    os_guiwait(g->os, 0);  // it looks at the session if it's told to (gui_wake)
    work(g);
    g->sched.now = os_ticks(g->os);
    frame(g);
    os_guipresent(g->os, PRESENT_DRAW, g->pal->clear);
}

static void scriptsleep(Gui *g, i64 us)
{
    i64 end = os_ticks(g->os) + us;
    for (i64 now = end-us; now < end; now = os_ticks(g->os)) {
        os_guiwait(g->os, end-now);
    }
}

// What a menu's row is, by its path: as gui_choose takes it, or -1 if there's
// no such row, or it can't be chosen now.
static i32 scriptmenu(Gui *g, Str path)
{
    i32 depth = 0;  // of the menu that the row is in,
    i32 in    = 0;  //   and how much of the path that is
    Cut c     = cut(path, '/');
    for (iz i = 0;; i++) {
        i32 id = menus[i].id;
        if (id == MENU_BEGIN) {
            b32 it = in==depth++ && c.ok && c.head==strof(menus[i].name);
            in  += it;
            path = it ? c.tail : path;
            c    = cut(path, '/');
        } else if (id == MENU_END) {
            if (in == depth--) {
                return -1;
            }
        } else if (id==MENU_RECENT && in==depth) {
            for (iz k = 0; k < g->s->recent.len; k++) {
                if (g->s->recent[k] == path) {
                    return ACT_COUNT + (i32)k;
                }
            }
        } else if (id>=0 && in==depth) {
            Action k = action(g, id);
            if (path == strof(k.name)) {
                return k.can ? id : -1;
            }
        }
    }
}

static ImGuiKeyChord scriptkey(Str s)  // or 0
{
    static struct { Str name; i32 key; } names[] = {
        {"Ctrl", ImGuiMod_Ctrl}, {"Shift", ImGuiMod_Shift}, {"Alt", ImGuiMod_Alt},
        {"Enter", ImGuiKey_Enter}, {"Escape", ImGuiKey_Escape}, {"Tab", ImGuiKey_Tab},
        {"Delete", ImGuiKey_Delete}, {"Backspace", ImGuiKey_Backspace}, {"Home", ImGuiKey_Home},
        {"End", ImGuiKey_End}, {"Up", ImGuiKey_UpArrow}, {"Down", ImGuiKey_DownArrow},
        {"Left", ImGuiKey_LeftArrow}, {"Right", ImGuiKey_RightArrow}, {"PageUp", ImGuiKey_PageUp},
        {"PageDown", ImGuiKey_PageDown}, {"Pause", ImGuiKey_Pause}, {"=", ImGuiKey_Equal},
        {"-", ImGuiKey_Minus}, {"Space", ImGuiKey_Space}, {"`", ImGuiKey_GraveAccent},
        {"Num*", ImGuiKey_KeypadMultiply}, {"EOF", ENDCHORD},
    };
    i32 r = 0;
    while (s.len) {
        Cut c = cut(s, '+');
        s = c.tail;
        i32 k = 0;
        for (iz i = 0; i < countof(names); i++) {
            k = names[i].name==c.head ? names[i].key : k;
        }
        if (!k && c.head.len==1 && letter(c.head[0])) {
            k = ImGuiKey_A + lowercase(c.head[0]) - 'a';
        } else if (!k && c.head.len==1 && digit(c.head[0])) {
            k = ImGuiKey_0 + c.head[0] - '0';
        } else if (!k && c.head.len>1 && c.head[0]=='F') {
            k = ImGuiKey_F1 + (i32)parseint(cuthead(c.head, 1)).val - 1;
        }
        if (!k) {
            return 0;
        }
        r |= k;
    }
    if (MACKEYS && (r==(CTRL|ImGuiKey_G) || r==(CTRL|ImGuiKey_GraveAccent))) {
        r ^= CTRL | SUPER;
    }
    return r;
}

static void scriptpress(ImGuiKeyChord k, b32 down)
{
    static i32 const mods[] = {CTRL, SHIFT, ALT, SUPER};
    ImGuiIO &io = ImGui::GetIO();
    for (iz i = 0; i < countof(mods); i++) {
        if (k & mods[i]) {
            b32 other = MACKEYS && (mods[i]==CTRL || mods[i]==SUPER);  // as a Mac's keyboard
            io.AddKeyEvent((ImGuiKey)(other ? mods[i]^CTRL^SUPER : mods[i]), down);
        }
    }
    io.AddKeyEvent((ImGuiKey)(k & ~ImGuiMod_Mask_), down);
}

static Str scriptwhat(Gui *g, Arena *a, Str what)  // null if it's nothing known
{
    Session *s = g->s;
    Buf      b(a, 1<<12);
    if (what == "state") {
        return saystate(s, a);
    } else if (what == "notice") {
        return s->notice.data ? s->notice : Str("");
    } else if (what == "title") {
        return titleof(g, a);
    } else if (what == "command") {
        return strof(g->command);
    } else if (what == "steps") {
        return g->byinstr ? Str("instruction") : Str("line");
    } else if (what == "place") {
        DbgFrame *f = sessionframe(s);
        if (f) {
            printframe(&b, s, f);
            print(&b, " ");
            print(&b, s->stop.names[s->stop.frame]);
        }
    } else if (what == "output") {
        for (iz i = 0; i < s->con.lines.len; i++) {
            print(&b, i ? Str("|") : Str{});
            print(&b, conline(&s->con, i));
        }
    } else if (what=="vars" || what=="globals" || what=="watches") {
        i32      kind = what=="vars" ? VARS_LOCALS : what=="globals" ? VARS_GLOBALS : VARS_WATCHES;
        VarRows *v    = sessionvars(s, kind);
        for (iz i = 0; i<v->rows.len && (sessionshows(s) || kind==VARS_WATCHES); i++) {
            print(&b, i ? Str("|") : Str{});
            print(&b, v->rows[i].name);
            print(&b, v->changed[i] ? Str("*=") : Str("="));
            print(&b, rowvalue(&v->rows[i]));
        }
    } else if (what == "stack") {
        for (iz i = 0; i<s->stop.frames.len && sessionshows(s); i++) {
            print(&b, i ? Str("|") : Str{});
            Str note = stopnote(&s->stop, i);
            print(&b, s->stop.names[i]);
            print(&b, note.len ? Str(" <") : Str{});
            print(&b, note);
            print(&b, note.len ? Str(">") : Str{});
        }
    } else if (what == "breaks") {
        for (iz i = 0; i < s->breaks.len; i++) {
            Break *k = &s->breaks[i];
            print(&b, i ? Str("|") : Str{});
            printbreak(&b, k);
            print(&b, k->off ? Str(" off") : Str{});
        }
    } else if (what == "hover") {
        Listing *l = g->front ? &g->front->list : &g->dis;
        print(&b, l->hover);
        print(&b, ":");
        print(&b, (i64)l->hoveroff);
        print(&b, " ");
        print(&b, g->hover.path);
        print(&b, "=");
        print(&b, g->hover.rows.len ? g->hover.rows[0].value : Str{});
    } else if (what == "cursor") {
        Spot c = cursor(g);
        printplace(&b, c.file<0 ? Str{} : module(g)->dbg.src.files[c.file].path, c.line, c.at);
        print(&b, c.file<0 && !c.at ? Str("none") : Str{});
    } else if (what == "console") {  // its rows that show, of how many
        print(&b, g->conlist.top+1);
        print(&b, "-");
        print(&b, g->conlist.end);
        print(&b, " of ");
        print(&b, g->conlist.nrows);
        print(&b, g->constick ? Str(" end") : Str{});
    } else if (what == "clip") {
        Str r = clone(a, strof(clip));
        for (iz i = 0; i < r.len; i++) {
            r[i] = r[i]=='\n' ? '|' : r[i];
        }
        return r;
    } else if (what == "input") {
        return strof(g->input);
    } else if (what == "find") {
        return strof(g->find);
    } else if (what == "throws") {  // the rows, which stop it, and which is selected
        static Str const names[] = {"uncaught", "all", "none"};
        static i32 const by[]    = {ACT_UNCAUGHT, ACT_THROWS, ACT_NOTHROWS};
        RunSeen *r = g->s->thrown;
        for (iz i = 0; i < countof(by); i++) {  // as the buttons and the menu have it
            print(&b, action(g, by[i]).on ? names[i] : Str{});
        }
        for (iz i = 0; i < r->len; i++) {
            RunThrown *e = r->sorted[i];
            placecatch(g->os, module(g), *a, &e->what);
            print(&b, i ? Str("|") : Str(": "));
            print(&b, g->throwsel==(r->run<<32)+e->first ? Str("*") : Str{});
            printthrow(&b, &module(g)->dbg.src, e, 1);
        }
    } else if (what == "docks") {  // the node that each pane is in
        for (iz i = 0; i < countof(panes); i++) {
            ImGuiWindow *w = ImGui::FindWindowByName(panes[i]);
            print(&b, i ? Str(" ") : Str{});
            print(&b, w ? (i64)w->DockId : 0);
        }
    } else if (what == "loose") {  // the panes that aren't docked, or not to be seen at all
        for (iz i = 0; i < countof(panes); i++) {
            ImGuiWindow *w = ImGui::FindWindowByName(panes[i]);
            print(&b, w && w->DockNode ? Str{} : strof(panes[i]));
            print(&b, w && w->DockNode ? Str{} : Str("|"));
        }
    } else if (what == "look") {
        print(&b, g->theme==THEME_DARK ? Str("dark, ") : g->theme==THEME_LIGHT ? Str("light, ")
                                                                               : Str("as the system, "));
        print(&b, (i64)g->zoom);
        print(&b, "%");
    } else if (what == "wanted") {
        return strof(g->wanted);
    } else if (what=="functions" && module(g)) {  // as listed for what is wanted
        Slice<FnName *> list = funcslike(module(g), a, trim(strof(g->wanted)));
        for (iz i = 0; i<list.len && i<5; i++) {
            print(&b, i ? Str("|") : Str{});
            print(&b, list[i]->name);
        }
    } else if (what == "why") {
        return g->wantwhy.data ? g->wantwhy : Str("");
    } else if (what=="exports" && callable(g)) {  // as listed for what is wanted
        Module    *m    = module(g);
        DwView     v    = moduletypes(m, a);
        Str        text = trimleft(strof(g->wanted));
        iz         past = 0;
        Str        want = commandword(a, text, &past).text;
        Slice<i32> list = exportslike(m->dbg.module, a, want, past<text.len);
        for (iz i = 0; i < list.len; i++) {
            swashm_Port p = swashm_exportinfo(m->dbg.module, list[i]);
            Arena       t = *a;
            Buf         r(&t, 256);
            printsignature(&r, m, &v, &p);
            print(&b, i ? Str("|") : Str{});
            print(&b, fromswashm(p.name));
            print(&b, clone(a, finish(&r)));
        }
    } else if (what == "sources") {  // that are open, the front one with a *
        for (iz i = 0; i < g->views.len; i++) {
            View        *v = g->views[i];
            Arena        t = *a;
            Buf          n(&t, 64);
            print(&n, "###src");
            print(&n, (i64)i);
            ImGuiWindow *w = ImGui::FindWindowByName(cstr(&t, finish(&n)));
            if (v->open) {
                Str name = strof(w ? w->Name : (char *)"?");
                iz  tail = find(name, "###");
                print(&b, b.len ? Str(" ") : Str{});
                print(&b, takehead(name, tail<0 ? name.len : tail));
                print(&b, w && !w->Hidden && w->DockTabIsVisible ? Str("*") : Str{});
            }
        }
    } else if (what == "views") {  // the rows that show of each
        Listing *l = g->front ? &g->front->list : 0;
        print(&b, l ? l->top+1 : 0);
        print(&b, "-");
        print(&b, l ? l->end : 0);
        print(&b, " ");
        print(&b, g->dis.top+1);
        print(&b, "-");
        print(&b, g->dis.end);
    } else {
        return {};
    }
    return finish(&b);
}

enum : i32 { UNTIL_READY, UNTIL_PAUSED, UNTIL_RUNNING, UNTIL_INPUT, UNTIL_COUNT };

static i32 scriptstate(Str s)  // or -1
{
    static Str const names[] = {"ready", "paused", "running", "input"};
    for (i32 i = 0; i < UNTIL_COUNT; i++) {
        if (names[i] == s) {
            return i;
        }
    }
    return -1;
}

static b32 scriptis(Gui *g, i32 want)
{
    i32 at = sessionstate(g->s);
    switch (want) {
    case UNTIL_READY:   return at==AT_READY || at==AT_NOTHING;
    case UNTIL_PAUSED:  return at==AT_STOPPED;
    case UNTIL_RUNNING: return at==AT_RUNNING;
    case UNTIL_INPUT:  return at==AT_RUNNING && sessionguest(g->s).waits==WAIT_INPUT;
    }
    return 1;
}

static void scriptline(Script *x, Str line)
{
    Gui     *g   = x->g;
    ImGuiIO &io  = ImGui::GetIO();
    Arena    a   = newarena(x->mem);
    Cut      c   = cut(line, ' ');
    Str      cmd = c.head;
    Str      arg = c.tail;
    if (!cmd.len || cmd[0]=='#') {
        return;
    } else if (cmd == "key") {
        ImGuiKeyChord k = scriptkey(arg);
        if (!k) {
            scriptfail(x, a, "there is no such key: ", arg);
            return;
        }
        scriptpress(k, 1);
        scriptframe(g);
        scriptframe(g);
        scriptpress(k, 0);
        scriptframe(g);
    } else if (cmd == "type") {
        io.AddInputCharactersUTF8(cstr(&a, arg));
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "clip") {
        Str s = clone(&a, arg);
        for (iz i = 0; i < s.len; i++) {
            s[i] = s[i]=='|' ? '\n' : s[i];
        }
        setclip(0, cstr(&a, s));
    } else if (cmd=="move" || cmd=="click") {
        Cut  y = cut(arg, ' ');
        Cut  b = cut(y.tail, ' ');
        i32  k = b.tail=="right";
        io.AddMousePosEvent((f32)parseint(y.head).val, (f32)parseint(b.head).val+1);
        scriptframe(g);
        io.AddMousePosEvent((f32)parseint(y.head).val, (f32)parseint(b.head).val);
        scriptframe(g);
        scriptframe(g);
        if (cmd == "click") {
            io.AddMouseButtonEvent(k, 1);
            scriptframe(g);
            io.AddMouseButtonEvent(k, 0);
            scriptframe(g);
        }
    } else if (cmd == "drag") {
        f32 at[4] = {};
        for (iz i = 0; i < countof(at); i++) {
            Cut n = cut(arg, ' ');
            at[i] = (f32)parseint(n.head).val;
            arg   = n.tail;
        }
        io.AddMousePosEvent(at[0], at[1]);
        scriptframe(g);
        io.AddMouseButtonEvent(0, 1);
        scriptframe(g);
        for (i32 i = 1; i <= 10; i++) {
            f32 part = (f32)i/10;
            io.AddMousePosEvent(at[0] + (at[2]-at[0])*part, at[1] + (at[3]-at[1])*part);
            scriptframe(g);
        }
        scriptframe(g);
        io.AddMouseButtonEvent(0, 0);
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "drop") {
        gui_open(g, scriptpath(x, &a, arg));
        scriptframe(g);
    } else if (cmd == "copy") {
        Cut c    = cut(arg, ' ');
        Str from = scriptpath(x, &a, c.head);
        Str to   = scriptpath(x, &a, c.tail);
        Str it   = os_readfile(g->os, &a, from);
        if (!it.data || !os_writefile(g->os, a, to, it)) {
            scriptfail(x, a, "can't copy ", arg);
        }
    } else if (cmd == "wheel") {
        io.AddMouseWheelEvent(0, (f32)parseint(arg).val);
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "wait") {
        i64 end  = os_ticks(g->os) + 10000000;
        i32 want = scriptstate(arg);
        do {
            scriptframe(g);
            scriptsleep(g, 1000);
        } while (!scriptis(g, want) && os_ticks(g->os)<end);
        if (want<0 || !scriptis(g, want)) {
            scriptfail(x, a, "it isn't ", arg);
        }
        for (i32 i = 0; i < 6; i++) {
            scriptframe(g);  // until what follows of that has settled
        }
    } else if (cmd == "frames") {
        for (i64 n = parseint(arg).val; n > 0; n--) {
            scriptsleep(g, 15000);
            scriptframe(g);
        }
    } else if (cmd == "size") {
        Cut w = cut(arg, ' ');
        os_guisize(g->os, (i32)parseint(w.head).val, (i32)parseint(w.tail).val);
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "reset") {
        g->relayout = 1;
        for (i32 i = 0; i < 4; i++) {
            scriptframe(g);
        }
    } else if (cmd == "menu") {
        i32 did  = os_guimenu(g->os, a, arg);
        i32 what = did<0 ? scriptmenu(g, arg) : -1;
        if (what >= 0) {
            gui_choose(g, what);
        } else if (did <= 0) {
            scriptfail(x, a, "it can't be chosen: ", arg);
            return;
        }
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "focus") {
        gui_input(g, INPUT_FOCUS);
        scriptframe(g);
    } else if (cmd == "scale") {
        gui_scale(g, (f32)parseint(arg).val/100);
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "theme") {
        dotheme(g, arg=="light" ? THEME_LIGHT : THEME_DARK);
        scriptframe(g);
    } else if (cmd == "shot") {
        Str path = scriptpath(x, &a, arg);
        scriptframe(g);
        if (!os_guishot(g->os, a, path)) {
            scriptfail(x, a, "can't write ", path);
        }
        x->shot = clone(&g->perm, path);
    } else if (cmd == "pixels") {
        i32 at[4] = {};
        for (iz i = 0; i < countof(at); i++) {
            Cut n = cut(arg, ' ');
            at[i] = (i32)parseint(n.head).val;
            arg   = n.tail;
        }
        Cut c  = cut(arg, ' ');
        i32 is = share(os_readfile(g->os, &a, x->shot), at, scriptcolor(g->pal, c.head));
        if (is < parseint(c.tail).val) {
            Buf b(&a, 1<<10);
            print(&b, (i64)is);
            print(&b, "%: ");
            scriptfail(x, a, finish(&b), line);
        }
    } else if (cmd == "say") {
        os_print(g->os, concat(&a, arg, "\n"));
    } else if (cmd == "show") {
        Str is = scriptwhat(g, &a, arg);
        os_print(g->os, concat(&a, concat(&a, concat(&a, concat(&a, Str{}, arg), ": "), is), "\n"));
    } else if (cmd == "expect") {
        Cut w  = cut(arg, ' ');
        Str is = scriptwhat(g, &a, w.head);
        if (!is.data) {
            scriptfail(x, a, "what is this: ", line);
        } else if (is != w.tail) {
            Buf b(&a, 1<<10);
            print(&b, "FAIL: ");
            print(&b, w.head);
            print(&b, "\n  got:  [");
            print(&b, is);
            print(&b, "]\n  want: [");
            print(&b, w.tail);
            print(&b, "]\n");
            os_print(g->os, finish(&b));
            x->failed++;
        }
    } else {
        scriptfail(x, a, "what is this: ", line);
    }
}

static i32 script(Gui *g)  // returns how many checks failed
{
    Script x    = {g, os_folder(g->os, &g->perm), os_reserve((iz)1<<30), 0, {}};
    Str    path = scriptpath(&x, &g->perm, os_env(g->os, &g->perm, "WASM_DEBUG_SCRIPT"));
    Str    text = os_readfile(g->os, &g->perm, path);
    if (!text.data) {
        scriptfail(&x, g->perm, "can't read ", path);
    }
    g->clipboard = getclip;
    ImGui::GetPlatformIO().Platform_SetClipboardTextFn = setclip;
    static Str const first[] = {"scale 100", "size 1360 860", "reset"};
    Str const        kept    = "keep\n";  // the panes, as they were saved
    b32              keep    = startswith(text, kept);
    text = cuthead(text, keep ? kept.len : 0);
    for (iz i = 0; i < countof(first)-keep; i++) {
        scriptline(&x, first[i]);  // the same on every display
    }
    while (text.len) {
        Cut c = cut(text, '\n');
        text = c.tail;
        scriptline(&x, trimright(c.head));
    }
    return x.failed + asserts;
}
