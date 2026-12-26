// platform.cpp: what a platform layer provides, beside what engine.cpp asks
//
// An Arena * takes the results, and an Arena is scratch. Paths are UTF-8,
// with slashes, and absolute or by the current folder.
//
// This is free and unencumbered software released into the public domain.
struct Os;

struct Stamp {  // of a file, to tell whether it was changed
    i64 size;   // -1 if there is none
    i64 time;   // only to compare with another
};

static Stamp os_stamp(Os *, Arena, Str path);
static Str   os_readfile(Os *, Arena *, Str path);      // null data if it can't be
static b32   os_writefile(Os *, Arena, Str path, Str);  // all of it or nothing, and
                                                        //   its folder if there's none
static Str   os_folder(Os *, Arena *);                  // the current one
static b32   os_gofolder(Os *, Arena, Str path);        // make another that
static Str   os_env(Os *, Arena *, Str name);           // null data if it isn't set
static i64   os_ticks(Os *);                            // microseconds
static void  os_thread(Os *, void (*)(void *), void *); // begin one, or call it here
static void  os_wake(Os *);     // on any thread: have the window's call sessionlook
