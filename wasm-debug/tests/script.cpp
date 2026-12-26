// script.cpp: drive the window by a script, though nobody sees it
//
// With WASM_DEBUG_SCRIPT, the program runs the commands of the file that the
// variable of that name has, and ends. Its window is hidden, and drawn as
// any other. A command a line:
//
//   # ...              a remark
//   key KEY            press and release one: F10, Ctrl+Shift+F5, Enter
//   type TEXT          type into the field that has the keyboard
//   move X Y           the mouse, in pixels
//   click X Y [right]  and a button
//   wheel N
//   wait STATE         until it's ready, stopped, running, or waits for input
//   frames N           draw so many
//   shot FILE          the last frame, a BMP
//   size W H           of the window's inside, at a scale of 100: a script
//                      begins at 1360 by 860
//   scale N            of the display, in percent
//   say TEXT           print it
//   show WHAT          print: state, place, output, notice, title, vars,
//                      breaks, cursor
//   expect WHAT TEXT   the same, compared: the program's exit status is how
//                      many weren't as they should be
//
// This is free and unencumbered software released into the public domain.

W32(void) Sleep(u32);

struct Script {
    Gui *g;
    i32  failed;
};

static void scriptprint(Str s)
{
    u32 n = 0;
    WriteFile(GetStdHandle((u32)-11), s.data, (u32)s.len, &n, 0);
}

static void scriptframe(Gui *g)
{
    os_guiwait(g->os, 0);
    sessionlook(g->s);
    work(g);
    frame(g);
    os_guipresent(g->os, 1, g->pal->clear, -1);
}

static ImGuiKeyChord scriptkey(Str s)
{
    static struct { Str name; i32 key; } names[] = {
        {"Ctrl", ImGuiMod_Ctrl}, {"Shift", ImGuiMod_Shift}, {"Alt", ImGuiMod_Alt},
        {"Enter", ImGuiKey_Enter}, {"Escape", ImGuiKey_Escape}, {"Tab", ImGuiKey_Tab},
        {"Delete", ImGuiKey_Delete}, {"Backspace", ImGuiKey_Backspace}, {"Home", ImGuiKey_Home},
        {"End", ImGuiKey_End}, {"Up", ImGuiKey_UpArrow}, {"Down", ImGuiKey_DownArrow},
        {"Left", ImGuiKey_LeftArrow}, {"Right", ImGuiKey_RightArrow}, {"PageUp", ImGuiKey_PageUp},
        {"PageDown", ImGuiKey_PageDown}, {"Pause", ImGuiKey_Pause}, {"=", ImGuiKey_Equal},
        {"-", ImGuiKey_Minus}, {"Space", ImGuiKey_Space}, {"`", ImGuiKey_GraveAccent},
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
        r |= k;
    }
    return r;
}

static void scriptpress(Gui *g, ImGuiKeyChord k, b32 down)
{
    static i32 const mods[] = {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt};
    ImGuiIO &io = ImGui::GetIO();
    for (iz i = 0; i < countof(mods); i++) {
        if (k & mods[i]) {
            io.AddKeyEvent((ImGuiKey)mods[i], down);
        }
    }
    io.AddKeyEvent((ImGuiKey)(k & ~ImGuiMod_Mask_), down);
}

static Str scriptplace(Gui *g, Arena *a)
{
    DbgFrame *f = sessionlooks(g->s);
    Buf       b(a, 128);
    if (!f) {
        return {};
    }
    if (f->file >= 0) {
        print(&b, basename(module(g)->dbg.src.files[f->file].path));
        print(&b, ":");
        print(&b, (i64)f->line);
        print(&b, " ");
    }
    print(&b, f->name);
    return finish(&b);
}

static Str scriptwhat(Gui *g, Arena *a, Str what)
{
    Session *s = g->s;
    Buf      b(a, 1<<12);
    if (what == "state") {
        return saystate(g, a);
    } else if (what == "place") {
        return scriptplace(g, a);
    } else if (what == "notice") {
        return s->notice;
    } else if (what == "title") {
        return titleof(g, a);
    } else if (what == "output") {
        for (iz i = 0; i < s->con.lines.len; i++) {
            print(&b, i ? Str("|") : Str{});
            print(&b, conline(&s->con, i));
        }
    } else if (what == "vars") {
        VarRows *v = sessionvars(s);
        for (iz i = 0; i < v->rows.len; i++) {
            print(&b, i ? Str("|") : Str{});
            print(&b, v->rows[i].name);
            print(&b, v->changed[i] ? Str("*=") : Str("="));
            print(&b, v->rows[i].why.len ? v->rows[i].why : v->rows[i].value);
        }
    } else if (what == "breaks") {
        for (iz i = 0; i < s->breaks.len; i++) {
            Break *k = &s->breaks[i];
            print(&b, i ? Str("|") : Str{});
            print(&b, k->path.data ? basename(k->path) : Str("@"));
            print(&b, k->path.data ? Str(":") : Str{});
            print(&b, k->path.data ? (i64)breakline(k) : k->at);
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
        print(&b, c.at ? Str("@") : c.file<0 ? Str("none") : basename(module(g)->dbg.src.files[c.file].path));
        print(&b, c.at ? Str{} : Str(":"));
        print(&b, c.at ? c.at : (i64)c.line);
    }
    return finish(&b);
}

static b32 scriptis(Gui *g, Str state)
{
    i32 at = sessionstate(g->s);
    return state=="ready"   ? at==AT_READY || at==AT_NOTHING
         : state=="stopped" ? at==AT_STOPPED
         : state=="running" ? at==AT_RUNNING
         : state=="input"   ? at==AT_RUNNING && sessionguest(g->s).waits==WAIT_INPUT : 1;
}

static void scriptline(Script *x, Str line)
{
    Gui     *g   = x->g;
    ImGuiIO &io  = ImGui::GetIO();
    Arena    a   = g->perm;  // of its own: the frames use g->frame
    a = carve(&a, 1<<20);
    Cut      c   = cut(line, ' ');
    Str      cmd = c.head;
    Str      arg = c.tail;
    if (!cmd.len || cmd[0]=='#') {
        return;
    } else if (cmd == "key") {
        ImGuiKeyChord k = scriptkey(arg);
        scriptpress(g, k, 1);
        scriptframe(g);
        scriptframe(g);
        scriptpress(g, k, 0);
        scriptframe(g);
    } else if (cmd == "type") {
        io.AddInputCharactersUTF8(cstr(&a, arg));
        scriptframe(g);
        scriptframe(g);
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
    } else if (cmd == "wheel") {
        io.AddMouseWheelEvent(0, (f32)parseint(arg).val);
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "wait") {
        i64 end = os_ticks(g->os) + 10000000;
        do {
            scriptframe(g);
            Sleep(1);
        } while (!scriptis(g, arg) && os_ticks(g->os)<end);
        if (!scriptis(g, arg)) {
            scriptprint(concat(&a, concat(&a, "FAIL: it isn't ", arg), "\n"));
            x->failed++;
        }
        for (i32 i = 0; i < 6; i++) {
            scriptframe(g);  // until what follows of that has settled
        }
    } else if (cmd == "frames") {
        for (i64 n = parseint(arg).val; n > 0; n--) {
            Sleep(15);
            scriptframe(g);
        }
    } else if (cmd == "size") {
        Cut w = cut(arg, ' ');
        w32gui_size(g->os->gui, (i32)parseint(w.head).val, (i32)parseint(w.tail).val);
        gui_scale(g, 1);
        for (i32 i = 0; i < 4; i++) {
            scriptframe(g);
        }
    } else if (cmd == "scale") {
        gui_scale(g, (f32)parseint(arg).val/100);
        scriptframe(g);
        scriptframe(g);
    } else if (cmd == "theme") {
        dotheme(g, arg=="light" ? THEME_LIGHT : THEME_DARK);
        scriptframe(g);
    } else if (cmd == "shot") {
        scriptframe(g);
        x->failed += !os_guishot(g->os, a, arg);
    } else if (cmd == "say") {
        scriptprint(concat(&a, arg, "\n"));
    } else if (cmd == "show") {
        Str is = scriptwhat(g, &a, arg);
        scriptprint(concat(&a, concat(&a, concat(&a, concat(&a, Str{}, arg), ": "), is), "\n"));
    } else if (cmd == "expect") {
        Cut w  = cut(arg, ' ');
        Str is = scriptwhat(g, &a, w.head);
        if (is != w.tail) {
            Buf b(&a, 1<<10);
            print(&b, "FAIL: ");
            print(&b, w.head);
            print(&b, "\n  got:  [");
            print(&b, is);
            print(&b, "]\n  want: [");
            print(&b, w.tail);
            print(&b, "]\n");
            scriptprint(finish(&b));
            x->failed++;
        }
    } else {
        scriptprint(concat(&a, concat(&a, "FAIL: what is this: ", line), "\n"));
        x->failed++;
    }
}

static void script(Gui *g)
{
    Str    path = os_env(g->os, &g->perm, "WASM_DEBUG_SCRIPT");
    Str    text = os_readfile(g->os, &g->perm, path);
    Script x    = {g, 0};
    scriptline(&x, "size 1360 860");
    while (text.len) {
        Cut c = cut(text, '\n');
        text = c.tail;
        scriptline(&x, trimright(c.head));
    }
    savelayout(g);
    sessionclose(g->s, 1000);
    ExitProcess((u32)x.failed);
}
