// platform.cpp: what a platform layer provides, beside what engine.cpp asks
//
// An Arena * takes the results, and an Arena is scratch. Paths are absolute,
// UTF-8 with slashes. Nothing here is by the current folder: this stays in
// none that the user might want to remove.
//
// This is free and unencumbered software released into the public domain.
struct Os;

struct Stamp {  // of a file, to tell whether it was changed
    i64 size;   // -1 if there is none
    i64 time;   // only to compare with another
};

#if _WIN32
enum : i32 { WINPATHS = 1 };  // for normpath and pathroot
#else
enum : i32 { WINPATHS = 0 };
#endif

#if _WIN32 || __APPLE__
enum : i32 { FOLDPATHS = 1 };  // a.wasm and A.wasm are one file, unless set otherwise
#else
enum : i32 { FOLDPATHS = 0 };
#endif

// Whether two files on this machine are the same, by their paths.
static b32 samepath(Str a, Str b)
{
    return FOLDPATHS ? equalfold(a, b) : a==b;
}

// On a Mac, Cmd is what Ctrl is elsewhere. ImGui has them the other way round
// there: its Ctrl is Cmd, and its Super is Ctrl.
#if __APPLE__
enum : i32 { MACKEYS = 1 };
#  define CTRLKEY "Cmd"
#else
enum : i32 { MACKEYS = 0 };
#  define CTRLKEY "Ctrl"
#endif

static Stamp os_stamp(Os *, Arena, Str path);
static Str   os_readfile(Os *, Arena *, Str path, iz most = I64MAX);  // so many bytes of
                                                        //   it, null data if it can't be
static b32   os_writefile(Os *, Arena, Str path, Str);  // all of it or nothing, and
                                                        //   its folder if there's none
static Str   os_folder(Os *, Arena *);                  // where this began
static b32   os_isfolder(Os *, Arena, Str path);        // it's there, and is one
static Str   os_env(Os *, Arena *, Str name);           // null data if it isn't set
static i64   os_ticks(Os *);                            // microseconds
static void  os_wake(Os *);     // on any thread: have the window's call sessionpoll
