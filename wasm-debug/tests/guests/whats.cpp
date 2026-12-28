// whats: what a program may throw, of many types, and what() in many ways
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <memory_resource>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <variant>
#include <vector>

#define NOINLINE [[gnu::noinline]]


// Of what()

NOINLINE char const *describe(int code)
{
    switch (code) {
    case 1: return "one";
    case 2: return "two";
    }
    return "many";
}

struct Coded : std::exception {             // by a call, the last thing that it does
    int code;
    Coded(int c) : code(c) {}
    char const *what() const noexcept override { return describe(code); }
};

struct Table : std::exception {             // by a table of texts
    int code;
    Table(int c) : code(c) {}
    char const *what() const noexcept override
    {
        static char const *const t[] = {"zero", "first", "second"};
        return t[code];
    }
};

struct Wraps : std::exception {             // another's, by its virtual function
    std::shared_ptr<std::exception> in;
    Wraps(std::exception *p) : in(p) {}
    char const *what() const noexcept override { return in->what(); }
};

struct Null : std::exception {
    int code = 3;
    char const *what() const noexcept override { return nullptr; }
};

struct Counts : std::exception {            // it changes something each time
    static int asked;
    char const *what() const noexcept override
    {
        asked++;
        return asked==1 ? "asked once" : "asked more";
    }
};
int Counts::asked;

struct Printed : std::exception {           // more than can be followed
    int          n;
    mutable char text[16] = {};
    Printed(int k) : n(k) {}
    char const *what() const noexcept override
    {
        std::snprintf(text, sizeof(text), "n is %d", n);
        return text;
    }
};

struct NotStd {                             // which nobody will ask
    int z = 5;
    char const *what() const { return "not std"; }
};

struct Private : private std::runtime_error {
    Private() : std::runtime_error("private") {}
};

struct Two : std::runtime_error, std::logic_error {
    Two() : std::runtime_error("rt"), std::logic_error("lg") {}
};

struct Both : Two {
    char const *what() const noexcept override { return "both"; }
};

struct Pad {
    int pad[3] = {7, 8, 9};
    virtual ~Pad() {}
};

struct Second : Pad, std::exception {
    char const *what() const noexcept override { return "second base"; }
};

struct Bytes : std::exception {
    char const *what() const noexcept override { return "gr\xc3\xbc\xc3\x9f \xff\x01 \"q\"\n\tx"; }
};

struct Long : std::exception {
    std::string s = std::string(5000, 'L');
    char const *what() const noexcept override { return s.c_str(); }
};


// Of values

struct Refs { int &r; int *p; int const c; };
enum class Err { None, Open = 5, Close = -3 };
enum Flags { FA = 1, FB = 2, FC = 4 };

namespace {
    struct Anon { int a = 1; std::string s = "anon"; };
    enum AnonE { AE = 9 };
    template<typename T> struct AnonT { T t = {}; };
}

namespace outer {
    inline namespace v1 { struct In { int i = 3; }; }
    namespace { struct Deep { int d = 4; }; }
}

template<typename A, typename B, int N> struct Many { A a = {}; B b[N] = {}; };
struct Bits { unsigned a : 3 = 5; int b : 5 = -3; bool c : 1 = true; };
union  Un { int i; float f; };
struct Huge { char c[100000]; int last = 7; };
struct Empty {};
struct Mem { int x = 1; int f(int) const { return x; } };

struct Base { int x = 1; virtual ~Base() {} };
struct Derived : Base { int y = 2; };
struct Constant { int x = 1; virtual ~Constant() {} };  // no code makes one, so
struct Fixed : Constant { int y = 2; };                 //   only its name is known
static Fixed constant;
static int      number = 42, row[3] = {1, 2, 3};

NOINLINE void go(int k)
{
    struct Local { int q = 1; struct In { int w = 2; } in; };
    auto lambda = [k] { return k; };
    switch (k) {
    case  0: throw Coded(2);
    case  1: throw Table(1);
    case  2: throw Wraps(new std::runtime_error("inside"));
    case  3: throw Null();
    case  4: throw Counts();
    case  5: throw Printed(5);
    case  6: throw NotStd();
    case  7: throw Private();
    case  8: throw Two();
    case  9: throw Both();
    case 10: throw Second();
    case 11: throw Bytes();
    case 12: throw Long();
    case 13: throw Refs{number, &number, 3};
    case 14: throw Err::Open;
    case 15: throw (Err)77;
    case 16: throw (Flags)(FA|FC);
    case 17: throw Anon{};
    case 18: throw AE;
    case 19: throw AnonT<int>{};
    case 20: throw outer::In{};
    case 21: throw outer::Deep{};
    case 22: throw Many<std::vector<std::string>, std::pair<int, Empty>, 3>{};
    case 23: throw Bits{};
    case 24: throw Un{3};
    case 25: throw *std::make_unique<Huge>();
    case 26: throw Empty{};
    case 27: throw Local{};
    case 28: throw Local::In{};
    case 29: throw lambda;
    case 30: throw std::vector<int>{1, 2, 3};
    case 31: throw std::optional<int>(5);
    case 32: throw std::variant<int, std::string>("var");
    case 33: throw std::make_tuple(1, 2.5, std::string("tup"));
    case 34: throw std::error_code(2, std::generic_category());
    case 35: throw std::make_exception_ptr(5);
    case 36: throw (long long)-1;
    case 37: throw (unsigned long long)-1;
    case 38: throw -0.0f;
    case 39: throw __builtin_nan("");
    case 40: throw (__int128)-5;
    case 41: throw 1.5L;
    case 42: throw L'x';
    case 43: throw u"utf16";
    case 44: throw (void *)&number;
    case 45: throw &go;
    case 46: throw std::string_view("a view");
    case 47: throw std::string();
    case 48: throw std::make_unique<std::string>("up");
    case 49: throw (signed char)-3;
    case 50: throw (short)-300;
    case 51: throw std::bad_exception();
    case 52: throw std::exception();
    case 53: throw std::errc::permission_denied;
    case 54: throw std::string("with \0 nul", 10);
    case 55: throw &row;
    case 56: throw std::pmr::string("in a pool");
    case 57: throw &Mem::f;
    case 58: throw &Mem::x;
    case 59: throw (Base *)new Derived;
    case 60: throw (Constant *)&constant;
    case 61: throw (Constant *)0;
    }
}

int main(int argc, char **argv)
{
    int k = argc>1 ? std::atoi(argv[1]) : 0;
    if (k) {
        // A pointer to an object whose class's name begins at the very end of
        // memory, by a table that the program damaged
        static uintptr_t fake[8];
        uintptr_t end = __builtin_wasm_memory_size(0) * 65536;
        std::memcpy((void *)(end-4), "N123", 4);
        fake[1] = (uintptr_t)&fake[4];
        fake[5] = end - 4;
        Base *b = new Derived;
        uintptr_t to = (uintptr_t)&fake[2];
        std::memcpy((void *)b, &to, sizeof(to));
        try {
            throw b;
        } catch (Base *b) {
            std::printf("%d\n", b->x);
        }
        return 0;
    }
    for (; k < 62; k++) {
        try {
            go(k);
        } catch (std::exception &e) {
            char const *what = e.what();
            std::printf("%d %.60s\n", k, what ? what : "(null)");
        } catch (NotStd &e) {
            std::printf("%d %s\n", k, e.what());
        } catch (std::string &e) {
            std::printf("%d %s\n", k, e.data());
        } catch (int (Mem::*)(int)) {
            std::printf("%d not const\n", k);
        } catch (int (Mem::*)(int) const) {
            std::printf("%d const\n", k);
        } catch (...) {
            std::printf("%d ...\n", k);
        }
    }
}
