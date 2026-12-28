// exprs: what C++ has expressions come to (checked.h), its own too
#include "exprs.h"

extern "C" int other(int);

enum class Shape : u8    { None = 5, Round, Square };
enum class Mode  : short { None = -2, Fast = 9, Round = 77 };
enum class Big   : u64   { None, Top = 0xf000000000000000 };
enum Flags : unsigned    { F_ONE = 1, F_TOP = 0x80000000 };
typedef enum { TD = 13, TE } Tdef;
using Form = Shape;

struct A1 { int a, v; };
struct B1 { int b, v; };
struct C1 : A1, B1 {
    int c;
    static constexpr int   LIM  = 12;
    static constexpr float HALF = 0.5f;
    static int made;
    enum { INNER = 9 };
};
int C1::made = 3;
struct D1 : C1 { int d; };

struct Named { int tag = 1;  virtual int id() { return tag; } };
struct Loud  { int loud = 2; virtual int id() { return loud; } };
struct Quiet : virtual A1 { int q = 6; virtual int id() { return q; } };

namespace app {
    enum Color { RED = 100, PINK };
    constexpr int LIMIT = 42;
    int count = 5;
    struct Thing { int one, two; };
    struct Dog : Named, Loud { int legs = 4; };
    struct Circle : Named { int name = 7, r = 8; };
    inline namespace v2 { int inner = 77; enum { DEEP = 78 }; }
}
struct Circle : Named { double r = 2.5; int hue = 9; };
struct S { int s[14]; };

template<typename T, int N>
struct Arr { T data[N]; };

int len = 1000;

namespace ns {
    struct S {
        int len = 3;
        int data[3] = {1, 2, 3};
        static constexpr int LIM = 21;
        static int made;

        static int shared(int n)
        {
            C(LIM) C(made) C(S::LIM) C(::len + n)
            stop(4);
            return n;
        }

        int method(int arg)
        {
            int data = 8;
            C(len) C(this->len) C(data) C(this->data[1]) C(::len) C(LIM) C(made) C(arg + len)
            C(sizeof(S)) C(sizeof(::S)) C((*this).len) C(S::LIM) C(ns::S::LIM) C(sizeof(*this))
            P(this) P(&this->data[2])
            stop(2);
            int  copy = 55, ref = 66;
            auto fn = [this, copy, &ref](int k) {
                C(len) C(copy) C(ref) C(k) C(ref + len) C(this->len) C(LIM) P(&ref) P(&len)
                stop(3);
                return len + copy + ref + k;
            };
            return fn(4) + data + arg + shared(6);
        }
    };
    int S::made = 17;
}

__attribute((noinline)) static int own(int n)
{
    int     i = 7, neg = -5, arr[6] = {10, 20, 30, 40, 50, 60}, *p = arr + 1;
    unsigned u = 3;
    float   f = 0.1f;
    double  dneg = -2.75;
    Shape   shape = Shape::Round;
    Form    form  = Form::Square;
    Mode    mode = Mode::None;
    Big     big  = Big::Top;
    Flags   flags = (Flags)(F_ONE | F_TOP);
    Tdef    tdef  = TE;
    Color   color = BLUE;
    app::Color hue = app::RED;
    C1      c1 = {{1, 2}, {3, 4}, 5};
    D1      d1 = {{{11, 12}, {13, 14}, 15}, 16};
    B1     *pb = &c1, *pd = &d1, *nb = 0;
    C1     *nc = 0;
    app::Dog dog;
    Loud   *loud = &dog;
    Circle  circle;
    app::Circle round;
    Named  *n1 = &circle, *n2 = &round;
    Quiet   quiet;
    quiet.a = 61;
    quiet.v = 62;
    Quiet  *pq = &quiet;
    A1     *pa = pq;
    int    &ri = i, (&ra)[6] = arr;
    int   *&rp = p;
    app::Thing th = {3, 4}, &rt = th;
    Arr<int, 3> three = {{7, 8, 9}};
    int app::Thing::*mp = &app::Thing::two, app::Thing::*first = &app::Thing::one;
    int app::Thing::*none = 0;
    int (Named::*mf)() = &Named::id, (Named::*nomf)() = 0;

    // Enumerations
    C((int)Shape::Round) C((int)Mode::Round) C((int)Mode::None) C((int)Shape::None) C(mode == Mode::None)
    C(mode != Mode::Fast) C(shape == Shape::Round) C(shape == Shape::Square) C((u64)Big::Top >> 60)
    C(big == Big::Top) C(big > Big::None) C((int)mode + 1) C(flags & F_TOP) C(F_TOP > 0) C(flags - 2)
    C(color - 8) C(color == BLUE) C(app::RED) C(app::Color::RED) C(RED) C(Color::GREEN) C(::RED)
    C(hue == app::RED) C(hue - app::PINK) C(C1::INNER) C(app::DEEP) C((int)Mode::Fast - 10) C(MINUS < 0)
    C(Tdef::TD) C(TE) C(tdef == Tdef::TE) C((int)Form::Square) C(shape == Form::Round) C(form == Form::Square)

    // Classes: their bases, and what is theirs alone
    C(((B1 *)&c1)->v) C(((A1 *)&c1)->v) C(((C1 *)pb)->c) C(((C1 *)pb)->a) C(((D1 *)pd)->d) C(((D1 *)pd)->a)
    C(((B1 *)&d1)->b) C(static_cast<C1 *>(pb)->c) C(reinterpret_cast<C1 *>(pb)->a) C(static_cast<D1 *>(pd)->d)
    C(pb == &c1) C(pb != &c1) C(&c1 == pb) C(pd == &d1) C((B1 *)nc == 0) C((C1 *)nb == 0) C(((B1 *)&c1)->b)
    C(((app::Dog *)loud)->legs) C(((app::Dog *)loud)->tag) C(((Loud *)&dog)->loud) C(loud == &dog)
    C(((Circle *)n1)->hue) C(((app::Circle *)n2)->r) C(((A1 *)pq)->a) C(pa == pq) C(((A1 *)&quiet)->v)
    P((B1 *)&c1) P((C1 *)pb) P((D1 *)pd) P((B1 *)nc) P(reinterpret_cast<C1 *>(pb)) P((A1 *)pq) P((void *)pb)
    C(c1.a) C(c1.A1::v) C(c1.c) C(C1::LIM) C(c1.LIM) C(d1.LIM) C(C1::made) C(c1.made) C(C1::HALF*2)
    C(app::LIMIT) C(app::count) C(app::inner) C(app::v2::inner) C(::len) C(len)

    // References
    C(ri) C(ri + 1) C(sizeof(ri)) C(sizeof(ra)) C(ra[2]) C(*rp) C(rp[1]) C(rt.two) C(sizeof(rt)) C(&ri == &i)
    P(&ri) P(ra) P(rp) P(&rt) P(&ra[1])

    // C++'s own ways
    C(int(dneg)) C(unsigned(-1)) C(u8(300)) C(float(1)/3) C(double(f)) C(int(u) - 5) C(static_cast<int>(3.7))
    C(static_cast<unsigned>(neg)) C(*const_cast<int const *>(p)) C(true + 1) C(false) C(!nullptr) C(p == nullptr)
    C(nc == nullptr) C(sizeof(app::Thing)) C(sizeof(three)) C(sizeof(Arr<int,3>)) C(sizeof(Arr<int, 3>)) C(sizeof('a'))
    C(three.data[1]) C(mp != nullptr) C(first != nullptr) C(none == nullptr) C(mp ? 1 : 2) C(first ? 1 : 2)
    C(none ? 1 : 2) C(!none) C(!first) C(mf ? 1 : 2) C(nomf ? 1 : 2) C(i > 3 ? 'a' : 'b') C(sizeof(i > 3 ? 'a' : 'b'))
    C((i > 3) + 1) C(sizeof(i > 3)) C(sizeof(c1)) C(sizeof(dog)) C(i > 3 ? u : neg)

    stop(5);
    return n + *p + ri + ra[0] + *rp + (int)shape + (int)mode + (big > Big::None) + flags + color + hue +
           c1.c + d1.d + pb->v + pd->v + (nb == nc) + loud->id() + n1->id() + n2->id() + pq->id() + pa->a +
           rt.one + three.data[0] + th.*mp + th.*first + (none != 0) + (dog.*mf)() + (nomf != 0) + (int)u + tdef + (int)form +
           neg + (int)f + (int)dneg;
}

// Bases that are shared, far up, there twice, or empty: a pointer to one is
// elsewhere than the object, also where it's compared.
struct Peak   { int t = 1; };
struct Pad    { int pad = 99; };
struct East   : virtual Peak { int a = 2; };
struct West   : virtual Peak { int b = 3; };
struct Hill   : Pad, East, West { int d = 5; virtual int id() { return d; } };
struct Range  : Pad, Hill { int e = 6; };            // it has two Pads
struct Flat   : Pad, Peak { int nv = 7; };
struct Mixed  : Pad, East, Flat { int m = 8; };      // two Peaks, one of them virtual
struct Empty  {};
struct E1     : virtual Empty { int x = 1; };
struct E2     : virtual Empty { int y = 2; };
struct Hollow : Pad, E1, E2 { int z = 3; };
struct Ios    { int state = 11; virtual int id() { return state; } };
struct In     : virtual Ios { int in = 12; };
struct Out    : virtual Ios { int out = 13; };
struct InOut  : In, Out { int io = 14; };
struct Stream : InOut { int s = 15; };

__attribute((noinline)) static int shared(int n)
{
    Hill    h, *ph = &h;
    Peak   *top = ph;
    East   *pe = ph;
    West   *pw = ph;
    Pad    *pp = ph;
    Range   r, *pr = &r;
    Peak   *rt = pr;
    Hill   *rh = pr;
    Mixed   m, *pm = &m;
    Flat   *mf = pm;
    East   *me = pm;
    Peak   *mt1 = mf, *mt2 = me;
    Hollow  b, *pb = &b;
    Empty  *pn = pb;
    Stream  ss, *ps = &ss;
    Ios    *ios = ps;
    Out    *out = ps;
    In     *in = ps;
    Peak   *null = 0;
    Hill   *none = 0;
    P((Peak *)ph) C(((Peak *)ph)->t) C(top == ph) C(ph == top) C(top == &h) C(top == pe) C(top == pw)
    C(((Peak *)pe)->t) C(((East *)ph)->a) C(((West *)ph)->b) C(((Pad *)ph)->pad) C(((Hill *)pp)->d)
    C(((Peak &)h).t) C(((West &)*ph).b) P((Peak *)pr) C(((Peak *)pr)->t) C(rt == pr) C(rt == rh) C(rh == pr)
    C(((Range *)rh)->e) P(static_cast<Peak *>(pr)) C(((East *)pm)->a) C(((Flat *)pm)->nv) C(mf == pm) C(me == pm)
    C(((Mixed *)mf)->m) C(mt1 == mf) C(mt2 == me) P((Empty *)pb) C(pn == pb) P((Empty *)(E1 *)pb)
    C(((Ios *)ps)->state) C(ios == ps) C(&ss == ios) C(((Ios &)ss).state) C(ios == out) C(ios == in)
    C((Ios *)ps == ios) C(ios != ps) C((Peak *)none == 0) C(null == none) C(ps->state) C(ss.state) C(h.t) C(r.t)
    C(r.d) C((void *)ph == (void *)top) C(sizeof(Empty)) C(sizeof(m)) P(&h.t) P(&ss.state)
    stop(6);
    return n + (rt == top) + (mt1 == mt2) + (pn == 0) + (in == 0) + (null == none);
}

// Types as they may be written, and what templates are of
struct Knot { int val; Knot *next; };
typedef Knot *KnotP;
enum class Tone : char { Low, High = 'h' };
namespace kit {
    template<typename T>             struct Box { T v; };
    template<typename T, typename U> struct Two { T a; U b; };
}
template<unsigned N>   struct Num  { int v; };
template<auto N>       struct Any  { int v; };
template<Tone M>       struct Of   { int v; };
template<char C, bool B, long long L> struct Vals { int v; };
template<typename...T> struct Pack { int v; };

__attribute((noinline)) static int spelled(int n)
{
    Knot  b = {2, 0}, a = {1, &b}, *pn = &a, *pp[2] = {&a, &b};
    void *vp = &a, *vpp = pp;
    int   arr[4] = {1, 2, 3, 4}, grid[2][4] = {{5, 6, 7, 8}, {9, 10, 11, 12}}, k = 1;
    void *va = arr, *vg = grid;
    unsigned char bytes[4] = {5, 6, 7, 8};
    void *vb = bytes;
    float f = 2.5f;
    long long ll = 0x100000002;
    kit::Box<unsigned>             bu   = {21};
    kit::Box<unsigned long>        bl   = {22};
    kit::Box<char const *>         bc   = {"text"};
    kit::Box<Knot const *>         bn   = {&a};
    kit::Box<kit::Box<int>>        bb   = {{23}};
    kit::Box<int[3]>               ba   = {{24, 25, 26}};
    kit::Box<int (*)(int)>         bf   = {twice};
    kit::Two<short, Knot>          two  = {27, {28, 0}};
    Num<7>                         num  = {29};
    Any<7>                         any  = {30};
    Any<7u>                        anu  = {31};
    Any<Tone::High>                ant  = {32};
    Of<Tone::High>                 of   = {33};
    Vals<'x', true, -5>            val  = {34};
    Pack<int, char, kit::Box<int>> pack = {35};
    Pack<>                         nil  = {36};
    void *p[] = {&bu, &bl, &bc, &bn, &bb, &ba, &bf, &two, &num, &any, &anu, &ant, &of, &val, &pack, &nil};
    C(((Knot const *)vp)->val) C(((const Knot *)vp)->val) C(((Knot const *const)vp)->val)
    C(((struct Knot const *)vp)->val) C(((Knot volatile *)vp)->val) C((*(Knot *const *)vpp)->val)
    C(((Knot const *const *)vpp)[1]->val) C(((KnotP)vp)->next->val) C((*(KnotP const *)vpp)->val)
    C(*(unsigned char const *)vb) C(((u8 const *)vb)[1]) C((int const)k) C((const int)k)
    C(static_cast<Knot const *>(vp)->val) C(reinterpret_cast<Knot const *>(vp)->val) C(const_cast<Knot const *>(pn)->val)
    C((*(int (*)[4])va)[2]) C(((int (*)[4])vg)[1][3]) C(sizeof(Knot const)) C(sizeof(Knot const *))
    C(sizeof(int *const)) C(sizeof(Knot const [2])) C(sizeof(int[4])) C(sizeof(int *[4])) C(sizeof(int (*)[4]))
    C(alignof(Knot const)) C(sizeof(int[2][3])) C(((Knot &)a).val) C(((Knot const &)*pn).val) C((int &)f)
    C(static_cast<Knot &>(a).val) C(reinterpret_cast<int &>(f)) C((int)ll) C(int(f)) C(unsigned(k) - 2)
    C((int)pn->val) C((bool)pn) C((int)-k) C(-(k)) C((k)*2) C((a.val)*2) C((Tone)104 == Tone::High)
    C(((kit::Box<unsigned> *)p[0])->v) C(((kit::Box<unsigned int> *)p[0])->v) C(((kit::Box<unsigned long> *)p[1])->v)
    C(((kit::Box<char const *> *)p[2])->v[1]) C(((kit::Box<const char *> *)p[2])->v[1])
    C(((kit::Box<const char*>*)p[2])->v[1]) C(((kit::Box<Knot const *> *)p[3])->v->val)
    C(((kit::Box<kit::Box<int>> *)p[4])->v.v) C(((kit::Box<kit::Box<int> > *)p[4])->v.v)
    C(((kit::Box<int[3]> *)p[5])->v[2]) C(((kit::Box<int (*)(int)> *)p[6])->v != 0)
    C(((kit::Two<short, Knot> *)p[7])->b.val) C(((kit::Two<short,Knot> *)p[7])->a)
    C(((Num<7> *)p[8])->v) C(((Num<7u> *)p[8])->v) C(((Any<7> *)p[9])->v) C(((Any<7u> *)p[10])->v)
    C(((Any<Tone::High> *)p[11])->v) C(((Of<Tone::High> *)p[12])->v) C(((Vals<'x', true, -5> *)p[13])->v)
    C(((Pack<int, char, kit::Box<int>> *)p[14])->v) C(((Pack<> *)p[15])->v)
    C(sizeof(kit::Two<short, Knot>)) C(sizeof(kit::Box<int[3]>))
    stop(7);
    return n + a.val + *(int *)va + bytes[0] + (vg != 0) + (int)f + (p[0] == vp);
}

extern "C" __attribute((export_name("run"))) int run(int n)
{
    ns::S s;
    ::S   t = {{n}};
    int   r = common(n) + s.method(n) + own(n) + shared(n) + spelled(n) + other(n);
    return r + t.s[0];
}
