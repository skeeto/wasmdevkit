// catches: throws of many types past all kinds of handlers, each where telling
// who will take it could go wrong. Its argument picks some of them.
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <typeinfo>
#include <variant>
#include <vector>

#define NOINLINE [[gnu::noinline]]

struct D {
    int x;
    NOINLINE ~D() { std::printf("~D %d\n", x); }
};

struct A                { int a = 1; };
struct B                { int b = 2; virtual ~B() {} };
struct C : A, B         { int c = 3; };
struct V : virtual B    { int v = 4; };
struct W : virtual B    { int w = 5; };
struct X : V, W         { int x = 6; };
struct P : private B    { int p = 7; };
struct L : B            { int l = 8; };
struct R : B            { int r = 9; };
struct LR : L, R        { int lr = 10; };       // B is ambiguous
struct Big : C          { char pad[100] = {}; };

namespace { struct Hidden { int h = 11; }; }
enum Color { RED = 3 };
enum class Shape { ROUND = 4 };
template<typename T, int N> struct Tmpl { T t[N] = {}; };

NOINLINE void thrower(int k)
{
    static A a;
    static C c;
    static int i = 5;
    struct Local { int z = 12; };
    switch (k) {
    case 0:  throw 1;
    case 1:  throw A{};
    case 2:  throw C{};
    case 3:  throw X{};
    case 4:  throw P{};
    case 5:  throw LR{};
    case 6:  throw Big{};
    case 7:  throw Hidden{};
    case 8:  throw RED;
    case 9:  throw Shape::ROUND;
    case 10: throw Tmpl<char, 3>{};
    case 11: throw Local{};
    case 12: throw "text";
    case 13: throw &a;
    case 14: throw &c;
    case 15: throw (C const *)&c;
    case 16: throw nullptr;
    case 17: throw &i;
    case 18: throw (int const *)&i;
    case 19: throw &thrower;
    case 20: throw &C::c;
    case 21: throw std::string("s");
    case 22: throw (C *)0;
    case 23: throw 2.5;
    case 24: throw 'c';
    case 25: throw std::unique_ptr<int>(new int(3));
    }
}

NOINLINE void deep(int k, int n)
{
    D d{n};
    if (n) deep(k, n-1);
    else   thrower(k);
}

// One try with a clause for each, in an order that matters.
NOINLINE int many(int k)
{
    try {
        deep(k, 2);
    } catch (P &)              { return 1;
    } catch (B &)              { return 2;
    } catch (A &)              { return 3;
    } catch (Hidden &)         { return 4;
    } catch (Color)            { return 5;
    } catch (Shape)            { return 6;
    } catch (Tmpl<char, 3> &)  { return 7;
    } catch (char const *)     { return 8;
    } catch (B *)              { return 9;
    } catch (B const *)        { return 10;
    } catch (A *)              { return 11;
    } catch (int *)            { return 12;
    } catch (int const *)      { return 13;
    } catch (void (*)(int))    { return 14;
    } catch (int C::*)         { return 15;
    } catch (std::string &)    { return 16;
    } catch (double)           { return 17;
    } catch (...)              { return 18;
    }
    return 0;
}

NOINLINE int voids(int k)
{
    try {
        try {
            thrower(k);
        } catch (void *)       { return 1;
        } catch (void const *) { return 2;
        }
    } catch (...)              { return 3;
    }
    return 0;
}

NOINLINE int nulls(int k)
{
    try {
        thrower(k);
    } catch (int C::*)         { return 1;
    } catch (std::nullptr_t)   { return 2;
    } catch (...)              { return 3;
    }
    return 0;
}

NOINLINE int samefunction()
{
    D d{1};
    try {
        throw 7;
    } catch (int e) {
        return e;
    }
}

struct Copied {
    int x = 0;
    Copied() {}
    NOINLINE Copied(Copied const &c) : x{c.x+1} { std::puts("copy"); }
    ~Copied() {}
};

NOINLINE int byvalue()
{
    try {
        throw Copied{};
    } catch (Copied c) {
        return c.x;
    }
}

NOINLINE void lippincott()
{
    try {
        throw;
    } catch (A &) {
        std::puts("lippincott A");
        throw 3;                            // another in its place
    } catch (std::exception &e) {
        std::printf("lippincott %s\n", e.what());
        throw;
    }
}

NOINLINE int rethrown(int k)
{
    try {
        try {
            if (k) throw std::range_error("range");
            throw A{};
        } catch (...) {
            D d{5};
            lippincott();
        }
    } catch (int e) {
        return e;
    } catch (std::runtime_error &) {
        return 50;
    }
    return 0;
}

struct Inner {                              // throws and catches as it dies
    NOINLINE ~Inner()
    {
        try {
            throw 9;
        } catch (int e) {
            std::printf("inner %d\n", e);
        }
    }
};

NOINLINE int innerthrow()
{
    try {
        Inner i;
        D d{6};
        throw A{};
    } catch (A &) {
        return 1;
    }
}

struct Array {
    D d[3] = {{100}, {101}, {102}};
};

NOINLINE int arrays(int k)
{
    try {
        std::vector<std::string> v = {"a string too long to be short", "b"};
        Array a[2];
        std::unique_ptr<D> u(new D{103});
        thrower(k);
        return (int)v.size();
    } catch (A &) {
        return 1;
    } catch (int) {
        return 2;
    }
}

struct Member {
    int x;
    Member(int x, bool bad) : x{x} { if (bad) throw A{}; }
    NOINLINE ~Member() { std::printf("~Member %d\n", x); }
};

struct Whole : Member {
    Member m1;
    Member m2;
    Whole(int k) try : Member{1, k==1}, m1{2, k==2}, m2{3, k==3} {
        if (k == 4) throw A{};
    } catch (A &) {
        std::puts("function try");          // and rethrows
    }
};

NOINLINE int whole(int k)
{
    try {
        Whole w(k);
        return 0;
    } catch (A &) {
        return k;
    }
}

NOINLINE int loop()
{
    int n = 0;
    for (int i = 0; i < 4; i++) {
        D d{200+i};
        try {
            if (i & 1) throw i;
            thrower(1);
        } catch (int e) {
            n += e;
            continue;
        } catch (A &) {
            if (i == 2) break;
        }
        n += 100;
    }
    return n;
}

NOINLINE int recurse(int n)                 // the same function twice
{
    D d{300+n};
    try {
        if (n) return recurse(n-1);
        throw C{};
    } catch (B &) {
        if (n == 0) throw;
        if (n == 1) throw 4;
        return 1;
    } catch (int e) {
        return e + n;
    }
}

NOINLINE int pointers()
{
    std::exception_ptr p;
    try {
        thrower(6);
    } catch (...) {
        p = std::current_exception();
    }
    try {
        D d{7};
        std::rethrow_exception(p);
    } catch (B &b) {
        return b.b;
    }
}

NOINLINE int nestedexceptions()
{
    try {
        try {
            throw std::logic_error("inside");
        } catch (...) {
            std::throw_with_nested(std::runtime_error("outside"));
        }
    } catch (std::exception &e) {
        std::printf("%s\n", e.what());
        try {
            std::rethrow_if_nested(e);
        } catch (std::logic_error &e) {
            std::printf("%s\n", e.what());
            return 1;
        }
    }
    return 0;
}

struct MyError : std::exception {
    std::string text = "my own text, of some length";
    char const *what() const noexcept override { return text.c_str(); }
};

struct Late : virtual std::runtime_error {
    Late() : std::runtime_error("virtually") {}
};

NOINLINE void standard(int k)
{
    std::vector<int> v(3);
    std::map<std::string, int> m;
    std::function<int()> f;
    std::optional<int> o;
    std::variant<int, std::string> var = 1;
    B *b = k<0 ? (B *)new C : new B;
    switch (k) {
    case 0:  std::printf("%d\n", v.at((unsigned)k+7));               break;
    case 1:  std::printf("%d\n", m.at("absent"));                    break;
    case 2:  std::printf("%d\n", f());                               break;
    case 3:  std::printf("%d\n", o.value());                         break;
    case 4:  std::printf("%s\n", std::get<std::string>(var).data()); break;
    case 5:  std::printf("%d\n", std::stoi("zebra"));                break;
    case 6:  std::printf("%d\n", dynamic_cast<C &>(*b).c);           break;
    case 7:  throw std::system_error(std::make_error_code(std::errc::io_error), "sys");
    case 8:  (void)std::filesystem::file_size("/absent/file");       break;
    case 9:  { char *volatile p = new char[(std::size_t)-1 >> (k-8)]; delete[] p; } break;
    case 10: throw MyError{};
    case 11: throw Late{};
    case 12: throw std::string(5, 'x').substr(9);
    case 13: v.resize((std::size_t)-1);                              break;
    }
}

NOINLINE int all(int k)
{
    try {
        standard(k);
    } catch (std::exception &e) {
        std::printf("%d %s: %s\n", k, typeid(e).name(), e.what());
        return 1;
    }
    return 0;
}

NOINLINE void quiet(int k) noexcept
{
    D d{8};
    deep(k, 1);
}

struct Loud {
    NOINLINE ~Loud() noexcept(false) { throw 5; }
};

NOINLINE void loud(int k)
{
    Loud l;
    if (k) throw A{};
}

NOINLINE int guarded(int k)                 // a local static's guard
{
    static int x = (thrower(k), 5);
    return x;
}

struct Bomb {
    Bomb() {}
    Bomb(Bomb const &) { throw 1; }
};

NOINLINE void copybomb()
{
    static Bomb b;
    try {
        thrower(1);
        throw &b;
    } catch (Bomb) {
        std::puts("Bomb");
    } catch (A &) {
        std::puts("A");
    }
    Bomb *p = &b;
    throw *p;                               // the copy throws instead
}

struct Slow : std::exception {              // whose what() isn't worth the wait
    int n;
    Slow(int i) : n(i) {}
    char const *what() const noexcept override
    {
        static char s[2];
        unsigned h = (unsigned)n;
        for (int i = 0; i < 100000; i++) h = h*31 + (unsigned)i;
        s[0] = (char)('a' + h%26);
        return s;
    }
};

NOINLINE int slowly()
{
    int r = 0;
    for (int i = 0; i < 3; i++) {
        try { throw Slow(i); } catch (std::exception &e) { r += e.what()[0]; }
    }
    return r;
}

// Bases that there are two of, but the runtime takes one by the way it looks
#pragma clang diagnostic ignored "-Winaccessible-base"
struct Kept { int b = 1; virtual ~Kept() {} };
struct KeptV : virtual Kept { int v = 2; };
struct KeptA : Kept { int a = 3; };
struct KeptT : virtual KeptV, KeptA { int t = 4; };
struct Open0 { int m = 0; };
struct Open1 : Open0 {};
struct Open2 : virtual private Open1, virtual Open0 {};
struct Open3 : private Open2, virtual Open1 {};

NOINLINE int twobases(int k)
{
    try {
        if (k) throw Open3{};
        throw (KeptT *)0;
    } catch (Kept *) {
        return 1;
    } catch (Open0 &) {
        return 2;
    } catch (...) {
        return 3;
    }
}

NOINLINE int alone()  // its only clause takes all, and isn't where the block ends
{
    try
    {
        throw A{};
    }
    // } catch (int) {
    catch (...)
    {
        return 1;
    }
}

int main(int argc, char **argv)
{
    int what = argc>1 ? std::atoi(argv[1]) : 0;
    switch (what) {
    case 0:
        for (int k = 0; k < 26; k++) std::printf("many %d: %d\n", k, many(k));
        for (int k = 12; k < 23; k++) std::printf("voids %d: %d\n", k, voids(k));
        std::printf("nulls %d %d\n", nulls(16), nulls(20));
        std::printf("samefunction %d\n", samefunction());
        std::printf("byvalue %d\n", byvalue());
        std::printf("rethrown %d %d\n", rethrown(0), rethrown(1));
        std::printf("innerthrow %d\n", innerthrow());
        std::printf("arrays %d %d %d\n", arrays(1), arrays(0), arrays(99));
        for (int k = 0; k < 5; k++) std::printf("whole %d: %d\n", k, whole(k));
        std::printf("loop %d\n", loop());
        std::printf("recurse %d\n", recurse(3));
        std::printf("pointers %d\n", pointers());
        std::printf("nested %d\n", nestedexceptions());
        for (int k = 0; k < 14; k++) std::printf("std %d: %d\n", k, all(k));
        try { loud(0); } catch (int e) { std::printf("loud %d\n", e); }
        try { guarded(1); } catch (A &) { std::puts("guarded"); }
        try { copybomb(); } catch (int) { std::puts("copybomb"); }
        std::printf("twobases %d %d\n", twobases(0), twobases(1));
        std::printf("alone %d\n", alone());
        break;
    case 1: quiet(1);        break;
    case 2: loud(1);         break;
    case 3: many(26); deep(4, 2); break;    // uncaught, through destructors
    case 4: std::terminate();
    case 5: throw;                          // nothing to rethrow
    case 6: arrays(3);       break;         // caught by none of its clauses
    case 7: standard(0);     break;
    case 8: std::printf("slowly %d\n", slowly()); break;
    }
}
