// checked.h: expressions, each kept with what clang has it come to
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
