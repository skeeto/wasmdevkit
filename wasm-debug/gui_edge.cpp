// gui_edge.cpp: between the program and a system's own headers
//
// The window is in a translation unit of its own, the only one to see those
// headers and ImGui's backends: gui_win32.cpp, gui_darwin.mm or gui_sdl.cpp.
// Those define WASM_DEBUG_EDGE, and have the plain C functions declared here.
// Without it this is the core's side: the os_gui* functions, which fit those
// to the core's types. For its strings it takes toedge and fromedge from the
// platform's main file.
//
// This is free and unencumbered software released into the public domain.

#if _WIN32
using EdgeChar = decltype(u'0');
#else
using EdgeChar = char;
#endif

enum { EDGE_MOVE, EDGE_BUTTON, EDGE_WHEEL, EDGE_KEY, EDGE_TEXT, EDGE_FOCUS, EDGE_OTHER };
enum { EDGE_NONE, EDGE_DRAW, EDGE_SHOW };
enum { GEOM_X, GEOM_Y, GEOM_W, GEOM_H, GEOM_MAX, GEOM_OK, GEOM_COUNT };

enum { ITEM_CHOICE, ITEM_LINE, ITEM_MENU, ITEM_END };
enum { CHOICE_ABOUT = -1 };

struct EdgeItem {   // a row of the menus, where one goes from its ITEM_MENU to its ITEM_END
    int         kind;
    char const *name;
    char const *key;    // as "Cmd+Shift+F5", or null
    int         id;     // for the hook choose
    int         can;
    int         on;     // it has a check mark
};

struct EdgeHooks {
    void *gui;
    void (*input)(void *, int kind);           // after ImGui had the event
    void (*wake)(void *);                      // the wake flag was cleared
    void (*force)(void *);                     // the next frame must present
    void (*scale)(void *, float);
    void (*minimized)(void *, int);
    void (*tick)(void *);                      // inside one: draw if due
    void (*frame)(void *);                     // draw now
    void (*placed)(void *, int const *geom);
    void (*systheme)(void *, int dark);
    void (*close)(void *);                     // a request
    void (*drop)(void *, EdgeChar const *path);     // a file, on the window
    void (*tell)(void *, EdgeChar const *text);     // a notice in the window
    void (*choose)(void *, int id);            // in a menu, or CHOICE_ABOUT
    void (*end)(void *);                       // save all, as the system ends this now
    EdgeItem const *(*menus)(void *, int *count);   // until the next call
};

extern "C" void     *edge_open(EdgeHooks *, int const *geom);
extern "C" void      edge_show(void *);
extern "C" int       edge_wait(void *, long long us);
extern "C" void      edge_wake(void *);
extern "C" void      edge_newframe(void *);
extern "C" void      edge_present(void *, int how, unsigned clear);
extern "C" long long edge_refresh(void *);
extern "C" void      edge_keyrepeat(void *, float *delay, float *interval);
extern "C" float     edge_doubleclick(void);
extern "C" void      edge_theme(void *, int dark);
extern "C" int       edge_systheme(void *);
extern "C" float     edge_scale0(void);
extern "C" void      edge_title(void *, EdgeChar const *);
extern "C" void      edge_close(void *);
extern "C" int       edge_opendialog(void *, EdgeChar *path, int cap, EdgeChar *folder);
extern "C" void      edge_message(void *, EdgeChar const *);        // a box, to be read
extern "C" void     *edge_font(int id, int *len);                   // our own, or null
extern "C" char const *edge_adapter(void *);
extern "C" int       edge_menus(void *);                            // it shows them itself
#if WASM_DEBUG_SCRIPT
extern "C" int       edge_shot(void *, EdgeChar const *path);       // the frame, a BMP
extern "C" void      edge_size(void *, int w, int h);               // of what is in the window
extern "C" int       edge_menu(void *, EdgeChar const *path);       // os_guimenu
#endif

#if !WASM_DEBUG_EDGE

static_assert((i32)EDGE_KEY==INPUT_KEY && (i32)EDGE_OTHER==INPUT_OTHER);
static_assert((i32)EDGE_DRAW==PRESENT_DRAW && (i32)EDGE_SHOW==PRESENT_SHOW);

static void hookinput(void *g, int kind)        { gui_input((Gui *)g, kind); }
static void hookwake(void *g)                   { gui_wake((Gui *)g); }
static void hookforce(void *g)                  { gui_force((Gui *)g); }
static void hookscale(void *g, float s)         { gui_scale((Gui *)g, s); }
static void hookminimized(void *g, int on)      { gui_minimized((Gui *)g, on); }
static void hooktick(void *g)                   { gui_tick((Gui *)g); }
static void hookframe(void *g)                  { gui_frame((Gui *)g); }
static void hooksystheme(void *g, int dark)     { gui_systheme((Gui *)g, dark); }
static void hookclose(void *g)                  { gui_close((Gui *)g); }

static void hookend(void *g)                    { gui_end((Gui *)g); }

static void hookchoose(void *g, int id)
{
    gui_choose((Gui *)g, id==CHOICE_ABOUT ? (i32)ACT_ABOUT : id);
}

// All rows of the menus but About and Exit, which a system that shows them has
// in a menu of its own.
static EdgeItem const *hookmenus(void *p, int *count)
{
    Gui       *g      = (Gui *)p;
    Arena      a      = newarena(g->menumem);
    Slice<Str> recent = g->s->recent;
    EdgeItem  *r      = alloc<EdgeItem>(&a, countof(menus)+recent.len);
    i32        n      = 0;
    for (iz i = 0; i < countof(menus)-1; i++) {
        i32 id = menus[i].id;
        if (id == MENU_BEGIN) {
            r[n++] = {ITEM_MENU, menus[i].name, 0, 0, menucan(g, i), 0};
        } else if (id == MENU_END) {
            n -= n && r[n-1].kind==ITEM_LINE;
            r[n++].kind = ITEM_END;
        } else if (id == MENU_LINE) {
            r[n++].kind = ITEM_LINE;
        } else if (id == MENU_RECENT) {
            for (i32 k = 0; k < recent.len; k++) {
                r[n++] = {ITEM_CHOICE, cstr(&a, recent[k]), 0, ACT_COUNT+k, 1, 0};
            }
        } else if (id!=ACT_ABOUT && id!=ACT_EXIT) {
            Action k = action(g, id);
            r[n++] = {ITEM_CHOICE, k.name, k.key, id, k.can, k.on};
        }
    }
    *count = n;
    return r;
}

static void hookplaced(void *g, int const *m)
{
    gui_placed((Gui *)g, {m[GEOM_X], m[GEOM_Y], m[GEOM_W], m[GEOM_H], m[GEOM_MAX], m[GEOM_OK]});
}

static void hookdrop(void *g, EdgeChar const *path)
{
    Arena a = newarena(((Gui *)g)->dropmem);
    gui_open((Gui *)g, fromedge(&a, (EdgeChar *)path));
}

static void hooktell(void *g, EdgeChar const *text)
{
    Arena a = newarena(((Gui *)g)->dropmem);
    gui_tell((Gui *)g, fromedge(&a, (EdgeChar *)text));
}

static b32 os_guiopen(Os *os, Gui *g, Arena, WinGeom at)
{
    EdgeHooks h = {};
    h.gui       = g;
    h.input     = hookinput;
    h.wake      = hookwake;
    h.force     = hookforce;
    h.scale     = hookscale;
    h.minimized = hookminimized;
    h.tick      = hooktick;
    h.frame     = hookframe;
    h.placed    = hookplaced;
    h.systheme  = hooksystheme;
    h.close     = hookclose;
    h.drop      = hookdrop;
    h.tell      = hooktell;
    h.choose    = hookchoose;
    h.end       = hookend;
    h.menus     = hookmenus;
    if (!at.ok) {
        f32 s = edge_scale0();
        at.w  = (i32)(1360*s);
        at.h  = (i32)(860*s);
    }
    int geom[GEOM_COUNT] = {at.x, at.y, at.w, at.h, at.max, at.ok};
    os->gui = edge_open(&h, geom);
    if (!os->gui) {
        return 0;
    }
    gui_systheme(g, edge_systheme(os->gui));
    return 1;
}

static void os_guishow(Os *os)                 { edge_show(os->gui); }
static b32  os_guiwait(Os *os, i64 us)         { return edge_wait(os->gui, us); }
static void os_guinewframe(Os *os)             { edge_newframe(os->gui); }
static i64  os_guirefresh(Os *os)              { return edge_refresh(os->gui); }
static f32  os_guidoubleclick(Os *)            { return edge_doubleclick(); }
static void os_guitheme(Os *os, b32 dark)      { if (os->gui) edge_theme(os->gui, dark); }
static void os_guiclose(Os *os)                { edge_close(os->gui); }
static char const *os_guiadapter(Os *os)       { return edge_adapter(os->gui); }
static b32  os_guimenus(Os *os)                { return edge_menus(os->gui); }
static void os_guikeyrepeat(Os *os, f32 *a, f32 *b) { edge_keyrepeat(os->gui, a, b); }
static void os_guipresent(Os *os, i32 how, u32 clear)
{
    edge_present(os->gui, how, clear);
}

static void os_guititle(Os *os, Arena scratch, Str title)
{
    edge_title(os->gui, toedge(&scratch, title));
}

static Str os_guiopenfile(Os *os, Arena *a, Str folder)
{
    Arena     t    = carve(a, 2*PATH_ROOM);
    EdgeChar *path = alloc<EdgeChar>(&t, PATH_CAP);
    return edge_opendialog(os->gui, path, PATH_CAP, toedge(&t, folder)) ? fromedge(a, path) : Str{};
}

static void os_guitell(Os *os, Arena scratch, Str s)
{
    edge_message(os->gui, toedge(&scratch, s));
}

static Str os_font(Os *, i32 id)
{
    i32 len = 0;
    u8 *r   = (u8 *)edge_font(id, &len);
    return {r, len};
}

#if WASM_DEBUG_SCRIPT
static b32 os_guishot(Os *os, Arena scratch, Str path)
{
    return edge_shot(os->gui, toedge(&scratch, path));
}

static void os_guisize(Os *os, i32 w, i32 h)
{
    edge_size(os->gui, w, h);
}

static i32 os_guimenu(Os *os, Arena scratch, Str path)
{
    return edge_menu(os->gui, toedge(&scratch, path));
}
#endif

#endif
