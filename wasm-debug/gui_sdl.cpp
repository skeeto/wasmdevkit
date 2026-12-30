// gui_sdl.cpp: the window for Linux, by SDL and OpenGL, and Dear ImGui's backends
//
// A translation unit of its own, the only one to see SDL, OpenGL and the
// backends, behind the plain C functions of gui_edge.cpp. All of it is on the
// main thread but edge_wake, edge_message, and the file dialog's answer.
//
// All is measured in pixels, as text is sharp only there. The window's own
// units are larger on Wayland, by the display's scale.
//
// SDL is the system's, of any version since 3.2.0.
//
// This is free and unencumbered software released into the public domain.
#include "gui_edge.cpp"

#define GL_GLEXT_PROTOTYPES     // for GL() alone, as nothing links with OpenGL
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

#define GL(f) ((decltype(&f))SDL_GL_GetProcAddress(#f))

enum {
    // It's never long, as SDL looks at the desktop's messages only between
    // waits: the theme changed, or a file was chosen in the dialog. Also, those
    // from 3.2.16 to 3.4.20 may sleep through a wake, though it's rare.
    WAIT_MOST = 250,    // milliseconds
};

static struct {
    EdgeHooks     hooks;
    SDL_Window   *window;
    SDL_GLContext context;
    unsigned      wakeevent;    // our own events: it only ends the wait,
    unsigned      fileevent;    //   and the file dialog's path, or null if it can't be shown
    int           wakeflag;     // hooks.wake is to be called, and a wakeevent is on its way
    int           dropped;      // how many files, or lines of text, so far
    Uint64        nofile;       // when a drop ended without one, or a drag left again
    int           geom[GEOM_COUNT];
    SDL_Scancode  held;         // the last key,
    int           repeats;      //   how often it repeated,
    Uint64        keyat;        //   and when it last did
    float         repdelay;     // the key repeat: seconds to the
    float         repgap;       // first, and between
} gui;

static int onwayland(void)
{
    char const *driver = SDL_GetCurrentVideoDriver();
    return driver && !strcmp(driver, "wayland");
}

static void complain(void)
{
    fprintf(stderr, "wasm-debug: %s\n", SDL_GetError());
}

static void push(unsigned type, void *data)  // on any thread
{
    SDL_Event e  = {};
    e.type       = type;
    e.user.data1 = data;
    SDL_PushEvent(&e);
}

extern "C" void edge_wake(void *)  // on any thread
{
    if (!__atomic_exchange_n(&gui.wakeflag, 1, __ATOMIC_ACQ_REL)) {
        push(gui.wakeevent, 0);
    }
}


// The window

static float density(void)  // pixels to the window's unit
{
    float d = SDL_GetWindowPixelDensity(gui.window);
    return d>0 ? d : 1;
}

static float scale(void)
{
    float s = SDL_GetWindowDisplayScale(gui.window);
    return s>0 ? SDL_roundf(s*120)/120 : 1;     // in the steps that Wayland has
}

static int init(void)  // once
{
    static int ok = -1;
    if (ok < 0) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");  // the environment's is before ours
        SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
        SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");  // that's for games
        #if WASM_DEBUG_SCRIPT
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "offscreen", SDL_HINT_OVERRIDE);
        #endif
        SDL_SetAppMetadata("wasm-debug", 0, "com.nullprogram.wasm-debug");
        ok = SDL_Init(SDL_INIT_VIDEO);
        gui.wakeevent = SDL_RegisterEvents(2);
        gui.fileevent = gui.wakeevent + 1;
    }
    return ok;
}

extern "C" float edge_scale0(void)
{
    float s = init() ? SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()) : 1;
    return s>0 ? s : 1;
}

// Where it was, if a display is still there that has its title, else where the
// system has it. Wayland knows no places, and doesn't tell what of a display
// is taken. One that there is no room for is maximized: a new one, or one that
// was on a larger display.
static SDL_Window *newwindow(int const *geom, int es)
{
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                        es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 2);

    int       w     = geom[GEOM_W];
    int       h     = geom[GEOM_H];
    int       n     = 0;
    int       on    = 0;    // the display that has its title is there,
    int       fits  = 0;    //   and one that is large enough
    SDL_Point title = {geom[GEOM_X]+w/2, geom[GEOM_Y]-8};
    SDL_Rect  room  = {0, 0, w, h};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &room);
    SDL_DisplayID *ids = SDL_GetDisplays(&n);
    for (int i = 0; geom[GEOM_OK] && i < n; i++) {
        SDL_Rect r = {};
        SDL_GetDisplayUsableBounds(ids[i], &r);
        fits |= w<=r.w && h<=r.h;
        if (!on && SDL_PointInRect(&title, &r)) {
            room = r;
            on   = 1;
        }
    }
    SDL_free(ids);
    #if WASM_DEBUG_SCRIPT
    room.w = room.h = 1<<20;    // the driver's display is small, and nothing is shown
    fits   = 1;
    #endif
    int bar = (int)(80*edge_scale0());  // the title's, and on Wayland the desktop's
    int w1  = SDL_min(w, room.w-bar);
    int h1  = SDL_min(h, room.h-bar);
    int max = geom[GEOM_MAX] || (geom[GEOM_OK] ? !fits : w1<w || h1<h);

    SDL_Window *r = SDL_CreateWindow("wasm-debug", max ? w1 : w, max ? h1 : h,
        SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY|
        (max ? SDL_WINDOW_MAXIMIZED : 0));
    if (r && on && !onwayland()) {
        SDL_SetWindowPosition(r, geom[GEOM_X], geom[GEOM_Y]);
    }
    return r;
}

// With OpenGL, or OpenGL ES. As a window is made for one of them, there's none
// if it can't be drawn in.
static int opened(int const *geom, int es)
{
    gui.window  = newwindow(geom, es);
    gui.context = gui.window ? SDL_GL_CreateContext(gui.window) : 0;
    if (!gui.context && es) {
        complain();
    }
    if (!gui.context && gui.window) {
        SDL_DestroyWindow(gui.window);
        gui.window = 0;
    }
    return gui.window != 0;
}

static void (*setime)(ImGuiContext *, ImGuiViewport *, ImGuiPlatformImeData *);

static void imeplace(ImGuiContext *c, ImGuiViewport *v, ImGuiPlatformImeData *d)
{
    ImGuiPlatformImeData t = *d;
    t.InputPos.x      /= density();
    t.InputPos.y      /= density();
    t.InputLineHeight /= density();
    setime(c, v, &t);
}

extern "C" void *edge_open(EdgeHooks *hooks, int const *geom)
{
    gui.hooks    = *hooks;
    gui.repdelay = 0.5f;
    gui.repgap   = 0.03f;
    memcpy(gui.geom, geom, sizeof(gui.geom));
    if (!init()) {
        complain();
        return 0;
    }
    int es = getenv("WASM_DEBUG_GLES") || !opened(geom, 0);     // that is for tests
    if (es && !opened(geom, 1)) {
        return 0;
    }
    SDL_GL_SetSwapInterval(0);  // sched.cpp has the pace, and a covered window would wait
    ImGui_ImplSDL3_InitForOpenGL(gui.window, gui.context);
    if (!ImGui_ImplOpenGL3_Init(es ? "#version 300 es" : "#version 150") ||
            !ImGui_ImplOpenGL3_CreateDeviceObjects()) {
        return 0;
    }
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
    setime = pio.Platform_SetImeDataFn;
    pio.Platform_SetImeDataFn = imeplace;
    hooks->scale(hooks->gui, scale());
    return &gui;
}

extern "C" void edge_show(void *)
{
    int max = SDL_GetWindowFlags(gui.window)&SDL_WINDOW_MAXIMIZED && !onwayland();
    SDL_ShowWindow(gui.window);
    if (max) {
        SDL_SyncWindow(gui.window);     // or placed may take its size for the one to go back to
    }
}

extern "C" void edge_close(void *)
{
    __atomic_store_n(&gui.wakeflag, 1, __ATOMIC_RELEASE);   // for good: no more events
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    SDL_DestroyWindow(gui.window);
    gui.window = 0;
}

// SDL before 3.2.12, such as Debian 13's, forgets on X11 that a window was
// opened maximized. But then the window fills its display.
static int maximized(void)
{
    SDL_Rect room   = {0, 0, 1<<30, 1<<30};
    int      w      = 0;
    int      h      = 0;
    int      top    = 0;
    int      left   = 0;
    int      bottom = 0;
    int      right  = 0;
    if (SDL_GetWindowFlags(gui.window) & SDL_WINDOW_MAXIMIZED) {
        return 1;
    } else if (onwayland() || SDL_GetVersion()>=SDL_VERSIONNUM(3, 2, 12)) {
        return 0;
    }
    SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(gui.window), &room);
    SDL_GetWindowSize(gui.window, &w, &h);
    SDL_GetWindowBordersSize(gui.window, &top, &left, &bottom, &right);
    return left+w+right>=room.w && top+h+bottom>=room.h;
}

static void placed(void)
{
    SDL_WindowFlags f = SDL_GetWindowFlags(gui.window);
    if (f & (SDL_WINDOW_HIDDEN|SDL_WINDOW_MINIMIZED|SDL_WINDOW_FULLSCREEN)) {
        return;
    }
    gui.geom[GEOM_OK]  = 1;
    gui.geom[GEOM_MAX] = maximized();
    if (!gui.geom[GEOM_MAX]) {
        SDL_GetWindowSize(gui.window, gui.geom+GEOM_W, gui.geom+GEOM_H);
        if (!onwayland()) {
            SDL_GetWindowPosition(gui.window, gui.geom+GEOM_X, gui.geom+GEOM_Y);
        }
    }
    gui.hooks.placed(gui.hooks.gui, gui.geom);
}


// Events

// Nothing says how the system repeats a held key but the key's own events.
// Those that had to wait come all at once, and say nothing.
static void learnrepeat(SDL_KeyboardEvent *k)
{
    float dt  = (float)(k->timestamp - gui.keyat) / 1e9f;
    gui.keyat = k->timestamp;
    if (!k->repeat || k->scancode!=gui.held) {
        gui.held    = k->scancode;
        gui.repeats = k->repeat;    // it goes on after another key, such as Shift
    } else if (!gui.repeats++) {
        gui.repdelay = dt>=0.1f && dt<=5 ? dt : gui.repdelay;
    } else {
        gui.repgap = dt>=0.005f && dt<=2 ? dt : gui.repgap;
    }
}

static void dispatch(SDL_Event *e)
{
    EdgeHooks *h    = &gui.hooks;
    int        kind = EDGE_OTHER;
    if (e->type == gui.wakeevent) {
        return;
    } else if (e->type == gui.fileevent) {
        if (e->user.data1) {
            h->drop(h->gui, (char *)e->user.data1);
        } else {
            h->tell(h->gui, "The system's file dialog can't be shown. A module can be dropped on "
                            "the window, or its path be typed at the top.");
        }
        SDL_free(e->user.data1);
        return;
    }
    switch (e->type) {
    case SDL_EVENT_QUIT:    // a signal, or the display is gone
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        h->close(h->gui);
        return;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        h->systheme(h->gui, edge_systheme(0));
        return;
    case SDL_EVENT_DROP_BEGIN:
        gui.dropped = 0;
        return;
    case SDL_EVENT_DROP_FILE:
    case SDL_EVENT_DROP_TEXT:   // a file's path, too, on X11 by SDL 3.4.2 and the like
        if (!gui.dropped++ && e->drop.data[0]=='/') {
            h->drop(h->gui, e->drop.data);
        }
        return;
    case SDL_EVENT_DROP_COMPLETE:
        gui.nofile = gui.dropped ? 0 : e->common.timestamp;
        return;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
        // As the pointer is back at once, that was a drop. SDL 3.4 loses the
        // files if their owner takes longer than 14 ms to name them. But a link
        // to the web looks the same.
        if (onwayland() && gui.nofile && e->common.timestamp-gui.nofile<100000000) {
            h->tell(h->gui, "No file arrived from that drop. If it was one, drop it again, or open "
                            "it from the File menu.");
        }
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_WINDOW_OCCLUDED:
        h->minimized(h->gui, 1);
        break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        h->scale(h->gui, scale());
        break;
    case SDL_EVENT_WINDOW_MOVED:
        placed();
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        placed();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_EXPOSED:
        h->minimized(h->gui, 0);
        h->force(h->gui);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        e->motion.x *= density();
        e->motion.y *= density();
        kind = EDGE_MOVE;
        break;
    case SDL_EVENT_KEY_DOWN:
        learnrepeat(&e->key);
        [[fallthrough]];
    case SDL_EVENT_KEY_UP:              kind = EDGE_KEY;    break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        e->button.windowID = SDL_GetWindowID(gui.window);   // none, if let go outside on X11
        kind = EDGE_BUTTON;
        break;
    case SDL_EVENT_MOUSE_WHEEL:         kind = EDGE_WHEEL;  break;
    case SDL_EVENT_TEXT_INPUT:          kind = EDGE_TEXT;   break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: kind = EDGE_FOCUS;  break;
    }
    if (ImGui_ImplSDL3_ProcessEvent(e)) {
        h->input(h->gui, kind);
    }
}

extern "C" int edge_wait(void *, long long us)
{
    SDL_Event e;
    int       ms = us<0 || us>WAIT_MOST*1000 ? (int)WAIT_MOST : (int)((us+999)/1000);
    for (int ok = SDL_WaitEventTimeout(&e, ms); ok; ok = SDL_PollEvent(&e)) {
        dispatch(&e);
    }
    if (__atomic_exchange_n(&gui.wakeflag, 0, __ATOMIC_ACQ_REL)) {
        gui.hooks.wake(gui.hooks.gui);
    }
    return 1;
}

extern "C" void edge_keyrepeat(void *, float *delay, float *interval)
{
    *delay    = gui.repdelay;
    *interval = gui.repgap;
}

extern "C" float edge_doubleclick(void)
{
    return 0.5f;
}


// Drawing

extern "C" long long edge_refresh(void *)
{
    SDL_DisplayMode const *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(gui.window));
    float hz = m ? m->refresh_rate : 0;
    return (long long)(1000000 / (hz>1 ? hz : 60));
}

extern "C" void edge_newframe(void *)
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    int w = 0;
    int h = 0;
    SDL_GetWindowSizeInPixels(gui.window, &w, &h);
    ImGui::GetIO().DisplaySize             = ImVec2((float)w, (float)h);
    ImGui::GetIO().DisplayFramebufferScale = ImVec2(1, 1);
}

static void draw(int w, int h, unsigned clear)
{
    GL(glViewport)(0, 0, w, h);
    GL(glClearColor)((float)(clear&255)/255, (float)(clear>>8&255)/255,
                     (float)(clear>>16&255)/255, 1);
    GL(glClear)(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

extern "C" void edge_present(void *, int how, unsigned clear)
{
    ImDrawData *dd = ImGui::GetDrawData();
    if (how == EDGE_SHOW) {
        draw((int)dd->DisplaySize.x, (int)dd->DisplaySize.y, clear);
        SDL_GL_SwapWindow(gui.window);
        return;
    }
    // A script's frames, too: they are many, for the processor to draw, and
    // only a shot is looked at
    for (int i = 0; dd->Textures && i < dd->Textures->Size; i++) {
        ImTextureData *tex = (*dd->Textures)[i];
        if (tex->Status != ImTextureStatus_OK) {
            ImGui_ImplOpenGL3_UpdateTexture(tex);
        }
    }
}

extern "C" char const *edge_adapter(void *)
{
    static char s[256];
    char const *gl = (char const *)GL(glGetString)(GL_RENDERER);
    int         v  = SDL_GetVersion();
    snprintf(s, sizeof(s), "%s, by SDL %d.%d.%d on %s", gl ? gl : "OpenGL",
             SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v),
             SDL_GetCurrentVideoDriver());
    return s;
}

#if WASM_DEBUG_SCRIPT
extern "C" void edge_size(void *, int width, int height)
{
    SDL_SetWindowSize(gui.window, width, height);
    SDL_SyncWindow(gui.window);
}

extern "C" int edge_shot(void *, char const *path)
{
    int    w     = (int)ImGui::GetDrawData()->DisplaySize.x;
    int    h     = (int)ImGui::GetDrawData()->DisplaySize.y;
    GLuint frame = 0;
    GLuint color = 0;
    GL(glGenFramebuffers)(1, &frame);
    GL(glGenRenderbuffers)(1, &color);
    GL(glBindFramebuffer)(GL_FRAMEBUFFER, frame);
    GL(glBindRenderbuffer)(GL_RENDERBUFFER, color);
    GL(glRenderbufferStorage)(GL_RENDERBUFFER, GL_RGBA8, w, h);
    GL(glFramebufferRenderbuffer)(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    draw(w, h, 0);
    SDL_Surface *s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    GL(glReadPixels)(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, s->pixels);
    GL(glBindFramebuffer)(GL_FRAMEBUFFER, 0);
    GL(glDeleteFramebuffers)(1, &frame);
    GL(glDeleteRenderbuffers)(1, &color);
    int ok = SDL_FlipSurface(s, SDL_FLIP_VERTICAL) && SDL_SaveBMP(s, path);
    SDL_DestroySurface(s);
    return ok;
}

extern "C" int edge_menu(void *, char const *)
{
    return -1;
}
#endif


// The desktop

extern "C" int edge_menus(void *)
{
    return 0;
}

extern "C" void edge_theme(void *, int) {}  // the title bar is as the desktop has it

extern "C" int edge_systheme(void *)
{
    return SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK;   // GNOME doesn't say so of light
}

extern "C" void edge_title(void *, char const *s)
{
    SDL_SetWindowTitle(gui.window, s);
}

static void SDLCALL answer(void *, char const *const *files, int)  // on any thread
{
    if (!files) {
        complain();
        push(gui.fileevent, 0);
    } else if (files[0] && files[0][0]) {   // else it was canceled
        push(gui.fileevent, SDL_strdup(files[0]));
    }
}

// It returns at once, as the file that is chosen comes as if it was dropped.
extern "C" int edge_opendialog(void *, char *, int, char *folder)
{
    static SDL_DialogFileFilter const filters[] = {
        {"WebAssembly modules (*.wasm)", "wasm"},
        {"All files", "*"},
    };
    char *in = 0;
    SDL_asprintf(&in, "%s/", folder);   // or some take it for a file's name
    SDL_ShowOpenFileDialog(answer, 0, gui.window, filters, SDL_arraysize(filters), in, 0);
    SDL_free(in);
    return 0;
}

extern "C" void edge_message(void *, char const *text)  // on any thread
{
    fprintf(stderr, "wasm-debug: %s\n", text);
    #if !WASM_DEBUG_SCRIPT
    if (SDL_WasInit(SDL_INIT_VIDEO) && SDL_IsMainThread()) {
        signal(SIGINT,  SIG_DFL);   // SDL's handlers would wait for the box
        signal(SIGTERM, SIG_DFL);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "wasm-debug", text, gui.window);
    }
    #endif
}

#define FONT(sym, file) \
    asm(".pushsection .rodata\n.balign 16\n.globl " #sym "\n.hidden " #sym "\n" #sym ":\n" \
        ".incbin \"" ASSETS "/" file "\"\n.globl " #sym "end\n.hidden " #sym "end\n" \
        #sym "end:\n.popsection\n"); \
    extern unsigned char const sym[], sym##end[]
FONT(font1, "Roboto-Medium.ttf");
FONT(font2, "JetBrainsMono-Regular.ttf");
FONT(font3, "codicon.ttf");

extern "C" void *edge_font(int id, int *len)
{
    static struct { unsigned char const *beg, *end; } const fonts[] = {
        {font1, font1end}, {font2, font2end}, {font3, font3end},
    };
    *len = (int)(fonts[id-1].end - fonts[id-1].beg);
    return (void *)fonts[id-1].beg;
}
