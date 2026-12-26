// platform_gui.cpp: what a platform layer provides for the window
//
// It calls the gui_* functions (window.cpp), all on the window's thread.
//
// This is free and unencumbered software released into the public domain.
struct Gui;

struct WinGeom {  // a window's place, in pixels
    i32 x, y, w, h;
    b32 max;
    b32 ok;       // else it has none yet
};

static b32     os_guiopen(Os *, Gui *, Arena, Str title, WinGeom);  // hidden
static void    os_guishow(Os *);
static b32     os_guiwait(Os *, i64 us);    // for events, and dispatch them: 0 at the end
static void    os_guinewframe(Os *);
static void    os_guipresent(Os *, b32 present, u32 clear, i32 vsync);
static i64     os_guirefresh(Os *);         // microseconds from one to the next
static void    os_guikeyrepeat(Os *, f32 *delay, f32 *interval);
static b32     os_guitheme(Os *, b32 dark);
static void    os_guititle(Os *, Arena, Str);
static Str     os_guiopenfile(Os *, Arena *);   // asks the user for one, or null
static char const *os_guiadapter(Os *);
static void    os_guiclose(Os *);
static Str     os_font(Os *, i32 id);       // FONT_*
#if WASM_DEBUG_SCRIPT
static b32     os_guishot(Os *, Arena, Str path);   // the frame as it is, a BMP
#endif
