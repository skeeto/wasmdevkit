// holds: what libc++'s types hold, in expressions (checked.h)
//
// There is no calling their operators, so these come to what they do by the
// rules (libcxx.views).
#include <array>
#include <atomic>
#include <deque>
#include <expected>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "checked.h"

enum Color { RED, GREEN, BLUE };
struct Node { int val; Node *next; };
struct Err  { int code; };
struct Conf {
    std::optional<int>         port    = 0;
    std::optional<bool>        verbose = false;
    std::optional<std::string> name;
};

// Classes made from the library's
struct Numbers : std::vector<int> {
    using std::vector<int>::vector;
    int extra = 7;
    int method(int n)
    {
        size_type s = size();
        C(this->size()) C((*this)[1]) C(extra) C(s) C(sizeof(size_type)) C(this->back()) C(this->front())
        C(this->empty()) P(this->data())
        stop(1);
        return n + (int)s;
    }
};
struct Names : std::map<std::string, int> { int extra = 8; };
struct Text  : std::string { using std::string::string; int extra = 9; };

template<typename T>
static std::expected<T *, Err> lookup(T *n, int v)
{
    for (; n; n = n->next) {
        if (n->val == v) return n;
    }
    return std::unexpected(Err{404});
}

// What is there though its value is 0, and what isn't
__attribute((noinline)) static int maybes(int n)
{
    Node c = {3, 0}, b = {2, &c}, a = {1, &b};
    auto r = lookup(&a, 2), bad = lookup(&a, 9);
    std::optional<Node *> o = &c, no;
    Conf conf;
    std::optional<int> zero = 0, one = 1, none;
    std::optional<double> fz = 0.0;
    std::optional<std::string> str = "";
    std::expected<int, Err> ez = 0, ee = std::unexpected(Err{5});
    std::expected<void, Err> ev, eve = std::unexpected(Err{6});
    std::optional<std::optional<int>> oo = std::optional<int>();
    std::optional<Node> on = a;
    std::optional<Node const *> nul = nullptr;
    std::optional<std::shared_ptr<Node>> osp = std::make_shared<Node>(Node{7, 0});
    std::unique_ptr<int> up = std::make_unique<int>(0), gone;
    std::optional<int *> oa[2] = {&n, nullptr};
    C((bool)r) C((bool)bad) C((*r)->val) C(*r == &b) C((**r).val) C((*r)->next == &c) C(r.value()->val)
    C((*r)->next->val) P(*r) C((bool)o) C((bool)no) C((*o)->val) C(*o == &c) C((**o).val) P(*o)
    C((*o)->next == nullptr) C(*o != nullptr) C((bool)conf.port) C((bool)conf.verbose) C((bool)conf.name)
    C(!conf.port) C(conf.port ? 1 : 2) C(*conf.port) C(*conf.verbose) C((bool)zero) C((bool)one) C((bool)none)
    C((bool)fz) C((bool)str) C((bool)ez) C((bool)ee) C((bool)ev) C((bool)eve) C((bool)oo) C((bool)*oo)
    C((bool)on) C((bool)nul) C((bool)osp) C((bool)up) C((bool)gone) C(!gone) C(bool(zero))
    C(static_cast<bool>(none)) C(!!zero) C(zero && true) C(zero || false) C(none || false)
    C((bool)zero && *zero == 0) C(zero == 0) C(none == 0) C(none != 5) C(one == 1) C(zero == one) C(none == none)
    C(on->val) C((*on).val) C(on->next->val) C((*osp)->val) C((**osp).val) C(*nul == nullptr) C(*up)
    C(**oa[0]) C(*oa[0] == &n) C(*oa[1] == nullptr) P(up.get())
    stop(2);
    return n + (o == no) + (oa[0] == oa[1]) + ee.has_value() + ez.has_value() + ev.has_value() + eve.has_value();
}

// Text, however it's kept, is compared by what it says, but as pointers are
// where both are
__attribute((noinline)) static int texts(int n)
{
    char a[8] = "same", b[8] = "same", c[8] = "other", *ma = a;
    char const *pa = a, *pb = b, *pc = c;
    std::optional<char const *> oa = pa;
    std::atomic<char const *> aa = pa;
    std::string s = "same", key = "other";
    std::string_view sv = "same", kv = "same";
    std::unique_ptr<char[]> ua(new char[8]{'s', 'a', 'm', 'e', 0});
    char *up = ua.get();
    std::string const &rs = s;
    Text text = "derived";
    C(oa == pb) C(oa == pa) C(aa == pb) C(aa == pa) C(pb == aa) C(pa == pb) C(pa == ma) C(s == pa) C(s == pc)
    C(pa == s) C(pc == s) C(s != pc) C(sv == pa) C(sv == pc) C(s == sv) C(s == a) C(a == s) C(rs == pa) C(rs == c)
    P(s.data()) P(s.c_str() + 1) P(sv.data()) P(ua.get()) P(text.c_str())
    C(s == "same") C(sv == "same") C("same" == sv) C(up == ua.get()) C(s == key) C(key == pc) C(s == kv)
    C(text == "derived") C(text.size()) C(text[0]) C(text.extra) C(rs.size()) C(rs[1]) C(sv[2]) C(s.back())
    stop(3);
    return n + up[0] + (int)text.size();
}

// A key is looked for as the map's type has it
__attribute((noinline)) static int keys(int n)
{
    char a[8] = "same";
    char const *pa = a, *pc = "other";
    std::map<std::string, int>           ms   = {{"same", 1}, {"other", 2}};
    std::map<std::string_view, int>      mv   = {{"same", 3}};
    std::map<char const *, int>          mp   = {{pa, 4}, {pc, 5}};
    std::unordered_map<std::string, int> us   = {{"same", 6}, {"other", 7}};
    std::map<std::string, int, std::less<>> ml = {{"same", 8}};
    std::map<Color, int>                 mco  = {{RED, 9}, {BLUE, 10}};
    std::map<double, int>                md   = {{1, 11}, {2.5, 12}};
    std::map<float, int>                 mf   = {{0.1f, 13}, {16777216.f, 14}};
    std::map<bool, int>                  mb   = {{true, 15}, {false, 16}};
    std::map<short, int>                 msh  = {{5, 17}, {-1, 18}};
    std::map<unsigned char, int>         muc  = {{44, 19}, {255, 20}};
    std::map<long long, int>             mll  = {{-1, 21}, {5, 22}};
    std::map<unsigned long long, int>    mull = {{~0ull, 23}, {5, 24}};
    std::map<int, int>                   mi   = {{3, 25}, {-1, 26}};
    std::map<char, int>                  mc   = {{'x', 27}};
    std::map<int *, int>                 mip  = {{&n, 28}};
    std::string      key = "other";
    std::string_view kv  = "same";
    char     ch  = 'x';
    int      k   = 3;
    double   d   = 2.5;
    float    f   = 0.1f;
    Color    col = BLUE;
    bool     yes = true;
    unsigned u   = 5;
    Names    names;
    names["one"] = 1;
    C(ms[pa]) C(ms[pc]) C(ms[key]) C(ms["other"]) C(ms[a]) C(mv[pa]) C(mv[kv]) C(mp[pa]) C(mp[pc]) C(us[pa])
    C(us[key]) C(us[pc]) C(ml["same"]) C(mco[col]) C(mco[RED]) C(mco[(Color)2]) C(md[1]) C(md[d]) C(md[1.0f])
    C(mf[0.1]) C(mf[f]) C(mf[16777217]) C(mb[5]) C(mb[yes]) C(mb[0]) C(msh[k + 2]) C(msh[65535]) C(msh[-1])
    C(muc[300]) C(muc[-1]) C(muc[255]) C(mll[-1]) C(mll[u]) C(mull[-1]) C(mull[u]) C(mi[3.7]) C(mi[4294967295])
    C(mi[(char)3]) C(mc['x']) C(mc[ch]) C(mc[120]) C(mip[&n]) C(names["one"]) C(names.size()) C(names.extra)
    C(ms.size()) C(us.size()) C(ms.empty())
    stop(4);
    return n + (int)names.size();
}

__attribute((noinline)) static int elements(int n)
{
    Numbers num = {1, 2, 3}, *pn = &num;
    std::vector<std::vector<int>> tab = {{1}, {2, 3}};
    std::vector<bool> vb = {true, false, true};
    std::vector<Node> nodes = {{4, 0}, {5, 0}};
    std::array<int, 3> arr = {7, 8, 9};
    std::array<int, 0> none = {};
    std::deque<int> dq = {10, 11, 12};
    std::list<int> list = {13, 14};
    std::span<int> span(arr);
    std::span<int, 3> fixed(arr);
    std::shared_ptr<int[]> sa(new int[3]{15, 16, 17});
    std::shared_ptr<Node> sn = std::make_shared<Node>(Node{18, 0});
    std::atomic<int> at = 19;
    auto it  = num.begin() + 1;
    auto li  = list.begin();
    auto ni  = nodes.begin();
    int const k = 2;
    C(num.size()) C(num[1]) C(num.back()) C(num.extra) C(pn->size()) C((*pn)[2]) C(tab[1][1]) C(tab[1].size())
    C(tab.back().front()) C(vb[1]) C(vb[2]) C(vb.size()) C(nodes[1].val) C(nodes.front().val) C(arr[k]) C(arr.size())
    C(none.size()) C(none.empty()) C(dq[1]) C(dq.back()) C(dq.size()) C(list.front()) C(list.back()) C(list.size())
    C(span[1]) C(span.size()) C(fixed[2]) C(fixed.size()) C(sa[1]) C(sa.get()[2]) C(sn->val) C((*sn).val) C(at + 1)
    C(*it) C(it[1]) C(*li) C(ni->val) C(num[k] + arr[0]*2) C(arr[num[1]]) P(&num[1]) P(&arr[1]) P(num.data())
    P(arr.data()) P(span.data()) P(sa.get())
    stop(5);
    return num.method(n) + (int)sn.use_count();
}

extern "C" __attribute((export_name("run"))) int run(int n)
{
    return maybes(n) + texts(n) + keys(n) + elements(n);
}
