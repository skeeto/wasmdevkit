// main_linux.cpp: the platform layer for Linux
//
// Most of it is in main_posix.cpp. Threads are in threads_linux.cpp, and
// gui_sdl.cpp has what needs SDL and OpenGL.
//
// This is free and unencumbered software released into the public domain.
#include "main_posix.cpp"

static i64 filetime(struct stat *s)
{
    return (i64)s->st_mtim.tv_sec*1000000000 + s->st_mtim.tv_nsec;
}

// Its name may be gone, as a shell removes the file of a here-document at
// once, or be another file's by now.
static b32 inputpath(char *path)
{
    struct stat is    = {};
    struct stat named = {};
    return readlink("/proc/self/fd/0", path, PATH_CAP-1)>0 && !fstat(0, &is) &&
           !stat(path, &named) && is.st_dev==named.st_dev && is.st_ino==named.st_ino;
}

static i64 os_ticks(Os *)
{
    struct timespec t = {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (i64)t.tv_sec*1000000 + t.tv_nsec/1000;
}

// Where Debian, Arch and Fedora have them. Fedora installs another font for
// Chinese, Japanese and Korean at first, whose kind of outlines (CFF2) ImGui
// can't read.
static Slice<Str> os_morefonts(Os *, Arena *a)
{
    static char const *const paths[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/google-noto-sans-cjk-fonts/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
    };
    return mapfonts(a, paths, countof(paths));
}
