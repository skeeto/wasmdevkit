// odd: types whose rules (values/odd.views) are unusual, or wrong
using iz  = decltype((char *)0 - (char *)0);
using u32 = decltype(0u);

struct Ring    { Ring *next; int v; };
struct Circle  { Circle *next; int v; };
struct Regs    { u32 size; u32 flags; };
struct Word    { u32 bits; };
struct Bank    { u32 r[4]; };
struct Slot    { int key; int val; bool used; };
struct Table   { Slot *slots; iz cap; };
struct Label   { char buf[16]; };
struct Halved  { int *data; iz size; };
struct Pair    { int key; int val; };
struct Pairs   { Pair *items; iz len; };
struct Item    { Label name; int hits; };
struct Shut    { int *data; iz len; };
struct Link    { Link *next; int v; };
struct Chain   { Link *head; iz count; };
struct Wheel   { Link *head; };
struct Huge    { int *data; u32 len; };
struct Units   { char16_t *s; iz n; };
struct Maybe   { bool ok; int val; };
struct Blob    { unsigned char sum[8]; };
struct Dump    { unsigned char *data; iz len; };
struct Base    { int b; virtual int id() { return b; } };
struct Mid     : virtual Base { int m; };
struct Leaf    : Mid { int l; };
struct Left    { int l; };
struct Right   { int r; };
struct Both    : Left, Right { int b; };
struct ByRight { Both *key; int val; };
struct Rights  { ByRight *items; iz len; };
struct Alias   { int &key; int &used; int val; };
struct Aliases { Alias *items; iz len; };
struct Lasso   { Link *head; };
struct Astray  { Link *head; };
struct Halves  { unsigned lo : 4; unsigned hi : 4; };
struct Money   { int $x; int y; };
struct Mark    { char c[4]; };
struct Bytes   { unsigned char *s; };
struct Same    { int a, b, c; };
struct Twin    { char c[16]; };

template<typename T, int N> struct Later;    // no more than declared
template<typename T>        struct Box  { T x; };
template<template<typename> class B, typename T> struct Boxes { B<T> b; };
template<typename T, typename U> struct Two  { T a; U b; };
template<typename T>        struct Nest { T x; };
template<typename T>        struct Case { T v; };     // with rules by what it is of
template<typename K, typename V> struct Dict { K k; V v; };

enum class Kind  { None, Num, Text };
enum class Other { Num = 7, Text = 9 };
struct Tagged  { Other kind; int num; };

typedef u32 Handle;     // of pool
typedef u32 Ticket;

namespace a { enum Color { RED = 1, BLUE = 2 }; }
namespace b { enum Color { RED = 11 }; struct Pen { enum Tip { FINE = 5 }; Tip tip; }; }

namespace tree {        // whose rule has names that others have, too
    enum Sort { LEAF, FORK };
    struct Node  { int v; Node *next; };
    struct Value { Sort sort; int num; void *of; };
}
enum { FORK = 0, LEAF = 1 };
struct Node { char c[3]; };

struct Point {
    int x, y;
    int  sum(int n) const { return x + y + n; }
    int  twice()          { return 2*x; }
};

static Item pool[4] = {{{"zero"}, 0}, {{"one"}, 1}, {{"two"}, 2}, {{"three"}, 3}};
static Slot slots[1<<14];
static Slot wide[4][1<<16];
int         unused = 5;

__attribute((noinline)) static void stop(int n)
{
    __asm volatile ("" :: "r"(n));
}

static Same outside = {1, 2, 3};
static Slot dense[1<<16];
static int  Twin = 6;     // named as a type is

__attribute((noinline)) static int run(int n)
{
    for (int i = 0; i < 1<<16; i++) {
        dense[i] = {i, 2*i, true};
    }
    Ring    rings[3]   = {{rings+1, 1}, {rings+2, 2}, {rings+0, 3}};
    Circle  circles[2] = {{circles+1, 1}, {circles+0, 2}};
    Regs    regs       = {200, 1234};
    int     after      = 1234;
    Word    word       = {0xabcd};
    Bank    bank       = {{10, 20, 30, 40}};
    Kind    kind       = Kind::Num;
    Other   other      = Other::Num;
    Tagged  tagged     = {Other::Num, 42};
    slots[5]    = {5, 50, true};
    slots[6000] = {6000, 60, true};
    Table   small      = {slots, 16};
    Table   sparse     = {slots, 1<<14};
    int     last       = 99;
    Label   label      = {"abc"};
    Label   full       = {{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'}};
    int     data[6]    = {1, 2, 3, 4, 5, 6};
    Halved  halved     = {data, 6};
    Pair    items[4]   = {{1, 10}, {22, 20}, {1, 30}, {333, 40}};
    Pairs   pairs      = {items, 4};
    Handle  handle     = 2;
    Ticket  ticket     = 3;
    Shut    shut       = {(int *)-16, 3};
    a::Color red       = a::RED;
    b::Color ink       = b::RED;
    b::Pen   pen       = {b::Pen::FINE};
    Link  links[3] = {{links+1, 1}, {links+2, 2}, {0, 3}};
    Link  wheels[2] = {{wheels+1, 1}, {wheels+0, 2}};
    Chain chain  = {links, 3};
    Chain more   = {links, 5};
    Chain fewer  = {links, 2};
    Wheel wheel  = {wheels};
    Wheel line   = {links};
    Huge  huge   = {data, 0xfffffff0};
    Huge  empty  = {0, 0};
    Huge  lost   = {0, 2};
    char16_t units[] = u"\U0001f600 ok";
    Units face   = {units, 5};
    Units half   = {units, 1};
    Maybe yes    = {1, 0};
    Maybe no     = {0, 7};
    Blob  h1     = {{0x12, 0, 0x55}};
    Blob  h2     = {{0x12, 0, 0x99}};
    Blob  h3     = h1;
    unsigned char raw[8] = "hi";
    char const *text = "hello";
    void *any    = items;
    int   zero   = 0;
    int  *null   = 0;
    int   least  = -2147483647-1;
    Later<int, 3> *later = 0;
    Boxes<Box, int> boxes = {{5}};
    Table t1     = {wide[0], 1<<16};
    Table t2     = {wide[1], 1<<16};
    Table t3     = {wide[2], 1<<16};
    Table t4     = {wide[3], 1<<16};
    Dump  dump   = {h1.sum, 4};
    Leaf  leaf;
    leaf.b = 1;
    leaf.m = 2;
    leaf.l = 3;
    Base *base   = &leaf;
    Both    both[3]    = {{{1}, {2}, 3}, {{4}, {5}, 6}, {{7}, {8}, 9}};
    ByRight byright[3] = {{both+0, 10}, {both+1, 20}, {both+2, 30}};
    Rights  rights     = {byright, 3};
    Right  *right      = &both[1];
    int     off        = 0;
    int     on         = 1;
    Alias   alias[4]   = {{n, off, 1}, {zero, on, 2}, {after, off, 3}, {n, on, 4}};
    Aliases aliases    = {alias, 4};
    Link    loop[3]    = {{loop+1, 1}, {loop+2, 2}, {loop+1, 3}};
    Lasso   lasso      = {loop};
    Astray  astray     = {loop};
    Halves  halves     = {3, 9};
    Money   money      = {5, 6};
    Mark    colon      = {": "};
    Mark    comma      = {","};
    Mark    brace      = {"}"};
    Bytes   bytes      = {raw};
    Nest<Box<int>>           near = {{1}};
    Nest<Two<Box<int>, int>> far  = {{{2}, 3}};
    int **nowhere    = 0;
    long double quad = 2.5L;
    struct Same { char a; short c; } inside = {4, 5};  // not the other one
    Table t5         = {dense, 1<<16};
    struct Twin twin = {"twin"};
    Case<unsigned>         cu = {5};
    Case<int>              ci = {6};
    Case<char const *>     cc = {"text"};
    Case<char *>           cm = {full.buf};
    Case<a::Color>         ce = {a::BLUE};
    Case<int[3]>           cv = {{7, 8, 9}};
    Case<Case<int>>        cn = {{10}};
    Dict<unsigned, int>    du = {1, 2};
    Dict<int, unsigned>    di = {3, 4};
    tree::Node             tn = {42, 0};
    tree::Value            leafy  = {tree::LEAF, 11, 0};
    tree::Value            forked = {tree::FORK, 12, &tn};
    Node                   other3 = {{1, 2, 3}};
    Point point  = {3, 4};
    int (Point::*sum)(int) const = &Point::sum;
    int (Point::*dbl)()          = &Point::twice;
    int Point::*py               = &Point::y;
    int (*fp)(int, char const *) = 0;
    int (*rows)[3]               = &cv.v;
    int (&row)[3]                = cv.v;
    char const *const *names     = &cc.v;
    unsigned _BitInt(100) wide1  = (unsigned _BitInt(100))1 << 99 | 5;
    __int128 minus               = -((__int128)1 << 100);
    int   end    = 77;
    stop(1);
    n += chain.count + more.count + fewer.count + wheel.head->v + line.head->v + (int)huge.len +
         (int)empty.len + (int)lost.len + face.s[0] + half.s[0] + yes.val + no.val + h1.sum[0] +
         h2.sum[0] + h3.sum[0] + raw[0] + text[0] + (any != 0) + zero + (null != 0) + (least < 0) +
         (later != 0) + boxes.b.x + t1.slots->key + t2.slots->key + t3.slots->key +
         t4.slots->key + dump.data[0] + base->id() + end + rights.items->val + right->r +
         aliases.items->val + lasso.head->v + astray.head->v + (int)halves.hi + money.$x +
         colon.c[0] + comma.c[0] + brace.c[0] + bytes.s[0] + near.x.x + far.x.b + (int)quad + (nowhere ? **nowhere : 0) + inside.c + outside.a +
         t5.slots->key + Twin + twin.c[0] + (int)cu.v + ci.v + cc.v[0] + cm.v[0] + ce.v + cv.v[0] + cn.v.v +
         (int)du.k + di.k + tn.v + leafy.num + forked.num + other3.c[0] + (point.*sum)(1) + (point.*dbl)() + point.*py +
         (fp != 0) + rows[0][0] + row[1] + **names + (int)wide1 + (int)minus + FORK + LEAF;
    return n + rings[0].v + circles[0].v + (int)regs.size + after + (int)word.bits + (int)bank.r[0]
             + (int)kind + (int)other + tagged.num + small.slots->key + sparse.slots->key + last
             + label.buf[0] + full.buf[0] + halved.data[0] + pairs.items[0].key
             + pool[handle].hits + pool[ticket].hits + (int)shut.len + red + ink + pen.tip;
}

extern "C" __attribute((export_name("run"))) int odd(int n) { return run(n); }
