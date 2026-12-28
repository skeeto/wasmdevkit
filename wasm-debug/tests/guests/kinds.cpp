// kinds: more throws, each with a handler before the right one that only one
// rule keeps from taking it, and more ways to say what() is. Its argument
// picks some of them.
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <unwind.h>

#define NOINLINE [[gnu::noinline]]

struct D                    { int x; NOINLINE ~D() { std::printf("~D %d\n", x); } };
struct A                    { int a = 1; };
struct B                    { int b = 2; virtual ~B() {} };
struct C : A                { int c = 3; };
struct P : private B        { int p = 4; };
struct Unfinished           { int u = 5; };
Unfinished **unfinished;
void throwunfinished();     // kind.cpp's, which knows no more than its name

typedef void Fn(int);
typedef void Quiet(int) noexcept;
NOINLINE void fn(int) {}

template<typename...> struct Long {};
template<typename T> using Two   = Long<T, T>;
template<typename T> using Eight = Two<Two<Two<T>>>;

NOINLINE void thrower(int k)
{
    static int        i  = 6;
    static int       *pi = &i;
    static int const *pc = &i;
    static int      **pp = &pi;
    switch (k) {
    case 0: throw P{};
    case 1: throw &pi;                              // int **
    case 2: throw &pc;                              // int const **
    case 3: throw (Fn *)fn;
    case 4: throw &C::c;
    case 5: throw Eight<Eight<char const *>>{};     // a name longer than a Brief
    case 6: throw A{};
    case 7: throw &pp;                              // int ***
    }
}

NOINLINE int privately()
{
    try { thrower(0);
    } catch (B &)                { return 1;
    } catch (...)                { return 2;
    }
    return 0;
}

NOINLINE int twice(int k)
{
    try { thrower(k);
    } catch (int const **)       { return 1;        // not int **, without a const between
    } catch (int const *const *) { return 2;
    } catch (int const ***)      { return 4;
    } catch (int const *const *const *) { return 5;
    } catch (...)                { return 3;
    }
    return 0;
}

NOINLINE int functions()
{
    try { thrower(3);
    } catch (Quiet *)            { return 1;
    } catch (Fn *)               { return 2;
    }
    return 0;
}

NOINLINE int members()
{
    try { thrower(4);
    } catch (int A::*)           { return 1;
    } catch (int C::*)           { return 2;
    }
    return 0;
}

NOINLINE int incomplete()
{
    try { throwunfinished();
    } catch (Unfinished **)      { return 1;
    } catch (...)                { return 2;
    }
    return 0;
}

NOINLINE int longname()
{
    try { thrower(5);
    } catch (...)                { return 1;
    }
    return 0;
}

struct Code : std::exception {              // a text for each number, as many have
    int code;
    Code(int c) : code(c) {}
    NOINLINE virtual char const *name() const noexcept { return "by a virtual call"; }
    char const *what() const noexcept override
    {
        switch (code) {
        case 0:  return "zero";
        case 1:  return "one";
        case 2:  return "two";
        case 3:  return name();
        case 4:  return "four";
        }
        return "another";
    }
};

struct Digits : std::exception {            // a text that has the number, made as it's asked
    unsigned long long n;
    mutable char text[40] = {};
    Digits(unsigned long long n) : n(n) {}
    char const *what() const noexcept override
    {
        char *e = text + sizeof(text) - 1;
        unsigned v = (unsigned)n;
        do *--e = (char)('0' + v%10); while (v /= 10);
        *--e = ' ';
        unsigned char low = (unsigned char)(v = (unsigned)n);
        do *--e = (char)('0' + low%10); while (low /= 10);
        *--e = ' ';
        for (unsigned long long w = n; w; w >>= 4) *--e = "0123456789abcdef"[w & 15];
        return e;
    }
};

struct Parts : std::exception {             // it looks at a part of what it wrote
    unsigned n = 0x1234;
    char const *what() const noexcept override
    {
        union { unsigned volatile w; unsigned char volatile b[4]; } u;
        u.w = n;
        return u.b[0]==0x34 ? "the low part" : "the whole";
    }
};

struct Both : B, std::runtime_error {       // the one with what() isn't at its beginning
    Both() : std::runtime_error("both") {}
};

NOINLINE int says(int k)
{
    try {
        if (k < 6)  throw Code(k<5 ? k : 9);
        if (k == 6) throw Digits(0x123456789abcull);
        if (k == 7) throw Both();
        if (k == 8) throw Parts();
        throw std::runtime_error(std::string(300, 'x'));
    } catch (std::exception &e) {
        std::printf("%d: %.60s\n", k, e.what());
    }
    return 0;
}

NOINLINE int foreign()                      // as from another language
{
    alignas(16) static _Unwind_Exception e;
    e.exception_class = 0x5445535454455354;
    try { _Unwind_RaiseException(&e);
    } catch (int)                { return 1;
    } catch (...)                { return 2;
    }
    return 0;
}

NOINLINE int deep(int n)                    // than the frames that a stop keeps
{
    int r = n ? deep(n-1) : (thrower(6), 0);
    __asm__ volatile ("" : "+r"(r));
    return r + 1;
}

[[noreturn]] NOINLINE void spark() { throw 5; }
struct Fuse { [[gnu::always_inline]] ~Fuse() { try { spark(); } catch (int) { std::puts("fuse"); } } };

NOINLINE int fused()                        // once ~Fuse is inlined, the cleanup goes on
{                                           // only by a throw to a handler of its own
    try { Fuse f; thrower(6);
    } catch (A &)                { return 1;
    }
    return 0;
}

struct Last { [[noreturn]] ~Last() { std::puts("last"); std::exit(0); } };

NOINLINE void dies()                        // in a cleanup, and so isn't caught
{
    Last l;
    thrower(6);
}

struct Armed {
    bool armed;
    [[gnu::always_inline]] ~Armed() { if (armed) { std::puts("armed"); std::exit(0); } }
};

NOINLINE void armed(int n)                  // the same, if what it holds says so
{
    Armed a = {n > 1};
    thrower(6);
}

NOINLINE void again()                       // twice, and then nothing catches it
{
    try { thrower(6);
    } catch (...) {
        D d{1};
        throw;
    }
}

static inline int inlined(int k)            // but at -O0, in who has the handler
{
    thrower(k);
    return k + 1;
}

NOINLINE int around(int k)
{
    try { return inlined(k);
    } catch (A &)                { return 7;
    }
}

NOINLINE int gone()                         // it has overwritten a clause's type_info
{
    void *volatile *ti = (void *volatile *)&typeid(B);
    __asm__ volatile ("" : "+r"(ti));
    *ti = 0;
    try { thrower(6);
    } catch (B &)                { return 1;
    } catch (A &)                { return 2;
    }
    return 0;
}

NOINLINE int many(int n)                    // different ones, more than the list has room for
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        try { throw i; } catch (int e) { r += e; }
    }
    return r;
}

NOINLINE void quiet(int k) noexcept         // by its second call it leaves what it must not
{
    std::puts("quiet");
    if (k) {
        thrower(6);
    }
    std::puts("not quiet");
}

struct Careful {
    int k;
    NOINLINE ~Careful()
    {
        std::puts("~Careful");
        thrower(k);
        std::puts("not here");
    }
};

NOINLINE int carefully(int k)
{
    Careful c{k};
    std::puts("carefully");
    return k;
}

[[gnu::always_inline]] static inline void hush(int k) noexcept
{
    std::puts("hush");
    thrower(k);
}

NOINLINE int hushed(int k)                  // it may throw itself, but not where that's inline
{
    std::puts("hushed");
    hush(k);
    return k;
}

NOINLINE void hushing(int k) noexcept       // by what is inline in it, so by the call of that
{
    std::puts("hushing");
    inlined(k);
}

int main(int argc, char **argv)
{
    switch (argc>1 ? std::strtol(argv[1], 0, 36) : 0) {
    case 0:
        std::printf("privately %d\n", privately());
        std::printf("twice %d %d %d\n", twice(1), twice(2), twice(7));
        std::printf("functions %d\n", functions());
        std::printf("members %d\n", members());
        std::printf("incomplete %d\n", incomplete());
        std::printf("longname %d\n", longname());
        for (int k = 0; k < 10; k++) says(k);
        std::printf("foreign %d\n", foreign());
        std::printf("fused %d\n", fused());
        try { deep(1100); } catch (A &) { std::puts("deep"); }
        break;
    case 1: dies();                                break;
    case 2: again();                               break;
    case 3: std::printf("gone %d\n", gone());      break;
    case 4: std::printf("many %d\n", many(600));   break;
    case 5: std::printf("around %d\n", around(6)); break;
    case 6: many(30); std::getchar(); throw 99;    // once the user has looked at the list
    case 7: armed(argc);                           break;
    case 8: for (;;) many(300);
    case 9: quiet(argc);                           break;
    case 10: return carefully(6);
    case 11: return hushed(6);
    case 12: hushing(6);                           break;
    }
}
