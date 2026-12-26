// main_win32.cpp: the platform layer for Windows, 10 and later
//
// gui_win32.cpp has what needs windows.h, and this what a few declarations
// will do for: files, memory, time and threads.
//
// This is free and unencumbered software released into the public domain.
#include "wasm-debug.cpp"

typedef unsigned short c16;

#define W32(r) extern "C" __declspec(dllimport) r __stdcall
W32(i32)    CloseHandle(void *);
W32(c16 *)  GetCommandLineW();
W32(b32)    CreateDirectoryW(c16 *, void *);
W32(void *) CreateFileW(c16 *, u32, u32, void *, u32, u32, void *);
W32(void *) CreateThread(void *, uz, u32 (__stdcall *)(void *), void *, u32, u32 *);
W32(b32)    DeleteFileW(c16 *);
W32(void)   ExitProcess(u32) __attribute((noreturn));
W32(u32)    GetCurrentDirectoryW(u32, c16 *);
W32(u32)    GetEnvironmentVariableW(c16 *, c16 *, u32);
W32(b32)    GetFileAttributesExW(c16 *, i32, void *);
W32(b32)    GetFileSizeEx(void *, i64 *);
W32(u32)    GetFileType(void *);
W32(u32)    GetFinalPathNameByHandleW(void *, c16 *, u32, u32);
W32(void *) GetStdHandle(u32);
W32(b32)    MoveFileExW(c16 *, c16 *, u32);
W32(i32)    MultiByteToWideChar(u32, u32, char const *, i32, c16 *, i32);
W32(b32)    QueryPerformanceCounter(i64 *);
W32(b32)    QueryPerformanceFrequency(i64 *);
W32(b32)    ReadFile(void *, void *, u32, u32 *, void *);
W32(b32)    SetCurrentDirectoryW(c16 *);
W32(void *) VirtualAlloc(void *, uz, u32, u32);
W32(b32)    VirtualFree(void *, uz, u32);
W32(i32)    WideCharToMultiByte(u32, u32, c16 const *, i32, char *, i32, char const *, b32 *);
W32(b32)    WriteFile(void *, void const *, u32, u32 *, void *);

struct Os {
    void  *gui;
    i64    freq;
    void (*fn)(void *);     // os_thread's, one at a time
    void  *arg;
};

enum : i64 { READ_MOST = (i64)2 << 30 };    // bytes of a file


// Text

static c16 *towide(Arena *a, Str s)
{
    i32  n = MultiByteToWideChar(65001, 0, s.cdata, (i32)s.len, 0, 0);
    c16 *r = alloc<c16>(a, n+1);
    MultiByteToWideChar(65001, 0, s.cdata, (i32)s.len, r, n);
    return r;
}

static Str fromwide(Arena *a, c16 const *s, i32 len = -1)
{
    i32 n = WideCharToMultiByte(65001, 0, s, len, 0, 0, 0, 0);
    Str r = {allocbytes(a, n), n - (len<0)};
    WideCharToMultiByte(65001, 0, s, len, (char *)r.data, n, 0, 0);
    return r;
}

static Str slashes(Str path)  // in place
{
    for (iz i = 0; i < path.len; i++) {
        path[i] = path[i]=='\\' ? '/' : path[i];
    }
    return path;
}


// Memory

extern "C" void w32gui_message(void *, unsigned short const *);

[[noreturn]] static void os_oom()
{
    w32gui_message(0, (c16 const *)u"There isn't enough memory to go on. Your breakpoints are saved.");
    ExitProcess(3);
}

enum : iz { HEADER = 64, FIRST = 1<<16 };   // bytes of the first that are committed

static Region *os_reserve(iz cap)
{
    iz all  = cap + HEADER;
    all    += -all & (FIRST-1);
    byte *p = (byte *)VirtualAlloc(0, (uz)all, 0x2000, 4);  // MEM_RESERVE, PAGE_READWRITE
    if (!p || !VirtualAlloc(p, FIRST, 0x1000, 4)) {         // MEM_COMMIT
        os_oom();
    }
    Region *r = (Region *)p;
    r->base      = p + HEADER;
    r->cap       = all - HEADER;
    r->committed = FIRST - HEADER;
    return r;
}

static void os_release(Region *r)
{
    VirtualFree(r, 0, 0x8000);                              // MEM_RELEASE
}

static b32 os_commit(Region *r, iz upto)
{
    if (upto > r->committed) {
        if (!VirtualAlloc(r->base, (uz)upto, 0x1000, 4)) {
            return 0;
        }
        regioncommitted(r, upto);
    }
    return 1;
}

static void os_decommit(Region *r, iz keep)
{
    keep = keep<FIRST-HEADER ? FIRST-HEADER : keep;
    byte *lo = (byte *)(((uz)(r->base+keep) + 4095) & ~(uz)4095);
    byte *hi = r->base + r->committed;
    if (lo < hi) {
        VirtualFree(lo, (uz)(hi-lo), 0x4000);               // MEM_DECOMMIT
        regioncommitted(r, lo - r->base);
    }
}


// Files

struct FileInfo {           // WIN32_FILE_ATTRIBUTE_DATA
    u32 attributes;
    u32 created[2];
    u32 accessed[2];
    u32 written[2];
    u32 sizehi;
    u32 sizelo;
};

static Stamp os_stamp(Os *, Arena a, Str path)
{
    FileInfo f = {};
    Stamp    r = {-1, 0};
    if (GetFileAttributesExW(towide(&a, path), 0, &f) && !(f.attributes&16)) {  // a folder
        r.size = (i64)f.sizehi<<32 | f.sizelo;
        r.time = (i64)f.written[1]<<32 | f.written[0];
    }
    return r;
}

static Str readhandle(Arena *perm, void *h)
{
    i64 size = 0;
    if (!GetFileSizeEx(h, &size) || size>READ_MOST) {
        return {};
    }
    Str r = {allocbytes(perm, size+1), size};
    for (iz at = 0; at < size;) {
        u32 want = size-at<(1<<30) ? (u32)(size-at) : 1u<<30;
        u32 got  = 0;
        if (!ReadFile(h, r.data+at, want, &got, 0)) {
            return {};
        } else if (!got) {
            r.len = at;     // it was cut meanwhile
            break;
        }
        at += got;
    }
    return r;
}

static Str os_readfile(Os *, Arena *perm, Str path)
{
    Arena t = *perm;
    // GENERIC_READ, FILE_SHARE_*, OPEN_EXISTING
    void *h = CreateFileW(towide(&t, path), 0x80000000, 7, 0, 3, 0, 0);
    if (h == (void *)-1) {
        return {};
    }
    Str r = readhandle(perm, h);
    CloseHandle(h);
    return r;
}

static void makefolders(c16 *path)  // of a file
{
    for (iz i = 3; path[i]; i++) {
        if (path[i]=='/' || path[i]=='\\') {
            c16 was = path[i];
            path[i] = 0;
            CreateDirectoryW(path, 0);
            path[i] = was;
        }
    }
}

static b32 os_writefile(Os *, Arena a, Str path, Str data)
{
    c16 *to   = towide(&a, path);
    c16 *temp = towide(&a, concat(&a, path, ".new"));
    void *h   = (void *)-1;
    for (i32 i = 0; i<2 && h==(void *)-1; i++) {
        if (i) {
            makefolders(temp);
        }
        h = CreateFileW(temp, 0x40000000, 0, 0, 2, 0, 0);   // GENERIC_WRITE, CREATE_ALWAYS
    }
    if (h == (void *)-1) {
        return 0;
    }
    b32 ok = 1;
    for (iz at = 0; ok && at<data.len;) {
        u32 want = data.len-at<(1<<30) ? (u32)(data.len-at) : 1u<<30;
        u32 did  = 0;
        ok = WriteFile(h, data.data+at, want, &did, 0);
        at += did;
    }
    ok &= CloseHandle(h);
    ok = ok && MoveFileExW(temp, to, 1);                    // MOVEFILE_REPLACE_EXISTING
    if (!ok) {
        DeleteFileW(temp);
    }
    return ok;
}

static c16 widebuf[1<<15];  // the longest that Windows has. The window's thread's

static Str os_folder(Os *, Arena *perm)
{
    u32 len = GetCurrentDirectoryW(countof(widebuf), widebuf);
    return slashes(fromwide(perm, widebuf, len<countof(widebuf) ? (i32)len : 0));
}

static b32 os_gofolder(Os *, Arena a, Str path)
{
    return SetCurrentDirectoryW(towide(&a, path));
}

static Str os_env(Os *, Arena *perm, Str name)
{
    Arena t   = *perm;
    u32   len = GetEnvironmentVariableW(towide(&t, name), widebuf, countof(widebuf));
    return len && len<countof(widebuf) ? fromwide(perm, widebuf, (i32)len) : Str{};
}


// Time and threads

static i64 os_ticks(Os *os)
{
    i64 t = 0;
    QueryPerformanceCounter(&t);
    return t/os->freq*1000000 + t%os->freq*1000000/os->freq;
}

static u32 __stdcall threadmain(void *arg)
{
    Os *os = (Os *)arg;
    os->fn(os->arg);
    return 0;
}

static void os_thread(Os *os, void (*fn)(void *), void *arg)
{
    os->fn  = fn;
    os->arg = arg;
    void *h = CreateThread(0, 0, threadmain, os, 0, 0);
    if (h) {
        CloseHandle(h);
    } else {
        fn(arg);
    }
}

extern "C" void w32gui_wake(void *);

static void os_wake(Os *os)
{
    w32gui_wake(os->gui);
}

extern "C" void wasmdebugassert(char const *expr, char const *file, int line)
{
    static u8 mem[1<<12];
    Arena a = {(byte *)mem, (byte *)mem + sizeof(mem), 0};
    Buf   b(&a, 1<<10);
    print(&b, "imgui: ");
    print(&b, utf8head(strof(file), 300));
    print(&b, ":");
    print(&b, (i64)line);
    print(&b, ": ");
    print(&b, utf8head(strof(expr), 300));
    print(&b, "\n");
    u32 n = 0;
    WriteFile(GetStdHandle((u32)-12), b.data, (u32)b.len, &n, 0);
}

#include "gui_win32.cpp"

#if WASM_DEBUG_SCRIPT
#  include "tests/script.cpp"
#endif

// What follows the program's own name on its command line. That is in
// quotes, or ends at a space.
static Str commandline(Arena *perm)
{
    c16 *w      = GetCommandLineW();
    b32  quoted = 0;
    for (; *w && (quoted || (*w!=' ' && *w!='\t')); w++) {
        quoted ^= *w == '"';
    }
    return trim(fromwide(perm, w));
}

// The file that a shell gave this program for its standard input, or null:
// it's meant for the program that is debugged.
static Str standardinput(Arena *perm)
{
    void *h = GetStdHandle((u32)-10);
    if (!h || h==(void *)-1 || GetFileType(h)!=1) {         // FILE_TYPE_DISK
        return {};
    }
    u32 len = GetFinalPathNameByHandleW(h, widebuf, countof(widebuf), 0);
    if (!len || len>=countof(widebuf)) {
        return {};
    }
    return dosform(perm, slashes(fromwide(perm, widebuf, (i32)len)));
}

extern "C" void wasmdebugmain()
{
    static Os os;
    QueryPerformanceFrequency(&os.freq);
    Arena perm    = newarena(os_reserve((iz)1<<28));
    Str   command = commandline(&perm);
    Str   input   = standardinput(&perm);
    if (command.len && input.len) {
        Buf b(&perm, 1<<10);
        print(&b, command);
        print(&b, " <\"");
        print(&b, input);
        print(&b, "\"");
        command = finish(&b);
    }
    wasmdebug(&os, command);
    ExitProcess(0);         // with the guest's thread, if it's in a system call
}
