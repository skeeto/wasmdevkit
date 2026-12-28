// wide: numbers of more than 64 bits, and of odd widths, in C and C++ (checked.h)
#include "checked.h"

typedef __int128          i128;
typedef unsigned __int128 u128;
typedef long double       f128;

// Both halves of a wide integer, its size, and whether it has a sign. And
// for a fraction what a double has of it, with what that lacks.
#define W(...)  C((u64)(__VA_ARGS__)) C((u64)((i128)(__VA_ARGS__) >> 64))  \
                C(sizeof(__VA_ARGS__)) C(0*(__VA_ARGS__) - 1 < 0)
#define Q(...)  C((double)(__VA_ARGS__)) C(sizeof(__VA_ARGS__))            \
                C((double)((__VA_ARGS__) - (double)(__VA_ARGS__)))

enum Small   { S_A, S_B = 5 };
enum Signed  { N_A = -3, N_B = 7 };
enum Top     { T_A = 1, T_B = 0xfffffff0 };
enum Long    { L_A = 0x123456789ab, L_B };
enum LongNeg { M_A = -1, M_B = 0x80000000 };
enum Most    { U_A = 1, U_B = 0xffffffffffffffff };
enum Byte   : unsigned char      { B_A = 200 };
enum Uint   : unsigned           { I_A = 1, I_B = 0x80000000 };
enum Fixed  : unsigned long long { F_A = 1, F_B = 1ull << 63 };
enum Bytes  : long long          { KB = 1024, GB = 3221225472 };

struct Holds {
    i128 wide;
    f128 quad;
    i128 part : 100;
    u128 rest : 28;
    enum Fixed fixed;
};

__attribute((noinline)) static void integers(int n)
{
    i128 wa = (i128)0x0123456789abcdef << 64 | 0xfedcba9876543210, wb = -5;
    i128 wmin = (i128)((u128)1 << 127), wmax = ~wmin;
    u128 xa = ~(u128)0, xb = 3, xc = (u128)1 << 64;
    int  i = 7, neg = -2;
    unsigned u = 0xfffffff0;
    long long ll = -5000000000;
    u64  ull = 0xfffffffffffffff0;
    long l = -9;
    float f = 2.5f;
    double d = -1e30;
    struct Holds h = {wa, 0.1L, -77, 99, F_B}, *ph = &h;

    W(wa) W(wb) W(wmin) W(wmax) W(xa) W(xb) W(xc) W(-wa) W(~wa) W(-xb) W(~xb) W(+wb) C(!wa) C(!(wa - wa))
    W(wa + wb) W(wa - i) W(wb*wa) W(wa/1000000007) W(wa % 1000000007) W(wb/2) W(wb % 3) W(wa/wb) W(wa % wb)
    W(wmin/2) W(wmin % 7) W(wmax - neg - 3) W(wmin + 1) W(xa + xb) W(xa*xa) W(xa/xb) W(xa % 10) W(xc/7) W(xb - 4)
    W(wb + xb) W(wb*xb) W(wb/xc) W(xa/wb) W(wa + ull) W(wb + ull) W(wb + u) W(neg + xb) W(xc + neg) W(ll*wb)
    W(wa << 3) W(wa >> 68) W(wb >> 100) W(wmin >> 127) W(xa >> 100) W(xa << 100) W(xb << 126) W(i << xb) W(1 << wb + 6)
    W(wa & 0xff) W(wa | xc) W(wa ^ wb) W(xa ^ wa) W(xa & ull) W(wb & u) W(wb | i)
    C(wa > wb) C(wb < 0) C(wb < xb) C(xb > neg) C(wa == wa) C(wmin < wmax) C(xa == -1) C(xa > wmax) C(xc > ull)
    C(wb == -5) C(wb == ull) C(wa && xb) C(xc - xc || 0) C(wa ? 1 : 2) C((int)wa) C((u8)xa) C((unsigned)wb)
    C((long long)wb) C((u64)xc) C((bool)xc) C((short)wa) W((i128)u) W((i128)neg) W((u128)neg) W((i128)ull)
    W((u128)ll) W((i128)f) W((i128)d) W((u128)1e30) W((i128)-2.9) W(i ? wa : xb) W(i ? neg : xb) W(i ? wb : ull)
    C(wa*1.0) C(wb*f) C((double)wa) C((float)xa) C((double)wmin) C(xc/2.0) C(wb < 0.5) C(wa == (double)wa)
    C(sizeof(wa)) C(sizeof(wa + i)) C(sizeof(wa > wb)) C(sizeof(i128)) C(alignof(i128) > 7) C(sizeof(wa*f))
    W(h.wide) W(ph->wide + 1) W(+h.part) W(+h.rest) W(h.part*2) W(h.rest - 100) C(h.fixed == F_B) P(&h.wide)
    W(*(i128 *)&h.wide) W(-(i128)ull*ull) W((i128)1 << 100) W((u128)-1 >> 1) W(l + wb) W(~(u128)l)
    stop(1);
    __asm volatile ("" :: "r"(n), "r"(&l), "r"(&h) : "memory");
}

__attribute((noinline)) static void fractions(int n)
{
    f128   qa = 0.1L, qb = -1e300L, qc = 1.0L/3, big = 1e4000L, tiny = 1e-4000L, least = 0x1p-16480L;
    f128   zero = 0, minus = -0.0L, inf = __builtin_infl(), nan = __builtin_nanl("");
    double d = 0.1, dinf = __builtin_inf();
    float  f = 0.1f;
    int    i = 5;
    u64    ull = 0xffffffffffffffff;
    i128   wa = (i128)0x0123456789abcdef << 64 | 0xfedcba9876543210;
    Q(qa) Q(qb) Q(qc) Q(-qa) Q(+qc) Q(qa + qc) Q(qa - d) Q(qa*qb) Q(qa/qc) Q(qc*3) Q(qa + i) Q(ull + qc) Q(wa*qa)
    Q((f128)wa) Q((f128)ull) Q((f128)d) Q(0.1L) Q(1e-3L*f) Q(i ? qa : i) Q(i ? d : qa) Q(tiny*1e4000L) Q(big/1e3999L)
    Q(0x1.8p3L) Q(3.14159265358979323846264338327950288L) Q(1e20L + 1) Q(qa*qa - 0.01L)
    C(qa == d) C(qa == 0.1L) C(qa < d) C(qa > f) C(qc*3 == 1) C(big > d) C(big > ull) C(big == big) C(big > dinf)
    C(big < dinf) C(big < inf) C(inf == dinf) C(tiny == 0) C(tiny > 0) C(!tiny) C(tiny && 1) C(tiny < i)
    C(least > 0) C(least < tiny) C(zero == minus) C(!zero) C(!minus) C(nan == nan) C(nan != nan) C(!nan)
    C(nan < 1) C(big <= nan) C((int)(qa*100)) C((float)qa) C((double)qa) C((u64)1e19L) C((bool)tiny) C((bool)zero)
    C((long long)qc) W((i128)(qa*1e30L)) W((i128)1e37L) C(sizeof(qa)) C(sizeof(qa + 1)) C(sizeof(qa > 1))
    C(sizeof(0.1L)) C(sizeof(f128)) C(qa ? 1 : 2) C(0x1p-3) C(0x1.8p3) C(0x.8p1f) C(0X1P4) C(0x1p-3 == 0.125)
    stop(2);
    __asm volatile ("" :: "r"(n) : "memory");
}

__attribute((noinline)) static void odd(int n)
{
    _BitInt(37)            ba = -68719476735;
    unsigned _BitInt(5)    bb = 29;
    _BitInt(70)            bc = (_BitInt(70))1 << 67;
    unsigned _BitInt(100)  bd = ~(unsigned _BitInt(100))0;
    _BitInt(32)            be = -7;
    unsigned _BitInt(64)   bf = 0xfffffffffffffff0;
    _BitInt(2)             bg = -2;
    int      i = 7, neg = -2;
    unsigned u = 5;
    short    s = 300;
    W(ba) W(bb) W(bc) W(bd) W(be) W(bf) W(bg) W(-ba) W(-bb) W(~bb) W(~bg) C(!bg) W(bb + bb) W(bb*bb) W(bb - 30)
    W(bb + 1) W(bb + u) W(bb + s) W(ba + 1) W(ba - 100) W(ba*2ll) W(ba/3) W(ba % 1000) W(bc + ba) W(bc*4) W(bc/7)
    W(bd + 1) W(bd/3) W(bd % 1000) W(bd + bc) W(bd*bd) W(be + i) W(be + u) W(be*be) W(be >> 1) W(be + bf) W(bf + 17)
    W(bf + i) W(bg - 1) W(bg + bb) W(bb << 2) W(bb >> 1) W(bb << i % 4) W(ba >> 36) W(ba << 1 >> 1) W(1 << bb)
    W(bb & 7) W(bb | ba) W(bd ^ bc) W(bg ? bb : 1) W(bg ? bb : bb) W((i128)bd) W((i128)bc + 1) W((unsigned)ba)
    C(ba < 0) C(bb > neg) C(bb == 29) C(be < u) C(be < bb) C(bg == -2) C(bd > bc) C(bf > neg) C((int)ba) C((u8)bd)
    C((double)bd) C((float)bc) C(bb*0.5) C(ba*1.0f) C((bool)bb) C(sizeof(ba)) C(sizeof(bb)) C(sizeof(bd)) C(sizeof(bb + bb))
    C(sizeof(bb + 1)) C(sizeof(bc)) C(bb && bg) C(bb - 29 || 0)
    stop(3);
    __asm volatile ("" :: "r"(n) : "memory");
}

__attribute((noinline)) static void enums(int n)
{
    enum Small   sa = S_B;
    enum Signed  na = N_A;
    enum Top     ta = T_B;
    enum Long    la = L_B;
    enum LongNeg ma = M_B;
    enum Most    ua = U_B;
    enum Byte    by = B_A;
    enum Uint    ia = I_A;
    enum Fixed   fa = F_B;
    enum Bytes   gb = GB;
    int          i = 1;
    u64          all = 0xffffffffffffffff;
    long long    three = 3221225472;
    C(S_A) C(S_B) C(N_A) C(N_B) C(T_B) C(L_A) C(L_B) C(M_A) C(M_B) C(U_A) C(U_B) C(B_A) C(I_A) C(I_B) C(F_A) C(F_B)
    C(KB) C(GB) C(na) C(ta) C(la) C(ma) C(ua) C(by) C(fa) C(gb) C(ia)
    C(N_A - 1) C(T_B + 16) C(L_A - 1) C(L_A << 8) C(M_B - 1) C(U_B/2) C(U_B > 0) C(B_A + 100) C(I_A - 2) C(I_B - 1)
    C(F_A << 40) C(F_A - 2) C(F_B >> 60) C(~F_B) C(KB << 30) C(KB*GB) C(GB/1024) C(GB > 0)
    C(na - 5) C(ta + 16) C(la - 1) C(la == L_B) C(ma == M_B) C(ma < 0) C(ua == U_B) C(ua - 1) C(by + 100) C(ia - 2)
    C(fa == F_B) C(fa/2) C(gb == GB) C(three == GB) C(three >= gb) C(all == U_B) C(all > F_B) C(i < I_B) C(na < i)
    C(ta > i) C(i ? GB : 0) C(i ? F_A : -1) C((enum Small)5 == S_B) C((enum Signed)-3) C((enum Fixed)1 << 40)
    C(sizeof(L_A)) C(sizeof(F_A)) C(sizeof(KB)) C(sizeof(by)) C(sizeof(fa)) C(sizeof(enum Byte)) C(sizeof(enum Long))
    stop(4);
    __asm volatile ("" :: "r"(n), "r"(&sa) : "memory");
}

#ifdef __cplusplus
extern "C"
#endif
__attribute((export_name("run"))) int run(int n)
{
    integers(n);
    fractions(n);
    odd(n);
    enums(n);
    return n;
}
