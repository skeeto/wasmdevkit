// names: which of the things of a name is meant (checked.h)
//
// Each name here is that of several things, and what is meant is often
// neither the nearest in the debug info nor the first of it.
#include "checked.h"

enum State { IDLE = 100, RUNNING };
enum       { MAX = 1000, KIND = 1001 };
struct Rec  { char c[40]; };
struct In   { char c[17]; };
struct Pair { char c[21]; };
struct T    { char c[7]; };
typedef long long Word;
typedef double    Val;
int size = 2000, count = 2001, shadow = 2002, depth = 2003, N = 2004;
static int hid = 2005;

struct Other {  // none of its is ever meant without its name
    enum { MAX = 77, COMMON, ONLY };
    enum Sub { ONE = 501 };
    struct Rec { char c[9]; };
    typedef char Word;
};


// Classes, and what they have from their bases

struct Base {
    enum State { IDLE = 1, RUNNING };
    enum { MAX = 10, COMMON = 12 };
    enum class Mode { On = 5 };
    struct Rec  { short s; };
    struct Item { int x, y; };
    typedef short Word;
    static constexpr int LIM = 55;
    static int made;
    int   size  = 56, x = 57, y = 58, both = 59;
    State state = RUNNING;
    Mode  mode  = Mode::On;
    Rec   rec   = {7};
    Item  item  = {8, 9};
    Word  word  = 3;
};
int Base::made = 54;

struct Mid : Base {
    enum { MAX = 20 };
    static int x;               // these three hide the base's members
    static constexpr int y = 158;
    enum { both = 159 };
};
int Mid::x = 157;

struct Derived : Mid {
    int k = 1;
    int method(int n)
    {
        int here = 0x10005;
        C(IDLE) C(RUNNING) C(state == RUNNING) C(sizeof(Rec)) C(((Rec *)&here)->s) C(MAX) C(COMMON)
        C(sizeof(Word)) C((Word)70000) C(sizeof(Item)) C(mode == Mode::On) C(LIM) C(made) C(size) C(x)
        C(y) C(both) C(count) C(k) C((State)2 == RUNNING)
        C(Mid::MAX) C(Base::MAX) C(Derived::MAX) C(Mid::COMMON) C(sizeof(Mid::Rec)) C(Base::x)
        C(Base::y) C(Base::both) C(this->x) C(this->y) C(this->Base::x) C(this->Mid::size)
        C(Derived::LIM) C(Derived::x) C(sizeof(Derived::Word)) C(Derived::Mode::On == mode)
        C(::MAX) C(sizeof(::Rec)) C(::IDLE) C(sizeof(::Word)) C(::size) C(Other::MAX) C(Other::ONLY)
        C(sizeof(Other::Rec)) C(sizeof(struct Rec)) P(this) P(&x) P(&this->Base::x)
        stop(1);
        return n + here + rec.s + k;
    }
    static int none(int n)      // it has no this
    {
        C(MAX) C(x) C(y) C(made) C(LIM) C(n) C(sizeof(Rec)) C(sizeof(size)) C(sizeof(Derived::item)) C(::size)
        stop(2);
        return n;
    }
};

// What a class has hides what its bases have, however near these are to the
// one that is asked by another way.
struct Root {
    enum { NAME = 3 };
    struct T { char c[4]; };
    static int st;
    int e = 1, f = 2, st2 = 11;
    T   rt = {};
};
int Root::st = 12;
struct Arm : virtual Root {
    enum { NAME = 5 };
    struct T { char c[6]; };
    static inline int e = 4, st = 13;
    int st2 = 14;
    T   at = {};
};
struct Far : Arm { int g = 15; };
struct Both : Far, virtual Root {
    int h = 16;
    int method(int n)
    {
        C(e) C(f) C(st) C(st2) C(g) C(NAME) C(sizeof(T)) C(this->e) C(this->st2) C(this->Root::e)
        C(Root::NAME) C(Root::st) C(sizeof(Root::T)) C(Root::st2) C(Arm::st2) C(Both::e) C(Both::NAME)
        C(sizeof(Both::T)) C(sizeof(::T)) P(&st) P(&st2) P(&this->Root::e) P(&e)
        stop(3);
        return n + e + st + st2;
    }
};

struct Top    { int t = 1; };
struct Left   : Top { int l = 2; };
struct Right  : Top { int r = 3; };
struct First  { int first = 99; };
struct Twice  : First, Left, Right { int d = 4; };  // it has two Tops
struct Shut   : private First { int p = 10; };
struct Holder {
    static int arr[4];
    static constexpr int carr[3] = {7, 8, 9};
    static inline double half = 2.5;
    static const int decl = 77;
    static Top top;
    static Holder *self;
    int plain = 3;
};
int     Holder::arr[4] = {1, 2, 3, 4};
Top     Holder::top;
Holder *Holder::self;
static Holder unused;           // the linker leaves it out, but not its arr

static union { int si; float sf; };

struct Var {                    // what has no name is as if it weren't there
    int kind;
    union {
        int i;
        struct { short lo, hi; };
        struct { char c[3]; union { char d; unsigned char ud; }; } nested;
    };
    struct { int tail; } named;
    int  &ref;
    int (&aref)[4];
    int   arr[2][3];
};

__attribute((noinline)) static int members(int n)
{
    Derived d;
    Mid    *mid = &d;
    Both    both;
    Arm::st = 113;              // no longer what it began with
    Twice   two;
    two.Left::t  = 21;
    two.Right::t = 22;
    Left   *left  = &two;
    Right  *right = &two;
    Shut    shut;
    Holder  h;
    Top     tops[3];
    tops[1].t = 17;
    int     four[4] = {1, 2, 3, 4}, target = 5;
    Var     var = {1, {0x00030002}, {44}, target, four, {{1, 2, 3}, {4, 5, 6}}}, *pv = &var;
    si = 0x3f800000;
    C(d.x) C(d.y) C(d.both) C(d.size) C(d.Base::x) C(d.Base::y) C(d.Base::both) C(d.LIM) C(d.MAX) C(d.COMMON)
    C(d.Mid::MAX) C(d.Base::MAX) C(mid->x) C(mid->Base::x) C(((Base *)mid)->x) C(((Base &)d).x) C(d.made)
    C(both.e) C(both.f) C(both.st) C(both.st2) C(both.Root::e) C(both.Root::st) C(both.Arm::st2) C(both.NAME)
    C(((Root *)&both)->e) C(((Far *)&both)->e) C(both.h) C(((Root &)both).st2)
    C(two.Left::t) C(two.Right::t) C(two.first) C(two.l) C(two.r) C(left->t) C(right->t) C(((Left &)two).t)
    C(((First *)&shut)->first) C(shut.p) C(tops[1].t) C((tops + 1)->t) C((&tops[1])->t)
    C(h.arr[2]) C(Holder::arr[3]) C(Holder::carr[1]) C(h.carr[2]) C(Holder::half) C(Holder::decl)
    C(Holder::top.t) C(h.top.t) C(h.plain) C(sizeof(Holder::arr)) C(sizeof(Holder::carr)) C(sizeof(Holder))
    C(unused.arr[1]) C(unused.carr[0]) C(unused.decl) P(&Holder::arr[1]) P(Holder::self) P(unused.arr)
    C(var.i) C(var.lo) C(var.hi) C(pv->hi) C(var.nested.c[0]) C(var.nested.d) C(var.nested.ud) C(var.named.tail)
    C(var.ref) C(var.aref[2]) C(pv->aref[3]) C(sizeof(var.aref)) C(sizeof(var.ref)) C(var.arr[1][2])
    C(sizeof(var.arr[1])) P(&var.hi) P(&var.ref) P(&pv->arr[1]) P(&var.aref[1]) P(var.aref) P(&var.nested.ud)
    C(si) C(sf)
    stop(4);
    return n + d.method(n) + Derived::none(n) + both.method(n) + left->l + right->r + pv->kind + h.plain;
}


// Templates

template<typename T>
struct Basis {
    enum { KIND = 31 };
    struct In { T a; };
    typedef T Val;
    T v = 7;
};
struct Made : Basis<int> {
    int method(int n)
    {
        In in = {5};
        C(KIND) C(sizeof(In)) C(sizeof(Val)) C((Val)3.9) C(v) C(in.a) C(((In *)&v)->a) C(sizeof(::In))
        C(::KIND) C(sizeof(Basis<int>::In)) C(Basis<int>::KIND)
        stop(5);
        return n + in.a + v;
    }
};

template<typename T, int N>
struct Ring {
    static int made;
    T   items[N];
    int head = 0;
    typedef T Item;
    int push(Item x)
    {
        items[head++ % N] = x;
        C(N) C(sizeof(T)) C(made) C(head) C(sizeof(Item)) C(sizeof(items)/sizeof(T)) C(sizeof(Ring))
        C(((T *)items)[0]) C(head % N) C((T)3.7) C(::N) C(sizeof(::T))
        stop(6);
        return N + made;
    }
};
template<typename T, int N> int Ring<T, N>::made = 100*N;

template<typename T, int N = 16>
__attribute((noinline)) static int in(T const *v, int n)
{
    struct Loc { T a; char b; } loc = {v[0], 1};
    typedef T Mine;
    for (int i = 0; i < 1; i++) {
        Mine T_ = v[i];
        C(N) C(sizeof(T)) C(sizeof(Loc)) C(sizeof(Mine)) C(loc.b) C(((Loc *)&loc)->b) C(i < N) C((T)2.5)
        C(((T *)v)[1]) C(T_)
        stop(7);
        n += (int)T_;
    }
    return n + loc.b;
}


// Namespaces

namespace outer {
    int val = 1;
    enum { E1 = 21 };
    struct T { int o; };
    namespace in {
        int val2 = 2;
        struct T { int i[3]; };
        enum { E1 = 22 };
        __attribute((noinline)) static int f(int n)
        {
            C(val) C(val2) C(E1) C(sizeof(T)) C(outer::E1) C(in::E1) C(outer::in::E1) C(sizeof(outer::T))
            C(sizeof(in::T)) C(::outer::val) C(sizeof(struct outer::T)) C(sizeof(::T)) C(N)
            stop(8);
            return n + val + val2;
        }
    }
    inline namespace v2 { int newer = 3; struct Newer { char c[5]; }; }
    __attribute((noinline)) static int g(int n)
    {
        T      t = {4};
        in::T  u = {{5}};
        Newer  w = {};
        C(val) C(in::val2) C(E1) C(sizeof(T)) C(in::E1) C(sizeof(in::T)) C(sizeof(outer::in::T)) C(newer)
        C(v2::newer) C(outer::newer) C(outer::v2::newer) C(sizeof(Newer)) C(((T *)&t)->o) C(((in::T *)&u)->i[0])
        stop(9);
        return n + t.o + u.i[0] + w.c[0];
    }
}
namespace other {
    int val = 5, val2 = 6, newer = 7;
    struct T { char c[8]; };
    enum { E1 = 23 };
    namespace in { int val2 = 7; struct T { char c[9]; }; }
}
namespace {
    int anon = 31;
    struct Anon { int q[5]; };
    enum { ANON = 32 };
    namespace deep { int anon2 = 33; }
}

namespace json {                // a method's, by its class's own names
    enum Kind { NUM, STR };
    struct Node  { int v; Node *next; };
    struct Value {
        Kind  kind;
        Node *node;
        int method(int n)
        {
            C(kind == NUM) C(STR) C(sizeof(Node)) C(((Node *)node)->v) C(sizeof(Value)) C(json::STR)
            stop(10);
            return n + node->v;
        }
    };
}
enum Token { STR = 40, NUM };
struct Node { char c[3]; };


// Lambdas

struct Lam {
    int m1 = 61, m2 = 62, size = 63;
    int run(int n)
    {
        int  a = 1, b = 2, arr[3] = {5, 6, 7};
        auto f1 = [=, z = a + 10, &b, *this](int k) mutable {
            C(a) C(b) C(k) C(z) C(m1) C(size) C(this->m1) C(arr[1]) C(sizeof(arr)) P(&b)
            stop(11);
            auto f2 = [&, y = z + 1]() {
                C(a) C(b) C(k) C(z) C(m1) C(y) C(arr[2]) C(&k != 0) C(sizeof(k)) C(::size) P(&z)
                stop(12);
                return y + a + b + k + z + m1 + arr[0];
            };
            m1 = 64;            // its own object's
            return f2() + a + b + k + z + m1 + size;
        };
        auto f3 = [this, &a](auto p, auto... rest) {
            C(m1) C(a) C(p) C(sizeof(p)) P(this) C(sizeof(*this)) C((*this).m1) C(this->m2) C(size) C(::size)
            stop(13);
            return m1 + a + (int)p + (0 + ... + rest);
        };
        return f1(n) + f3(2.5, 1, 2);
    }
};

__attribute((noinline)) static int lambdas(int n)
{
    static int depth = 8;       // it isn't captured, nor need be
    depth++;
    enum { WIDTH = 13, MAX = 14 };
    struct Pair { int a, b; };
    int  sum = 0;
    auto f = [&](int x) {
        sum += x + depth + WIDTH;
        C(depth) C(WIDTH) C(MAX) C(sizeof(Pair)) C(sum) C(x) C(::depth) C(::MAX) C(sizeof(::Pair)) P(&sum)
        stop(14);
        return sum;
    };
    auto g = [n](int y) {
        C(depth) C(n) C(y)
        stop(15);
        return y + n + depth;
    };
    Pair p = {f(1), g(2)};
    C(depth) C(sizeof(Pair)) C(MAX) C(p.a) C(((Pair *)&p)->b)
    stop(16);
    return p.a + p.b;
}


// Blocks, and what a function has of its own

__attribute((noinline)) static int blocks(int n)
{
    struct Tri { int a; double b; char c; } tri = {1, 2.5, 'x'};
    auto  [ba, bb, bc] = tri;
    auto &[ra, rb, rc] = tri;
    int    arr[2] = {8, 9};
    auto  [a0, a1] = arr;
    static int st = 41;
    int    shadow = 1, hid = 2;
    C(shadow) C(::shadow) C(hid) C(::hid) C(ba) C(bb) C(bc) C(ra) C(rb) C(rc) C(a0) C(a1) C(sizeof(bb))
    C(sizeof(ra)) C(st) P(&ra) P(&st) P(&rb)
    stop(17);
    {
        struct Tri { char c[31]; } mine = {};
        int shadow = 5;
        static int st = 43;
        extern int size;
        C(shadow) C(st) C(size) C(sizeof(Tri)) C(sizeof(Word)) C(MAX) C(hid) C(::shadow)
        P(&shadow) P(&st)
        stop(18);
        for (int shadow = 6; shadow < 7; shadow++) {
            static int st = 44;
            C(shadow) C(st)
            stop(19);
            n += st;
        }
        n += shadow + st + mine.c[0];
    }
    C(shadow) C(hid) C(sizeof(Tri)) C(sizeof(Word)) C(MAX)
    stop(20);
    return n + ba + (int)bb + bc + a0 + st + hid;
}

__attribute((noinline)) static int plain(int n)  // it has nothing of its own
{
    C(IDLE) C(RUNNING) C(MAX) C(KIND) C(sizeof(Rec)) C(sizeof(In)) C(sizeof(Pair)) C(sizeof(T)) C(sizeof(Word))
    C(sizeof(Val)) C(size) C(shadow) C(depth) C(hid) C(N) C(STR) C(NUM) C(sizeof(Node)) C(sizeof(struct Node))
    C(anon) C(sizeof(Anon)) C(ANON) C(deep::anon2) C(outer::val) C(outer::in::val2) C(outer::newer)
    C(outer::v2::newer) C(other::in::val2) C(sizeof(other::in::T)) C(sizeof(other::T)) C(other::E1)
    C(outer::in::E1) C(json::NUM) C(sizeof(json::Node)) C(Other::ONE) C(sizeof(Other::Word))
    C(Base::MAX) C(Mid::MAX) C(Derived::MAX) C(Mid::x) C(Mid::y) C(Mid::both) C(Base::LIM) C(Base::made)
    C(Both::e) C(Both::NAME) C(Both::st) C(sizeof(Both::T)) C(sizeof(Mid::Word)) C(Basis<int>::KIND)
    C(Ring<short, 4>::made) C(Ring<double, 8>::made) C(sizeof(Ring<short, 4>)) C(sizeof(Ring<short,4>))
    stop(21);
    return n;
}

extern "C" __attribute((export_name("run"))) int run(int n)
{
    Made             made;
    Ring<double, 8>  r8 = {};
    Ring<short, 4>   r4 = {};
    Lam              lam;
    json::Node       node  = {42, 0};
    json::Value      value = {json::NUM, &node};
    double           ds[2] = {1.5, 2.5};
    char             cs[2] = {'c', 'd'};
    int r = members(n) + made.method(n) + r8.push(2.5) + r4.push(4) + in(ds, n) + in<char, 9>(cs, n) +
            outer::in::f(n) + outer::g(n) + value.method(n) + lam.run(n) + lambdas(n) + blocks(n) + plain(n);

    // The others, so that they are there
    Other::Sub   sub = Other::ONE;
    Other::Rec   rec = {};
    Other::Word  oword = 1;
    other::T     ot  = {};
    other::in::T oit = {};
    State state = IDLE;
    Token token = NUM;
    Rec   grec  = {};
    In    gin   = {};
    Pair  pair  = {};
    T     t     = {};
    Word  word  = 5;
    Val   val   = 2;
    Anon  an    = {};
    Node  gnode = {};
    return r + sub + rec.c[0] + oword + ot.c[0] + oit.c[0] + state + token + grec.c[0] + gin.c[0] + pair.c[0] +
           t.c[0] + (int)word + (int)val + an.q[0] + gnode.c[0] + Other::MAX + MAX + KIND + ANON + other::E1 +
           other::val + other::val2 + other::newer + other::in::val2 + deep::anon2 + anon + size + count +
           shadow + depth + N + hid + outer::newer + (int)Holder::half + Base::made + Base::COMMON;
}
