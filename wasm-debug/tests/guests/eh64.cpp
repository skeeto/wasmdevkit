// eh64: C++'s exceptions on wasm64. The kit has no C++ library for that, so
// here is as much of one as these throws take. Its structures are those of
// libc++abi's cxa_exception.h and private_typeinfo.h, and of libunwind's
// Unwind-wasm.c, where the pointers are 8 bytes.
typedef unsigned char     u8;
typedef unsigned long     uptr;
typedef unsigned long long u64;

namespace std {
struct type_info {
    virtual ~type_info();
    char const *name;
};
type_info::~type_info() {}
[[noreturn]] void terminate() noexcept { __builtin_trap(); }
}

namespace __cxxabiv1 {
struct __fundamental_type_info : std::type_info { ~__fundamental_type_info() override; };
struct __class_type_info       : std::type_info { ~__class_type_info() override; };
struct __si_class_type_info    : __class_type_info {
    ~__si_class_type_info() override;
    __class_type_info const *base;
};
struct __vmi_class_type_info   : __class_type_info {
    ~__vmi_class_type_info() override;
    unsigned flags;
    unsigned count;
    struct { __class_type_info const *type; long bits; } bases[1];
};
__fundamental_type_info::~__fundamental_type_info() {}
__class_type_info::~__class_type_info() {}
__si_class_type_info::~__si_class_type_info() {}
__vmi_class_type_info::~__vmi_class_type_info() {}
}
using namespace __cxxabiv1;

struct Unwind {                             // _Unwind_Exception
    u64   exception_class;
    void *exception_cleanup;
    uptr  private_1;
    uptr  private_2;
} __attribute__((aligned(16)));

struct Header {                             // __cxa_exception, __LP64__
    void            *reserve;
    uptr             referenceCount;
    std::type_info  *exceptionType;
    void          *(*exceptionDestructor)(void *);
    void           (*unexpectedHandler)();
    void           (*terminateHandler)();
    Header          *nextException;
    int              handlerCount;
    int              handlerSwitchValue;
    u8 const        *actionRecord;
    u8 const        *languageSpecificData;
    void            *catchTemp;
    void            *adjustedPtr;
    Unwind           unwindHeader;
};

struct Context {                            // _Unwind_LandingPadContext
    uptr lpad_index;
    uptr lsda;
    uptr selector;
};

static uptr uleb(u8 const *&p)              // enough for tables as small as these
{
    uptr r = 0;
    for (int s = 0;; s += 7) {
        r |= (uptr)(*p&127) << s;
        if (*p++ < 128) return r;
    }
}

static bool takes(std::type_info const *want, std::type_info const *is)
{
    if (is->name == want->name) return true;
    uptr const kind = *(uptr const *)is;
    __si_class_type_info  si;               // whose vtables say which it is
    __vmi_class_type_info vmi;
    if (kind == *(uptr *)&si) return takes(want, ((__si_class_type_info const *)is)->base);
    if (kind != *(uptr *)&vmi) return false;
    __vmi_class_type_info const *v = (__vmi_class_type_info const *)is;
    for (unsigned i = 0; i < v->count; i++) {
        if (v->bases[i].bits&2 && takes(want, v->bases[i].type)) return true;
    }
    return false;
}

void operator delete(void *, uptr) noexcept {}

__asm__ (".tagtype __cpp_exception i64\n"
         ".globl __cpp_exception\n"
         "__cpp_exception:\n");

extern "C" {
static Context __wasm_lpad_context;
Context *_Unwind_GetWasmLPadContext() { return &__wasm_lpad_context; }
static Header *caught;
alignas(16) static char room[8][256];
static int used;

void *__cxa_allocate_exception(uptr) { return room[used++&7] + sizeof(Header); }
void __cxa_free_exception(void *) {}

[[noreturn]] void __cxa_throw(void *object, std::type_info *type, void *(*destroy)(void *))
{
    Header *h = (Header *)object - 1;
    h->referenceCount = 1;
    h->exceptionType  = type;
    h->exceptionDestructor = destroy;
    h->handlerCount   = 0;
    h->unwindHeader.exception_class = 0x434c4e47432b2b00;   // "CLNGC++\0"
    __builtin_wasm_throw(0, &h->unwindHeader);
}

void *__cxa_begin_catch(void *u)
{
    Header *h = (Header *)((Unwind *)u + 1) - 1;
    h->handlerCount = (h->handlerCount<0 ? -h->handlerCount : h->handlerCount) + 1;
    h->nextException = caught;
    caught = h;
    return h + 1;
}

void __cxa_end_catch()
{
    Header *h = caught;
    caught = h->nextException;
    h->handlerCount += h->handlerCount<0 ? 1 : -1;
}

[[noreturn]] void __cxa_rethrow()
{
    caught->handlerCount = -caught->handlerCount;
    __builtin_wasm_throw(0, &caught->unwindHeader);
}

int __gxx_wasm_personality_v0(void *u)      // which a pad calls itself
{
    Header   *h = (Header *)((Unwind *)u + 1) - 1;
    u8 const *p = (u8 const *)__wasm_lpad_context.lsda + 2;     // both kinds of code are known
    uptr      n = uleb(p);
    std::type_info const *const *types = (std::type_info const *const *)(p + n);
    p++;
    n = uleb(p);
    u8 const *actions = p + n;
    uptr      action  = 0;
    for (unsigned i = 0; i <= (unsigned)__wasm_lpad_context.lpad_index; i++) {
        uleb(p);
        action = uleb(p);
    }
    __wasm_lpad_context.selector = 0;
    for (p = actions + action - 1; action;) {
        uptr type = *p++;                   // each a sleb of one byte
        u8   next = *p;
        if (type && (!types[-(long)type] || takes(types[-(long)type], h->exceptionType))) {
            __wasm_lpad_context.selector = type;
            break;
        }
        if (!next) break;
        p += (signed char)(next << 1) >> 1;
    }
    return 7;
}
}

struct A              { long a = 1; };
struct B              { long b = 2; };
struct C : B          { long c = 3; };
struct M : A, B       { long m = 4; };
struct Other          { long o = 5; };
struct Dtor           { int *n; ~Dtor() { ++*n; } };

static int destroyed;

[[gnu::noinline]] static void thrower(int k)
{
    Dtor d{&destroyed};
    switch (k) {
    case 0: throw 7;
    case 1: throw A{};
    case 2: throw C{};
    case 3: throw M{};
    }
}

[[gnu::noinline]] static int catches(int k)
{
    try {
        thrower(k);
    } catch (Other &)   { return 1;
    } catch (B &)       { return 2;
    } catch (int)       { return 3;
    } catch (...)       { return 4;
    }
    return 0;
}

[[gnu::noinline]] static int rethrows()
{
    try {
        try { thrower(1);
        } catch (A &) { throw; }
    } catch (A &e)      { return (int)e.a;
    }
    return 0;
}

extern "C" [[clang::export_name("_start")]] void start()
{
    static volatile int sum;
    for (int k = 0; k < 4; k++) sum = sum + catches(k);
    sum = sum + rethrows();
}
