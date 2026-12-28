// types: a guest with every common type of libc++'s, stopped in stop()
#include <any>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <complex>
#include <deque>
#include <exception>
#include <expected>
#include <filesystem>
#include <forward_list>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <sstream>
#include <stack>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

struct Point { int x, y; };
struct Shape { virtual ~Shape() {} int id = 7; };
struct Circle : Shape { double r = 2.5; };
struct Mid    : virtual Shape { int mid = 11; };
struct Leaf   : Mid { int leaf = 12; };
namespace app {
struct Figure { virtual ~Figure() {} int id = 8; };
struct Square : Figure { int side = 4; };
}
struct Del { int n = 3; void operator()(Point *p) const { delete p; } };
enum class Color : unsigned char { Red, Green, Blue };
struct Oops : std::runtime_error {
    int code;
    Oops(char const *s, int c) : std::runtime_error(s), code(c) {}
};

static int twice(int x) { return 2*x; }

__attribute((noinline)) static void stop(int n)
{
    __asm volatile ("" :: "r"(n));
}

__attribute((noinline)) static void strings()
{
    std::string      s     = "hello";
    std::string      big   = "a long string that does not fit in the small buffer";
    std::string      none;
    std::string      nul("a\0b", 3);
    std::string      exact(10, 'q');
    std::string_view sv    = big;
    std::string_view svnull;
    std::wstring     w     = L"wide";
    std::u16string   u16   = u"sixteen \u00e9";
    std::u32string   u32   = U"32";
    std::u8string    u8s   = u8"\u00e9t\u00e9";
    std::string     &ref   = s;
    std::string     *ptr   = &big;
    std::filesystem::path path = "/usr/local/include";
    std::ostringstream oss;
    oss << "x=" << 42;
    stop(1);
}

__attribute((noinline)) static void sequences()
{
    std::vector<int>               vi   = {1, 2, 3, 4, 5};
    std::vector<int>               vnone;
    std::vector<bool>              vb   = {true, false, true, true};
    std::vector<bool>              vbig(70, true);
    vbig[3] = false;
    std::vector<std::vector<int>>  vv   = {{1}, {2, 3}, {}};
    std::vector<std::string>       vs   = {"one", "two", "a string of more than ten bytes"};
    std::vector<Point>             vp   = {{1, 2}, {3, 4}};
    std::vector<char>              vc   = {'a', 'b'};
    std::vector<unsigned char>     vu   = {0xff, 0xfe, 0x01, 0x02};
    std::array<int, 4>             a4   = {4, 3, 2, 1};
    std::array<int, 0>             a0   = {};
    std::array<std::string, 2>     as   = {"x", "y"};
    std::span<int>                 sp   = vi;
    std::span<int, 3>              sp3(vi.data()+1, 3);
    std::deque<int>                dq;
    for (int i = 0; i < 2500; i++) dq.push_back(i);
    for (int i = 0; i < 1030; i++) dq.pop_front();
    std::deque<int>                dnone;
    std::deque<std::string>        ds   = {"p", "q"};
    std::list<int>                 li   = {10, 20, 30};
    std::list<int>                 lnone;
    std::list<std::string>         ls   = {"L1", "L2"};
    std::forward_list<int>         fl   = {7, 8, 9};
    std::forward_list<int>         fnone;
    std::initializer_list<int>     il   = {5, 6, 7};
    std::stack<int>                st;
    st.push(1); st.push(2);
    std::queue<int>                qu;
    qu.push(3); qu.push(4);
    std::priority_queue<int>       pq;
    pq.push(3); pq.push(9); pq.push(4);
    stop(2);
}

struct Name {
    std::string first;
    std::string last;
    auto operator<=>(Name const &) const = default;
};

__attribute((noinline)) static void maps()
{
    std::map<int, std::string>      m   = {{3, "three"}, {1, "one"}, {2, "two"}, {5, "five"}};
    std::map<std::string, int>      ms  = {{"b", 2}, {"a", 1}, {"c", 3}};
    std::map<int, int>              mnone;
    std::set<int>                   s   = {9, 7, 8};
    std::set<std::string>           ss  = {"beta", "alpha"};
    std::multimap<int, char>        mm  = {{1, 'x'}, {1, 'y'}, {0, 'z'}};
    std::multiset<int>              mst = {4, 4, 2};
    std::unordered_map<std::string, int> um = {{"one", 1}, {"two", 2}, {"three", 3}};
    std::unordered_map<int, int>    unone;
    std::unordered_set<int>         us  = {100, 200, 300};
    std::unordered_multimap<int, int> umm = {{1, 10}, {1, 11}};
    std::unordered_set<std::string> uss = {"s1", "s2"};
    std::map<int, std::map<int, int>> mm2 = {{1, {{2, 3}}}, {4, {}}};
    std::map<Name, int>             mn  = {{{std::string(50, 'a'), std::string(50, 'b')}, 1}};
    stop(3);
}

__attribute((noinline)) static void sums()
{
    std::pair<int, std::string>        p  = {1, "pair"};
    std::tuple<int, double, std::string> t = {1, 2.5, "tuple"};
    std::tuple<>                       t0;
    std::optional<int>                 o  = 42;
    std::optional<int>                 on;
    std::optional<std::string>         os = "opt";
    std::variant<int, double, std::string> v0 = 5;
    std::variant<int, double, std::string> v1 = 2.5;
    std::variant<int, double, std::string> v2 = "variant";
    std::variant<std::monostate, int>  vm;
    std::variant<int, Oops>            vbad = 1;
    std::expected<int, std::string>    ok = 3;
    std::expected<int, std::string>    er = std::unexpected("no");
    std::any                           an;
    std::any                           ai = 5;
    std::any                           ab = std::string("any");
    stop(4);
}

__attribute((noinline)) static void pointers()
{
    std::unique_ptr<Point>      up  = std::make_unique<Point>(Point{1, 2});
    std::unique_ptr<Point>      un;
    std::unique_ptr<Point, Del> ud(new Point{3, 4});
    std::unique_ptr<int[]>      ua  = std::make_unique<int[]>(4);
    std::unique_ptr<Shape>      us  = std::make_unique<Circle>();
    std::unique_ptr<std::string> ustr = std::make_unique<std::string>("owned");
    ua[0] = 11; ua[1] = 22;
    std::shared_ptr<Point>      sp  = std::make_shared<Point>(Point{5, 6});
    std::shared_ptr<Point>      sp2 = sp;
    std::shared_ptr<Point>      sn;
    std::shared_ptr<int>        alias(sp, &sp->x);
    std::weak_ptr<Point>        wp  = sp;
    std::weak_ptr<Point>        wx;
    { auto tmp = std::make_shared<Point>(Point{7, 8}); wx = tmp; }
    int k = 10;
    struct Big { long long a[8]; } cap = {{1, 2, 3}};
    std::function<int(int)>     f0;
    std::function<int(int)>     f1  = twice;
    std::function<int(int)>     f2  = [k](int x) { return x + k; };
    std::function<int(int)>     f3  = [cap](int x) { return x + (int)cap.a[0]; };
    std::reference_wrapper<int> rw  = k;
    int (*fp)(int)                  = twice;
    int Point::*mp                  = &Point::y;
    stop(5);
}

__attribute((noinline)) static void others()
{
    std::bitset<10>               b10(0x2a5);
    std::bitset<100>              b100("1011");
    std::chrono::seconds          sec(90);
    std::chrono::milliseconds     ms(1500);
    std::chrono::nanoseconds      ns(1);
    std::chrono::hours            hr(2);
    std::chrono::duration<double> dd(0.5);
    std::chrono::system_clock::time_point tp{std::chrono::seconds(1700000000)};
    std::atomic<int>              ai  = 5;
    std::atomic<bool>             ab  = true;
    std::atomic<int *>            ap  = nullptr;
    std::atomic_flag              af  = ATOMIC_FLAG_INIT;
    std::complex<double>          c   = {1.5, -2};
    std::complex<float>           cf  = {0.5f, 3};
    std::exception                ex;
    std::runtime_error            re("it is bad");
    std::logic_error              le("illogical");
    std::out_of_range             oor("range");
    Oops                          oo("oops", 9);
    std::exception_ptr            ep;
    std::exception_ptr            ep2 = std::make_exception_ptr(oo);
    std::error_code               ec  = std::make_error_code(std::errc::invalid_argument);
    Color                         col = Color::Blue;
    stop(6);
}

__attribute((noinline)) static void iterators()
{
    std::vector<int>     v  = {1, 2, 3};
    std::string          s  = "iter";
    std::map<int, int>   m  = {{1, 2}, {3, 4}};
    std::list<int>       l  = {5, 6};
    std::deque<int>      d  = {7, 8};
    std::unordered_map<int, int> u = {{9, 10}};
    std::set<int>        t  = {11, 12};
    std::forward_list<int> f = {13};
    auto iv  = v.begin() + 1;
    auto ivc = v.cbegin();
    auto ie  = v.end();
    auto is  = s.begin();
    auto im  = m.begin();
    auto ime = m.end();
    auto il  = l.begin();
    auto ild = l.end();
    auto id  = d.begin() + 1;
    auto iu  = u.begin();
    auto it  = t.begin();
    auto iff = f.begin();
    auto ir  = v.rbegin();
    stop(7);
}

// Iterators at each place in a tree, what is kept elsewhere for its size or
// alignment, and what has nothing for its value
__attribute((noinline)) static void more()
{
    std::map<int, int>   m    = {{1, 10}, {2, 20}, {3, 30}, {4, 40}, {5, 50}};
    std::set<int>        t    = {1, 2, 3, 4, 5};
    auto                 ins  = m.insert({6, 60});
    auto m1 = m.find(1), m2 = m.find(2), m3 = m.find(3), m4 = m.find(4), m5 = m.find(5);
    auto t1 = t.find(1), t2 = t.find(2), t3 = t.find(3), t4 = t.find(4), t5 = t.find(5);
    auto mx = m.find(7);
    auto tx = t.find(7);
    double                 half = 1.5;
    long long              ll   = 77;
    std::shared_ptr<Point> sp   = std::make_shared<Point>(Point{5, 6});
    std::function<int()>   fd   = [half] { return (int)half; };
    std::function<int()>   fl   = [ll]   { return (int)ll; };
    std::function<int()>   fs   = [sp]   { return sp->x; };
    std::any               ad   = 2.5;
    std::any               al   = 1234567890123ll;
    std::any               ap   = Point{1, 2};
    int                    x    = 42;
    std::string            str  = "ref";
    std::optional<int &>   orx  = x;
    std::optional<int &>   orn;
    std::optional<std::string &> ors = str;
    std::expected<void, int> vok;
    std::expected<void, int> vno = std::unexpected(3);
    std::expected<int, int>  vz  = 0;
    std::function<int()>     fno;
    std::vector<int>       v    = {1, 2, 3};
    std::list<int>         l    = {10, 20, 30};
    std::deque<int>        d    = {7, 8, 9};
    int                    raw[3] = {4, 5, 6};
    auto rv  = v.rbegin() + 1;
    auto rl  = l.rbegin();
    auto rm  = m.rbegin();
    auto rd  = d.rbegin();
    auto rr  = std::rbegin(raw);
    std::list<long double> lld  = {1.5L, 2.5L};
    auto ild = ++lld.begin();
    std::optional<std::unique_ptr<int>>     ou = std::make_unique<int>(5);
    std::optional<std::optional<Point>>     oo = Point{8, 9};
    std::variant<int, std::shared_ptr<int>> vs = std::make_shared<int>(6);
    std::nullptr_t         np   = nullptr;
    std::map<std::string, int> mk = {
        {std::string("a\0" "1", 3), 1}, {"r\xe9" "act", 2}, {"\x01" "2", 3}, {"\x7f" "7", 4},
        {"\"q\"\\", 5}, {"\n\t\r", 6}, {std::string("\0", 1), 7}, {"r\xe9", 8},
    };
    std::optional<int>     oz   = 0;
    std::optional<int>     on;
    std::deque<int>        db(128, 3);
    db.back() = 4;
    auto rb  = db.rbegin();
    std::u16string         face = u"\U0001f600!";
    std::error_code        none;
    std::error_code        some = std::make_error_code(std::errc::io_error);
    struct Both : Point, Shape { int z = 3; } both;
    both.x = 1;
    both.y = 2;
    app::Square            square;
    app::Figure           *figure = &square;
    Leaf                   leaf;
    Shape                 *vb   = &leaf;
    std::string            wild(100, 'w');
    char                  *was  = wild.data();
    ((char **)&wild)[0] = (char *)0x7ffffff0;
    stop(9);
    ((char **)&wild)[0] = was;
}

__attribute((noinline)) static int add(int a, int b)
{
    return a + b;
}

// A length and two pointers, which isn't a slice. In optimized code each of
// them is in a Wasm local of its own.
__attribute((noinline)) static int apart(int *keys, int *vals, long len)
{
    struct { int *keys; int *vals; long len; } two = {keys, vals, len};
    struct { int *vals; long len; } one = {vals, len};
    int r = add(keys[0]*vals[0], (int)len);  // clang tells of each once it's used
    stop(8);
    for (long i = 0; i < two.len; i++) {
        r += two.keys[i] * two.vals[i];
    }
    more();
    return r + one.vals[one.len-1];
}

static int           keys[] = {1, 2, 3};
static int           vals[] = {4, 5, 6};
static int *volatile given  = keys;

int main()
{
    strings();
    sequences();
    maps();
    sums();
    pointers();
    others();
    iterators();
    int *p = given;
    return apart(p, p-keys+vals, p[2]);
}
