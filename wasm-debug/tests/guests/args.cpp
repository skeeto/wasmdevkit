// args: templates whose arguments are values (values/args.views)
using iz = decltype((char *)0 - (char *)0);

struct Pt    { int x, y; };
struct Wrap  { Pt *p; Pt *operator->() const { return p; } };
enum class Color { Red, Green };

template<iz N> struct Text {
    char s[N];
    constexpr Text(char const (&t)[N])
    {
        for (iz i = 0; i < N; i++) {
            s[i] = t[i];
        }
    }
};

__attribute((noinline)) static void stop(int n)
{
    __asm volatile ("" :: "r"(n));
}

static int twice(int n) { return 2*n; }
static int count  = 5;
static Pt  origin = {3, 4};

template<Pt P>   struct At    { int v; int sum() { stop(1); return v + P.x + P.y; } };
template<Text S> struct Tag   { int v; };
template<auto V> struct Any   { int v; };
template<double D> struct Real { int v; };
template<int... N> struct Row { int v; };
template<int A, int B = 2, Pt P = Pt{7, 8}> struct Usual { int v; };
template<typename T, Pt P, typename... U> struct Mixed { T v; };
template<int N>  struct Sized { int v; };
template<Pt P>   struct Moved { int v; };

template<Color C, bool B, char K, long long L> struct Plain {
    int v;
    int sum() { stop(2); return v + (int)C + B + K + (int)L; }
};

template<int *P, int (*F)(int), Pt &R, int Pt::*M> struct Where {
    int v;
    int sum() { stop(3); return v + *P + F(1) + R.*M; }
};

template<Pt P, int N> __attribute((noinline)) static int func(int n)
{
    stop(4);
    return n + P.x + N;
}

extern "C" __attribute((export_name("run"))) int run(int n)
{
    At<Pt{1, 2}>          at     = {1};
    Tag<"hello">          tag    = {2};
    Tag<"a, \"b\">, c">   quoted = {3};
    Any<Pt{5, 6}>         object = {4};
    Any<'q'>              letter = {5};
    Any<nullptr>          null   = {6};
    Any<&Pt::y>           member = {7};
    Any<&count>           global = {8};
    Any<&Wrap::operator-> > arrow = {9};
    Real<2.5>             real   = {10};
    Row<>                 none   = {11};
    Row<1, -2, 3>         row    = {12};
    Usual<1>              usual  = {13};
    Usual<1, 3>           other  = {14};
    Mixed<int, Pt{1, 2}, Pt, Any<Pt{3, 4}>> mixed = {15};
    Sized<4>              sized  = {16};
    Moved<Pt{1, 2}>       moved  = {17};
    Plain<Color::Green, true, 'k', -7>       plain = {18};
    Where<&count, twice, origin, &Pt::y>     where = {19};
    n += at.sum() + plain.sum() + where.sum() + func<Pt{8, 9}, 3>(n);
    stop(5);
    return n + tag.v + quoted.v + object.v + letter.v + null.v + member.v + global.v + arrow.v + real.v +
           none.v + row.v + usual.v + other.v + mixed.v + sized.v + moved.v;
}
