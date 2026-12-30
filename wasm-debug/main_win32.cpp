// main_win32.cpp: the platform layer for Windows, 10 and later
//
// Files, memory and time, by a few declarations of its own. Threads are in
// threads_win32.cpp, and gui_win32.cpp has what needs windows.h.
//
// This is free and unencumbered software released into the public domain.
#include "wasm-debug.cpp"

enum : i32 {
    CREATE_ALWAYS             = 2,
    FILE_ATTRIBUTE_DIRECTORY  = 0x10,
    FILE_MAP_READ             = 4,
    FILE_SHARE_ALL            = 7,
    FILE_TYPE_DISK            = 1,
    GENERIC_READ              = (i32)0x80000000,
    GENERIC_WRITE             = 0x40000000,
    GetFileExInfoStandard     = 0,
    MEM_COMMIT                = 0x1000,
    MEM_DECOMMIT              = 0x4000,
    MEM_RELEASE               = 0x8000,
    MEM_RESERVE               = 0x2000,
    MOVEFILE_REPLACE_EXISTING = 1,
    OPEN_EXISTING             = 3,
    PAGE_READONLY             = 2,
    PAGE_READWRITE            = 4,
    STD_ERROR_HANDLE          = -12,
    STD_INPUT_HANDLE          = -10,
    STD_OUTPUT_HANDLE         = -11,
};

enum : uz {
    INVALID_HANDLE_VALUE = (uz)-1,
};

struct Filetime {
    u32 lo;
    u32 hi;
};

struct FileAttributes {  // WIN32_FILE_ATTRIBUTE_DATA
    u32      attr;
    Filetime ctime;
    Filetime atime;
    Filetime mtime;
    u32      sizehi;
    u32      sizelo;
};
static_assert(sizeof(FileAttributes) == 36);

using c16 = decltype(u'0');

#define W32(r, p) extern "C" __declspec(dllimport) r __stdcall p noexcept
W32(b32,    CloseHandle(uz));
W32(b32,    CreateDirectoryW(c16 *, uz));
W32(uz,     CreateFileMappingW(uz, uz, i32, i32, i32, c16 *));
W32(uz,     CreateFileW(c16 *, i32, i32, uz, i32, i32, uz));
W32(b32,    DeleteFileW(c16 *));
W32(void,   ExitProcess[[noreturn]](i32));
W32(c16 *,  GetCommandLineW());
W32(i32,    GetCurrentDirectoryW(i32, c16 *));
W32(i32,    GetCurrentProcessId());
W32(i32,    GetEnvironmentVariableW(c16 *, c16 *, i32));
W32(b32,    GetFileAttributesExW(c16 *, i32, FileAttributes *));
W32(b32,    GetFileSizeEx(uz, i64 *));
W32(i32,    GetFileType(uz));
W32(i32,    GetFinalPathNameByHandleW(uz, c16 *, i32, i32));
W32(uz,     GetStdHandle(i32));
W32(i32,    GetSystemDirectoryW(c16 *, i32));
W32(i32,    GetSystemWindowsDirectoryW(c16 *, i32));
W32(u8 *,   MapViewOfFile(uz, i32, i32, i32, uz));
W32(b32,    MoveFileExW(c16 *, c16 *, i32));
W32(b32,    QueryPerformanceCounter(i64 *));
W32(b32,    QueryPerformanceFrequency(i64 *));
W32(b32,    ReadFile(uz, u8 *, i32, i32 *, uz));
W32(b32,    SetCurrentDirectoryW(c16 *));
W32(b32,    SetStdHandle(i32, uz));
W32(byte *, VirtualAlloc(byte *, iz, i32, i32));
W32(b32,    VirtualFree(byte *, iz, i32));
W32(b32,    WriteFile(uz, u8 *, i32, i32 *, uz));

struct Os {
    Str    folder;          // where it began
    i32    temps;           // files made, for their names
    void  *gui;
    i64    freq;
};

enum : i32 { PATH_CAP  = 1<<15 };           // the longest that Windows has,
enum : iz  { PATH_ROOM = 3*PATH_CAP };      //   and bytes for one and a little more
enum : i64 { READ_MOST = (i64)2 << 30 };    // bytes of a file
enum : i32 { IO_MOST = 1<<30 };             //   and at a time


// UTF-16, by Prospero's wide.cpp

static iz utf16encode(c16 *s, i32 c)
{
    if (c > 0x10ffff) {
        c = 0xfffd;
    } else if (c >= 0x10000) {
        c -= 0x10000;
        s[0] = (c16)(0xd800 + (c >> 10));
        s[1] = (c16)(0xdc00 + (c & 0x3ff));
        return 2;
    }
    s[0] = (c16)c;
    return 1;
}

// Convert UTF-8 (or WTF-8) to null-terminated UTF-16.
static c16 *towide(Arena *a, Str s)
{
    c16 *r = alloc<c16>(a, s.len+1);  // never more units than bytes
    iz   n = 0;
    for (iz i = 0; i < s.len;) {
        n += utf16encode(r+n, utf8decode(s, &i));
    }
    return r;
}

// Convert UTF-16 to UTF-8. Unpaired surrogates become WTF-8, so that file
// names come back the same from towide.
static Str fromwide(Arena *a, c16 *s, iz len)
{
    Str r  = {};
    r.data = allocbytes(a, 3*len);  // worst case
    for (iz i = 0; i < len; i++) {
        i32 c = s[i];
        if (c>=0xd800 && c<=0xdbff && i+1<len && s[i+1]>=0xdc00 && s[i+1]<=0xdfff) {
            c = 0x10000 + ((c - 0xd800)<<10) + (s[++i] - 0xdc00);
        }
        r.len += utf8encode(r.data+r.len, c);
    }
    a->beg = (byte *)(r.data + r.len);  // return the unused tail
    return r;
}

static Str fromwide(Arena *a, c16 *s)
{
    iz len = 0;
    for (; s[len]; len++) {}
    return fromwide(a, s, len);
}

// An absolute path in the form that Windows takes at any length. It takes it
// as it is, so without "." or "..".
static c16 *widepath(Arena *a, Str path)
{
    b32 drive = isdrive(path) && path.len>2 && issep(path[2], 1);
    b32 share = path.len>2 && issep(path[0], 1) && issep(path[1], 1) &&
                path[2]!='?' && path[2]!='.';
    Buf b(a, path.len+16);
    print(&b, drive ? Str("\\\\?\\") : share ? Str("\\\\?\\UNC\\") : Str{});
    print(&b, share ? cuthead(path, 2) : path);
    Str r = finish(&b);
    for (iz i = 0; i < r.len; i++) {
        r[i] = r[i]=='/' ? '\\' : r[i];
    }
    return towide(a, r);
}

static Str slashes(Str path)  // in place
{
    for (iz i = 0; i < path.len; i++) {
        path[i] = path[i]=='\\' ? '/' : path[i];
    }
    return path;
}


// Memory

extern "C" void edge_message(void *, c16 const *);

[[noreturn]] static void os_oom()
{
    edge_message(0, u"wasm-debug is out of memory and has to end.");
    ExitProcess(3);
}

enum : iz { HEADER = 64, FIRST = 1<<16 };   // bytes: Region's own, and committed at first

static Region *os_reserve(iz cap)
{
    iz all  = cap + HEADER;
    all    += -all & (FIRST-1);
    byte *p = VirtualAlloc(0, all, MEM_RESERVE, PAGE_READWRITE);
    if (!p || !VirtualAlloc(p, FIRST, MEM_COMMIT, PAGE_READWRITE)) {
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
    #if PROSPERO_ARENACHECK
    arenaforget(r, r->base+r->cap);
    #endif
    VirtualFree((byte *)r, 0, MEM_RELEASE);
}

static b32 os_commit(Region *r, iz upto)
{
    if (upto > r->committed) {
        if (!VirtualAlloc(r->base, upto, MEM_COMMIT, PAGE_READWRITE)) {
            return 0;
        }
        regioncommitted(r, upto);
    }
    return 1;
}

static void os_decommit(Region *r, iz keep)
{
    keep = keep<FIRST-HEADER ? FIRST-HEADER : keep;
    byte *lo = r->base + keep;
    byte *hi = r->base + r->committed;
    lo += -(uz)lo & 4095;
    if (lo < hi) {
        #if PROSPERO_ARENACHECK
        arenaforget(lo, hi);
        #endif
        VirtualFree(lo, hi-lo, MEM_DECOMMIT);
        regioncommitted(r, lo - r->base);
    }
}


// Files

static FileAttributes fileattributes(Arena a, Str path)  // all zeros if there is none
{
    FileAttributes r = {};
    GetFileAttributesExW(widepath(&a, path), GetFileExInfoStandard, &r);
    return r;
}

static Stamp os_stamp(Os *, Arena a, Str path)
{
    FileAttributes f = fileattributes(a, path);
    if (!f.attr || f.attr&FILE_ATTRIBUTE_DIRECTORY) {
        return {-1, 0};
    }
    return {(i64)f.sizehi<<32 | f.sizelo, (i64)f.mtime.hi<<32 | f.mtime.lo};
}

static b32 os_isfolder(Os *, Arena a, Str path)
{
    return (fileattributes(a, path).attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

static Str readhandle(Arena *perm, uz h, iz most)
{
    i64 size = 0;
    if (!GetFileSizeEx(h, &size)) {
        return {};
    }
    size = size<most ? size : most;
    if (size > READ_MOST) {
        return {};
    }
    Str r = {allocbytes(perm, size+1), size};
    for (iz at = 0; at < size;) {
        i32 want = size-at<IO_MOST ? (i32)(size-at) : (i32)IO_MOST;
        i32 got  = 0;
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

static Str os_readfile(Os *, Arena *perm, Str path, iz most)
{
    Arena t = *perm;
    uz    h = CreateFileW(widepath(&t, path), GENERIC_READ, FILE_SHARE_ALL, 0,
                          OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        return {};
    }
    Str r = readhandle(perm, h, most);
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

static b32 writehandle(uz h, Str s)
{
    b32 ok = 1;
    for (iz at = 0; ok && at<s.len;) {
        i32 want = s.len-at<IO_MOST ? (i32)(s.len-at) : (i32)IO_MOST;
        i32 did  = 0;
        ok = WriteFile(h, s.data+at, want, &did, 0);
        at += did;
    }
    return ok;
}

#if PROSPERO_ARENACHECK
static void os_arenafault(Str s)
{
    writehandle(GetStdHandle(STD_ERROR_HANDLE), s);
}
#endif

static b32 os_writefile(Os *os, Arena a, Str path, Str data)
{
    c16 *to = widepath(&a, path);
    Buf  b(&a, path.len+32);
    print(&b, path);
    print(&b, ".");
    print(&b, (i64)GetCurrentProcessId());  // another window may write it, too
    print(&b, "-");
    print(&b, (i64)os->temps++);
    c16 *temp = widepath(&a, finish(&b));
    uz   h    = CreateFileW(temp, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        makefolders(temp);
        h = CreateFileW(temp, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    }
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    b32 ok = writehandle(h, data);
    ok &= CloseHandle(h);
    ok = ok && MoveFileExW(temp, to, MOVEFILE_REPLACE_EXISTING);
    if (!ok) {
        DeleteFileW(temp);
    }
    return ok;
}

static Str os_folder(Os *os, Arena *)
{
    return os->folder;
}

// Leave the folder that this began in, which can't be removed or renamed as
// long as it's the current one of any process.
static Str leavefolder(Arena *perm)
{
    Arena t   = carve(perm, PATH_ROOM);
    c16  *w   = alloc<c16>(&t, PATH_CAP);
    i32   len = GetCurrentDirectoryW(PATH_CAP, w);
    Str   r   = slashes(fromwide(perm, w, len<PATH_CAP ? len : 0));
    if (GetSystemDirectoryW(w, PATH_CAP)) {
        SetCurrentDirectoryW(w);
    }
    return r;
}

static Str os_env(Os *, Arena *perm, Str name)
{
    Arena t   = carve(perm, PATH_ROOM);
    c16  *w   = alloc<c16>(&t, PATH_CAP);
    i32   len = GetEnvironmentVariableW(towide(&t, name), w, PATH_CAP);
    return len && len<PATH_CAP ? fromwide(perm, w, len) : Str{};
}


// Time and threads

static i64 os_ticks(Os *os)
{
    i64 t = 0;
    QueryPerformanceCounter(&t);
    return t/os->freq*1000000 + t%os->freq*1000000/os->freq;
}

extern "C" void edge_wake(void *);

static void os_wake(Os *os)
{
    edge_wake(os->gui);
}

static c16 *toedge(Arena *a, Str s)
{
    return towide(a, s);
}

static Str fromedge(Arena *a, c16 *s)
{
    return slashes(fromwide(a, s));
}

#include "gui_edge.cpp"

// It's mapped, and only the parts that are drawn from are ever read.
static Str mapfont(Arena scratch, Str name)
{
    c16 *w = alloc<c16>(&scratch, PATH_CAP);
    if (!GetSystemWindowsDirectoryW(w, PATH_CAP)) {
        return {};
    }
    Str path = concat(&scratch, concat(&scratch, fromwide(&scratch, w), "\\Fonts\\"), name);
    uz  h    = CreateFileW(widepath(&scratch, path), GENERIC_READ, FILE_SHARE_ALL, 0,
                           OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        return {};
    }
    i64 len = 0;
    uz  map = GetFileSizeEx(h, &len) && len<=0x7fffffff
            ? CreateFileMappingW(h, 0, PAGE_READONLY, 0, 0, 0) : 0;
    Str r   = {map ? MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0) : 0, len};
    if (map) {
        CloseHandle(map);
    }
    CloseHandle(h);
    return r;
}

static Slice<Str> os_morefonts(Os *, Arena *a)
{
    static Str const names[] = {"YuGothM.ttc", "msyh.ttc", "malgun.ttf", "seguisym.ttf",
                                "seguiemj.ttf"};
    Slice<Str> r = {};
    for (iz i = 0; i < countof(names); i++) {
        Str font = mapfont(*a, names[i]);
        r = font.data ? push(a, r, font) : r;
    }
    return r;
}

#if WASM_DEBUG_SCRIPT
static void os_print(Os *, Str s)
{
    writehandle(GetStdHandle(STD_OUTPUT_HANDLE), s);
}
#endif

#if WASM_DEBUG_SCRIPT
static i32 asserts;  // that failed in ImGui, for the script to fail too
#  include "tests/script.cpp"
#endif


// The program

// What follows the program's own name on its command line. That is in
// quotes, or ends at a space.
static Str commandline(Arena *perm)
{
    c16 *w      = GetCommandLineW();
    b32  quoted = 0;
    for (; *w && (quoted || (*w!=' ' && *w!='\t')); w++) {
        quoted ^= *w == '"';
    }
    Str s = fromwide(perm, w);
    Arena scratch = carve(perm, 4*(s.len+64));
    Buf   b(perm, s.len+64);
    for (iz i = 0;;) {
        for (; i<s.len && wordgap(s[i]); i++) {}
        if (i >= s.len) {
            break;
        }
        Arena t = scratch;
        printargument(&b, commandword(&t, s, &i).text);
    }
    return finish(&b);
}

// The file that a shell gave this program for its standard input, or null:
// it's meant for the program that is debugged.
static Str standardinput(Arena *perm)
{
    uz h = GetStdHandle(STD_INPUT_HANDLE);
    if (!h || h==INVALID_HANDLE_VALUE || GetFileType(h)!=FILE_TYPE_DISK) {
        return {};
    }
    Arena t   = carve(perm, PATH_ROOM);
    c16  *w   = alloc<c16>(&t, PATH_CAP);
    i32   len = GetFinalPathNameByHandleW(h, w, PATH_CAP, 0);
    SetStdHandle(STD_INPUT_HANDLE, 0);
    CloseHandle(h);  // or nobody could replace the file as long as this runs
    if (!len || len>=PATH_CAP) {
        return {};
    }
    return dosform(perm, slashes(fromwide(perm, w, len)));
}

extern "C" void wasmdebugassert(char const *expr, char const *file, int line)
{
    #if WASM_DEBUG_SCRIPT
    asserts++;
    #endif
    static u8 mem[1<<12];
    Arena a = {(byte *)mem, (byte *)mem + sizeof(mem)};
    Buf   b(&a, 1<<10);
    print(&b, "imgui: ");
    print(&b, utf8head(strof(file), 300));
    print(&b, ":");
    print(&b, (i64)line);
    print(&b, ": ");
    print(&b, utf8head(strof(expr), 300));
    print(&b, "\n");
    writehandle(GetStdHandle(STD_ERROR_HANDLE), finish(&b));
}

extern "C" void wasmdebugmain()
{
    Os os = {};
    QueryPerformanceFrequency(&os.freq);
    Arena perm    = newarena(os_reserve((iz)1<<28));
    os.folder     = leavefolder(&perm);
    Str   command = commandline(&perm);
    Str   input   = standardinput(&perm);
    command = withinput(&perm, command, input);
    ExitProcess(wasmdebug(&os, command));  // with the guest's thread, if it's in a system call
}
