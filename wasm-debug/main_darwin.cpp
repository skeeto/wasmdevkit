// main_darwin.cpp: the platform layer for macOS
//
// Files, memory and time. Threads are in threads_darwin.cpp, and
// gui_darwin.mm has what needs Cocoa and Metal.
//
// This is free and unencumbered software released into the public domain.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syslimits.h>
#include <time.h>
#include <unistd.h>

#include "wasm-debug.cpp"

struct Os {
    Str   folder;           // where it began
    i32   temps;            // files made, for their names
    void *gui;
};

enum : i32 { PATH_CAP  = PATH_MAX };        // the longest that macOS has,
enum : iz  { PATH_ROOM = 3*PATH_CAP };      //   and bytes for one and a little more
enum : i64 { READ_MOST = (i64)2 << 30 };    // bytes of a file
enum : i32 { IO_MOST = 1<<30 };             //   and at a time


// Memory

extern "C" void edge_message(void *, char const *);

[[noreturn]] static void os_oom()
{
    edge_message(0, "wasm-debug is out of memory and has to end.");
    _exit(3);
}

static iz pagesize()
{
    static iz n = sysconf(_SC_PAGESIZE);
    return n;
}

static iz pages(iz n)  // bytes of those that n need
{
    return n + (-n & (pagesize()-1));
}

// Its header has a page of its own, so that what is before the arena never
// goes with what is in it.
static Region *os_reserve(iz cap)
{
    iz    n = pagesize();
    void *p = mmap(0, (uz)(n+pages(cap)), PROT_NONE, MAP_PRIVATE|MAP_ANON|MAP_NORESERVE, -1, 0);
    if (p==MAP_FAILED || mprotect(p, (uz)n, PROT_READ|PROT_WRITE)) {
        os_oom();
    }
    Region *r = (Region *)p;
    r->base = (byte *)p + n;
    r->cap  = pages(cap);
    return r;
}

static void os_release(Region *r)
{
    #if PROSPERO_ARENACHECK
    arenaforget(r, r->base+r->cap);
    #endif
    munmap(r, (uz)(pagesize()+r->cap));
}

static b32 os_commit(Region *r, iz upto)
{
    iz from = pages(r->committed);
    iz to   = pages(upto);
    if (to>from && mprotect(r->base+from, (uz)(to-from), PROT_READ|PROT_WRITE)) {
        return 0;
    }
    if (upto > r->committed) {
        regioncommitted(r, upto);
    }
    return 1;
}

// The pages are mapped anew, as MADV_FREE could leave what was in them.
static void os_decommit(Region *r, iz keep)
{
    iz from = pages(keep);
    iz to   = pages(r->committed);
    if (from < to) {
        #if PROSPERO_ARENACHECK
        arenaforget(r->base+from, r->base+to);
        #endif
        if (mmap(r->base+from, (uz)(to-from), PROT_NONE,
                 MAP_PRIVATE|MAP_ANON|MAP_NORESERVE|MAP_FIXED, -1, 0) == MAP_FAILED) {
            os_oom();
        }
        regioncommitted(r, from);
    }
}


// Files

static Stamp os_stamp(Os *, Arena a, Str path)
{
    struct stat s = {};
    if (stat(cstr(&a, path), &s) || S_ISDIR(s.st_mode)) {
        return {-1, 0};
    }
    return {s.st_size, (i64)s.st_mtimespec.tv_sec*1000000000 + s.st_mtimespec.tv_nsec};
}

static b32 os_isfolder(Os *, Arena a, Str path)
{
    struct stat s = {};
    return !stat(cstr(&a, path), &s) && S_ISDIR(s.st_mode);
}

static Str readfd(Arena *perm, i32 fd, iz most)
{
    struct stat s = {};
    if (fstat(fd, &s) || !S_ISREG(s.st_mode)) {
        return {};
    }
    iz size = s.st_size<most ? s.st_size : most;
    if (size > READ_MOST) {
        return {};
    }
    Str r = {allocbytes(perm, size+1), size};
    for (iz at = 0; at < size;) {
        iz got = read(fd, r.data+at, (uz)(size-at<IO_MOST ? size-at : IO_MOST));
        if (got<0 && errno==EINTR) {
            continue;
        } else if (got < 0) {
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
    Arena t  = *perm;
    i32   fd = open(cstr(&t, path), O_RDONLY|O_CLOEXEC|O_NONBLOCK);  // it may be a pipe
    if (fd < 0) {
        return {};
    }
    Str r = readfd(perm, fd, most);
    close(fd);
    return r;
}

static void makefolders(char *path)  // of a file
{
    for (iz i = 1; path[i]; i++) {
        if (path[i] == '/') {
            path[i] = 0;
            mkdir(path, 0777);
            path[i] = '/';
        }
    }
}

static b32 writefd(i32 fd, Str s)
{
    for (iz at = 0; at < s.len;) {
        iz did = write(fd, s.data+at, (uz)(s.len-at<IO_MOST ? s.len-at : IO_MOST));
        if (did<0 && errno!=EINTR) {
            return 0;
        }
        at += did>0 ? did : 0;
    }
    return 1;
}

#if PROSPERO_ARENACHECK
static void os_arenafault(Str s)
{
    writefd(2, s);
}
#endif

static b32 os_writefile(Os *os, Arena a, Str path, Str data)
{
    char *real = alloc<char>(&a, PATH_CAP);
    path = realpath(cstr(&a, path), real) ? strof(real) : path;  // a link stays one
    char *to = cstr(&a, path);
    Buf   b(&a, path.len+32);
    print(&b, path);
    print(&b, ".");
    print(&b, (i64)getpid());  // another window may write it, too
    print(&b, "-");
    print(&b, (i64)os->temps++);
    char *temp = cstr(&a, finish(&b));
    i32   how  = O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC;
    i32   fd   = open(temp, how, 0666);
    if (fd < 0) {
        makefolders(temp);
        fd = open(temp, how, 0666);
    }
    if (fd < 0) {
        return 0;
    }
    b32 ok = writefd(fd, data);
    ok &= !close(fd);
    ok = ok && !rename(temp, to);
    if (!ok) {
        unlink(temp);
    }
    return ok;
}

static Str os_folder(Os *os, Arena *)
{
    return os->folder;
}

static Str os_env(Os *, Arena *perm, Str name)
{
    Arena t = *perm;
    char *s = getenv(cstr(&t, name));
    return s ? clone(perm, strof(s)) : Str{};
}

// Leave the folder that this began in, which a disk can't be ejected with. An
// application that isn't started by a shell begins at the root, where nobody
// has files: then it's the home folder.
static Str leavefolder(Os *os, Arena *perm, b32 shell)
{
    Str r = {};
    {
        Arena t = carve(perm, PATH_ROOM);
        char *s = alloc<char>(&t, PATH_CAP);
        r = clone(perm, getcwd(s, PATH_CAP) ? strof(s) : Str("/"));
    }
    if (!shell && r=="/") {
        Str home = os_env(os, perm, "HOME");
        r = home.len ? home : r;
    }
    chdir("/");
    return r;
}


// Time and threads

static i64 os_ticks(Os *)
{
    return (i64)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)/1000);
}

extern "C" void edge_wake(void *);

static void os_wake(Os *os)
{
    edge_wake(os->gui);
}


// The window

static char *toedge(Arena *a, Str s)
{
    return cstr(a, s);
}

static Str fromedge(Arena *a, char *s)
{
    return clone(a, strof(s));
}

#include "gui_edge.cpp"

// It's mapped, and only the parts that are drawn from are ever read.
static Str mapfont(char const *path)
{
    Str         r  = {};
    struct stat s  = {};
    i32         fd = open(path, O_RDONLY|O_CLOEXEC);
    if (fd < 0) {
        return {};
    }
    if (!fstat(fd, &s) && s.st_size>0 && s.st_size<=0x7fffffff) {
        void *p = mmap(0, (uz)s.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        r = p==MAP_FAILED ? Str{} : Str{(u8 *)p, s.st_size};
    }
    close(fd);
    return r;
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
    Slice<Str> r = {};
    for (iz i = 0; i < countof(paths); i++) {
        Str font = mapfont(paths[i]);
        r = font.data ? push(a, r, font) : r;
    }
    return r;
}

#if WASM_DEBUG_SCRIPT
static void os_print(Os *, Str s)
{
    writefd(1, s);
}

static i32 asserts;  // that failed in ImGui, for the script to fail too
#  include "tests/script.cpp"
#endif


// The program

// The file that a shell gave this program for its standard input, or null:
// it's meant for the program that is debugged.
static Str standardinput(Arena *perm)
{
    struct stat s = {};
    if (fstat(0, &s) || !S_ISREG(s.st_mode)) {
        return {};
    }
    char *path = alloc<char>(perm, PATH_CAP);
    b32   ok   = fcntl(0, F_GETPATH, path) != -1;
    i32   none = open("/dev/null", O_RDWR|O_CLOEXEC);
    dup2(none, 0);
    close(none);
    return ok ? strof(path) : Str{};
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
    writefd(2, finish(&b));
}

// What Swashm's own main does for its WASI host: an error for the guest
// instead of the end of us all, the standard streams' numbers taken, and as
// many descriptors as there may be.
static void readyhost()
{
    signal(SIGPIPE, SIG_IGN);
    for (i32 fd = 0; fd < 3; fd++) {
        if (fcntl(fd, F_GETFD) < 0) {
            open("/dev/null", O_RDWR);  // it gets the lowest that is free, this one
        }
    }
    struct rlimit r = {};
    if (!getrlimit(RLIMIT_NOFILE, &r)) {
        rlim_t most = r.rlim_max<OPEN_MAX ? r.rlim_max : OPEN_MAX;
        r.rlim_cur = r.rlim_cur<most ? most : r.rlim_cur;
        setrlimit(RLIMIT_NOFILE, &r);
    }
}

int main(int argc, char **argv)
{
    readyhost();
    Os    os   = {};
    Arena perm = newarena(os_reserve((iz)1<<28));
    os.folder  = leavefolder(&os, &perm, argc>1);
    Str input  = standardinput(&perm);
    Buf b(&perm, 1<<10);
    for (i32 i = 1; i < argc; i++) {
        printargument(&b, strof(argv[i]));
    }
    Str command = withinput(&perm, finish(&b), input);
    _exit(wasmdebug(&os, command));  // with the guest's thread, if it's in a system call
}
