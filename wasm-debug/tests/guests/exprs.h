// exprs.h: expressions, each kept with what clang has it come to
//
// C(expr) is for a number, P(expr) for a pointer. The text of each is there
// for values_test to look at in the function that had it, once that calls
// stop(): it is to come to the same, of the same type.
typedef struct Check Check;
struct Check {
    char const        *text;
    unsigned long long bits;  // extended to 64 by its sign, or a double's
    int                kind;  // 1 for one with a sign, 2 without, 3 a fraction, 4 a pointer
    int                size;
    int                rank;  // 0 for an int, 1 for a long, 2 for a long long
    int                stop;  // at which it is to be looked at
};

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef float              f32;

static Check checks[1000];
static int   nchecks;
static int   nstops = 1;

__attribute((noinline)) static void stop(int n)
{
    __asm volatile ("" :: "r"(n));
    nstops++;
}

static void put(char const *text, int kind, int size, int rank, u64 bits)
{
    Check *c = &checks[nchecks++];
    c->text = text;
    c->bits = bits;
    c->kind = kind;
    c->size = size;
    c->rank = rank;
    c->stop = nstops;
}

static void isint(char const *t, int v)       { put(t, 1, 4, 0, (u64)v); }
static void isuint(char const *t, unsigned v) { put(t, 2, 4, 0, v); }
static void islong(char const *t, long v)     { put(t, 1, sizeof(v), 1, (u64)v); }
static void isulong(char const *t, unsigned long v) { put(t, 2, sizeof(v), 1, v); }
static void isll(char const *t, long long v)  { put(t, 1, 8, 2, (u64)v); }
static void isull(char const *t, u64 v)       { put(t, 2, 8, 2, v); }
static void isptr(char const *t, void const volatile *v)
{
    put(t, 4, sizeof(v), 0, (unsigned long)v);
}
static void isdouble(char const *t, double v)
{
    u64 bits;
    __builtin_memcpy(&bits, &v, 8);
    put(t, 3, 8, 0, bits);
}
static void isfloat(char const *t, float v)
{
    isdouble(t, v);
    checks[nchecks-1].size = 4;
}

#define P(...) isptr(#__VA_ARGS__, (__VA_ARGS__));
#ifdef __cplusplus
static void is(char const *t, int v)           { isint(t, v); }
static void is(char const *t, unsigned v)      { isuint(t, v); }
static void is(char const *t, long v)          { islong(t, v); }
static void is(char const *t, unsigned long v) { isulong(t, v); }
static void is(char const *t, long long v)     { isll(t, v); }
static void is(char const *t, u64 v)           { isull(t, v); }
static void is(char const *t, float v)         { isfloat(t, v); }
static void is(char const *t, double v)        { isdouble(t, v); }
#  define C(...) is(#__VA_ARGS__, +(__VA_ARGS__));
#else
#  define C(...) _Generic(+(__VA_ARGS__),                                     \
    int: isint, unsigned: isuint, long: islong, unsigned long: isulong,       \
    long long: isll, unsigned long long: isull, float: isfloat,               \
    double: isdouble)(#__VA_ARGS__, +(__VA_ARGS__));
#endif

enum Color { RED, GREEN, BLUE = 7 };
enum Sign  { MINUS = -1, PLUS = 1 };
enum State { IDLE, DONE = 8 };                     // other.c has another,
struct node { int value; char pad[4]; };           // and of these
typedef struct { char const *name; int v; } Entry;
struct Pt   { int x, y; };
struct Node { struct Node *next; int value; };
struct Bits {
    int      a : 3;
    unsigned b : 5;
    int      c : 24;
    unsigned w : 32;
    u64      x : 40;
};

static int twice(int x) { return 2*x; }

// What C and C++ have in common.
__attribute((noinline)) static int common(int n)
{
    int      i = 7, neg = -5, zero = 0, imin = -2147483647-1, imax = 2147483647;
    unsigned u = 3, umax = 0xffffffff, umid = 0x80000000;
    long     li = -9;
    unsigned long ul = 0xfffffff0;
    long long l = 5000000000, lneg = -5000000000, lmin = -9223372036854775807-1;
    u64      big = 0xfffffffffffffff0, nine = 9;
    signed char sc = -7;
    u8       uc = 200;
    short    s  = -300;
    unsigned short us = 65000;
    char     ch = 'A', chn = '\xc3';
    float    f = 0.1f, fneg = -2.75f;
    double   d = 0.1, dbig = 1e19, dneg = -2.75, nan = __builtin_nan("");
    enum Color color = BLUE;
    enum Sign  sign  = MINUS;
    enum State state = DONE;
    struct Bits bits = {-3, 19, -123456, 0xffffffff, 0xfffffffff0};
    struct Pt   pt = {3, -4}, *pp = &pt, *np = 0;
    struct Pt   pts[4] = {{1, 2}, {3, 4}, {5, 6}, {7, 8}};
    struct Node n2 = {0, 22}, n1 = {&n2, 11}, *list = &n1;
    struct node lower = {33, {1, 2, 3, 4}}, *node = &lower;
    Entry    e = {"entry", 41}, *pe = &e;
    int      arr[6] = {10, 20, 30, 40, 50, 60};
    int      grid[3][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}};
    int      cube[2][3][4] = {{{0}}, {{0}, {0}, {0, 0, 0, 99}}};
    int     *p = arr + 1, *q = arr + 4, **ppi = &p;
    int    (*row)[4] = &grid[1];
    void    *vp = arr, *vn = &n1;
    char const *str = "hello";
    char     buf[16] = "hello";
    int    (*fn)(int) = twice, (*nofn)(int) = 0;
    union { int i; float f; } un = {0x3f800000};
    enum { MOST = 1000, FEW = 2 };
    struct Item { int a; char b[12]; };
    struct Item item = {MOST, "item"};

    // The function's own types and constants, though others have theirs
    C(MOST) C(FEW - 3) C(sizeof(struct Item)) C(((struct Item *)&item)->a) C(item.a == MOST)
    C(((struct Item *)(void *)&item)->b[0])

    // Which binds more
    C(i - 2 - 3) C(i - (2 - 3)) C(i*2 + 3) C(i + 2*3) C(100/i/2) C(100%i*3) C(i << 2 + 1)
    C(256 >> 2 >> 1) C(i & 8 == 0) C(i != 7 & 6) C(i | 8 & 12) C(i ^ 3 | 8) C(i & 6 ^ 1)
    C(i < 8 == 1) C(i == 7 && neg == -5 || zero) C(zero || i == 7 && neg) C(zero && i || neg)
    C(i > 3 ? 1 : 2) C(i > 9 ? 1 : i > 6 ? 2 : 3) C(i > 6 ? i > 9 ? 1 : 2 : 3) C(-i*-2)
    C(~i & 15) C(!i == 0) C(- - i) C(~-i) C(-~i) C(!!i) C(*p**q) C(-*p) C(!*p) C(~*p) C(i & *p)
    C(i - -1) C(i + +1) C(i+-1) C((i)-1) C((i) - 1) C((i)*2) C((u)+1) C((neg)&3) C(i != 7) C(i<=7)

    // Widths and signs
    C(u - 5) C(u - 4 > 0) C(neg < u) C(-1 == umax) C(neg == -5) C(~u) C(-u) C(+uc) C(umax + 1)
    C(umax * umax) C(umid >> 31) C(umid / 3) C(umax % 10) C(neg >> 1) C(imin >> 4) C(imin / 3)
    C(imax) C(umax / neg) C(neg / 2) C(neg % 3) C(neg % 3u) C(neg > 1u) C(neg <= 3u) C(neg >= 3u)
    C(l + u) C(neg + u) C(l*neg) C(lneg/3) C(lneg % 7) C(big/2) C(big % 7) C(big > -1) C(big >> 60)
    C(lneg >> 3) C(neg + big) C(lmin < 0) C(lmin/2) C(lneg < u) C(lneg < nine) C(l > umax)
    C(ul + 1) C(li + u) C(li < u) C(li < ul) C(ul + l) C(ul + big) C(li*2) C(-li) C(~ul) C(li >> 1)
    C(uc << 4) C(sc + uc) C(s*us) C(us - 65001) C(ch + 1) C(chn) C(chn < 0) C(uc > sc) C(-uc) C(~uc)
    C(bits.a) C(bits.b - 20) C(bits.c) C(bits.w) C(bits.w + 1) C(bits.x) C(bits.x + 20) C(-bits.b)
    C(1 << i) C(1u << 31) C(1ll << 40) C(u << 30) C(i << nine) C(uc >> 3) C(big << 1) C(-16 >> 2)
    C(color) C(color - 8 < 0) C(color - 8) C(BLUE - 8) C(sign - 1) C(sign < u) C(MINUS) C(GREEN)
    C(color == BLUE) C(GREEN + sign) C(state == DONE) C(state != DONE) C(DONE) C(state == IDLE)
    C(umax & neg) C(neg | u) C(neg ^ big) C(0 - umax) C(imin % 7) C(neg*u) C(umid + umid)

    // Fractions
    C(f*10 == 1) C(f == 0.1) C(f == 0.1f) C(d == 0.1) C(f + d) C(f*i) C(i/2.0f) C(d*3) C(-f) C(-dneg)
    C(nan == nan) C(nan != nan) C(nan < 1) C(nan >= 1) C(1 > nan) C(!nan) C(!d) C(!0.0) C(!dneg)
    C(d && 1) C(u/2.0) C(big*1.0) C(big*1.0f) C(lneg*1.0f) C(umax + 0.5f) C(neg*f) C(f < d) C(1/3.0f)
    C(fneg <= dneg) C(fneg > -3) C(d ? 1 : 2) C(zero ? 1 : 2.5) C(i ? 1 : 2.5) C(1/d) C(dbig > big)

    // Casts
    C((unsigned)-1) C((int)dneg) C((int)-1.75) C((u8)300) C((signed char)200) C((short)70000)
    C((unsigned short)neg) C((u64)dbig) C((long long)9.1e18) C((long long)-9.1e18) C((float)0.1)
    C((double)f) C((int)3.99f) C((char)-61 == chn) C((bool)0.5) C((bool)256) C((bool)zero) C((u64)neg)
    C((u32)neg) C((u8)neg) C((u32)-1) C((u32)~3) C((u8)*str) C((u32)+1.5) C((f32).5) C((u32)!i)
    C((int)umax) C((long)neg) C((unsigned long)neg) C((long long)umax) C((long long)(int)umax)
    C((enum Color)1) C((float)umax) C((float)big) C((int)(char)200) C((u32)i - 8) C((int)u - 5)
    C((unsigned)neg/2) C((unsigned long)p == (unsigned long)&arr[1]) C((double)1/3) C((int)-0.5)

    // Literals
    C(0755) C(0x1f) C(0X1F) C(0xffffffff) C(0x7fffffff) C(0x80000000) C(2147483647) C(2147483648)
    C(4294967296) C(0b101) C(1'000'000) C(12u) C(12l) C(12ul) C(12LU) C(12ll) C(12ull) C(00) C(0)
    C(0xffffffffffffffff) C(0x7fffffffffffffff) C(037777777777) C(0777777777777777777777) C(1u - 2)
    C(1.5f*2) C(1e3) C(1.5e-3) C(1.e2) C(.5) C(.5e1f) C(1E+2) C(08.5) C(0.1f) C(0.1) C(1.f) C(2.)
    C('a') C('\a') C('\b') C('\t') C('\n') C('\v') C('\f') C('\r') C('\1') C('\033') C('\xff')
    C('\377') C('\0') C('\'') C('"') C('\\') C('\?') C('\xc3' == chn) C(ch == 'A') C(L'x') C(L'\xff')
    C(u'\u00e9') C(U'\U0001f600') C("\101bc"[0]) C("ab"[2]) C("a\"b"[1]) C("a\x42"[1]) C("\xc3"[0])

    // Sizes
    C(sizeof(i)) C(sizeof i) C(sizeof(i + 1)) C(sizeof(ch)) C(sizeof(ch + 1)) C(sizeof(arr))
    C(sizeof(arr)/sizeof(arr[0])) C(sizeof(arr)/sizeof(*arr)) C(sizeof(grid)) C(sizeof(grid[0]))
    C(sizeof(*grid)) C(sizeof(**grid)) C(sizeof(&arr)) C(sizeof(&grid[0])) C(sizeof(cube[0]))
    C(sizeof("abc")) C(sizeof(struct Pt)) C(sizeof(pts)) C(sizeof(*pp)) C(sizeof(np->x)) C(sizeof(*np))
    C(sizeof(node)) C(sizeof(struct node)) C(sizeof(*node)) C(sizeof(Entry)) C(sizeof(long double))
    C(sizeof(u64)) C(sizeof(int *)) C(sizeof(i) > -1) C(sizeof(int)*2) C(sizeof(bits)) C(sizeof(f*d))
    C(sizeof(1.0f)) C(sizeof(void *)) C(sizeof(long)) C(sizeof(buf)) C(-sizeof(i)) C(sizeof(int)/3)

    // Pointers and members
    C(*p) C(*p + 1) C(*(p + 1)) C(p[1]) C(p[-1]) C(q - p) C(p - q) C(&arr[2] - p) C(p < q) C(p >= q)
    C(p == arr + 1) C(p != q) C(!p) C(!np) C(p && 1) C(np || 0) C(vp == arr) C(!nofn) C(nofn == 0)
    C(fn != 0) C(*ppi == p) C(**ppi) C(*&i) C(p ? *p : 0) C(np ? np->x : -1) C(np == 0) C(p > arr)
    C(grid[1][2]) C(*(*(grid + 1) + 2)) C((*row)[2]) C(row[1][3]) C((*(grid + 1))[3]) C(**(grid + 1))
    C(cube[1] - cube[0]) C(&grid[2] - &grid[0]) C(&cube[1][2][3] - &cube[0][0][0]) C(row - grid)
    C(cube[1][2][3]) C(*(cube[1][2] + 3)) C((char *)&pts[2] - (char *)pts) C(pts[2].x) C((pts + 1)->y)
    C((*(pts + 2)).y) C(pp->y) C((*pp).x) C((&pt)->x) C(&pts[3] - pts) C(list->next->value)
    C(list->next->next == 0) C(((struct Node *)vn)->value) C(((struct Node *)vn)->next->value)
    C(((struct node *)&lower)->value) C(((Entry *)&e)->v) C(((Entry *)pe)->name[1]) C(node->value)
    C(*(u8 *)&i) C(((u8 *)arr)[4]) C(*(short *)&neg) C(str[1]) C(*str) C(*(str + 4)) C(buf[0] == 'h')
    C(&buf[16] - buf) C(&buf[5] - &buf[0]) C(str + 1 > str) C(un.i) C(un.f) C(*(float *)&un.i)
    P(p) P(p + 1) P(p - 1) P(2 + p) P(arr) P(&arr[1]) P(&arr[6]) P(grid + 1) P(&grid[1]) P(*(grid + 1))
    P(grid[2] + 1) P(vp) P(&pts[1].y) P((char *)p + 1) P(&p) P(&*p) P(str + 1) P(np) P(&pp->y)
    P((void *)0) P(&cube[1][1]) P(cube[1] + 2) P(&row[1]) P((u8 *)neg)

    stop(1);
    return n + i + neg + zero + (imin < imax) + (int)(u + umax + umid + ul + big + nine) +
           (int)(li + l + lneg + (lmin < 0)) + sc + uc + s + us + ch + chn + (dbig > nan) +
           (int)(f + fneg + d + dneg) + color + sign + state + bits.a + pp->x + pts[0].x +
           list->value + node->value + pe->v + *p + *q + **ppi + (*row)[0] + grid[0][0] +
           cube[0][0][0] + (vp == vn) + str[0] + buf[0] + fn(1) + (nofn != 0) + un.i +
           (np != 0) + n1.value + lower.value + item.a + FEW;
}
