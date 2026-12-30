// platform_gui.cpp: what a platform layer provides for the window
//
// It calls the gui_* functions (window.cpp), all on the window's thread.
//
// This is free and unencumbered software released into the public domain.
struct Gui;

#if _WIN32
#  define DRAWN_WITH "Direct3D 11"
#elif __APPLE__
#  define DRAWN_WITH "Metal"
#else
#  define DRAWN_WITH "OpenGL"
#endif

struct WinGeom {  // a window's place, in the system's units
    i32 x, y, w, h;
    b32 max;
    b32 ok;       // else it has none yet
};

enum : i32 {  // gui_input's kinds
    INPUT_MOVE,
    INPUT_BUTTON,
    INPUT_WHEEL,
    INPUT_KEY,
    INPUT_TEXT,
    INPUT_FOCUS,    // the window got the keyboard
    INPUT_OTHER,
};

enum : i32 {  // what os_guipresent does with a frame
    PRESENT_NONE,  // take in what is new of its fonts, no more
    PRESENT_DRAW,
    PRESENT_SHOW,  // and wait for the display, except on Linux
};

static b32     os_guiopen(Os *, Gui *, Arena, WinGeom);     // hidden
static void    os_guishow(Os *);
static b32     os_guiwait(Os *, i64 us);    // for events, and dispatch them: 0 at the end
static void    os_guinewframe(Os *);
static void    os_guipresent(Os *, i32 how, u32 clear);     // PRESENT_*
static i64     os_guirefresh(Os *);         // microseconds from one to the next
static void    os_guikeyrepeat(Os *, f32 *delay, f32 *interval);
static f32     os_guidoubleclick(Os *);     // seconds from one click to the next, at most
static void    os_guitheme(Os *, b32 dark);
static void    os_guititle(Os *, Arena, Str);
static Str     os_guiopenfile(Os *, Arena *, Str folder);  // asks the user for one, or null:
                                            //   it may come later, by gui_open
static char const *os_guiadapter(Os *);
static b32     os_guimenus(Os *);           // it shows the menus itself
static void    os_guiclose(Os *);
static void    os_guitell(Os *, Arena, Str);    // in a box of its own, to be read
static Str     os_font(Os *, i32 id);       // FONT_*
static Slice<Str> os_morefonts(Os *, Arena *);  // the system's, for what those lack
#if WASM_DEBUG_SCRIPT
static b32     os_guishot(Os *, Arena, Str path);   // the frame as it is, a BMP
static void    os_guisize(Os *, i32 w, i32 h);      // of what is in the window
static i32     os_guimenu(Os *, Arena, Str path);   // choose in those: 1, or 0 if it can't
                                                    //   be, or -1 if it has none
static void    os_print(Os *, Str);                 // to standard output
#endif
