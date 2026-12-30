// main_darwin.cpp: the platform layer for macOS
//
// Most of it is in main_posix.cpp. Threads are in threads_darwin.cpp, and
// gui_darwin.mm has what needs Cocoa and Metal.
//
// This is free and unencumbered software released into the public domain.
#include "main_posix.cpp"

static i64 filetime(struct stat *s)
{
    return (i64)s->st_mtimespec.tv_sec*1000000000 + s->st_mtimespec.tv_nsec;
}

static b32 inputpath(char *path)
{
    return fcntl(0, F_GETPATH, path) != -1;
}

static i64 os_ticks(Os *)
{
    return (i64)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)/1000);
}

// Those with outlines, so not Apple Color Emoji, which is of pictures.
static Slice<Str> os_morefonts(Os *, Arena *a)
{
    static char const *const paths[] = {
        ("/System/Library/Fonts/\xe3\x83\x92\xe3\x83\xa9\xe3\x82\xae\xe3\x83\x8e"  // Hiragino Sans
         "\xe8\xa7\x92\xe3\x82\xb4\xe3\x82\xb7\xe3\x83\x83\xe3\x82\xaf W3.ttc"),
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/System/Library/Fonts/AppleSDGothicNeo.ttc",
        "/System/Library/Fonts/Apple Symbols.ttf",
    };
    return mapfonts(a, paths, countof(paths));
}
