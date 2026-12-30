// quad.cpp: f128, which is what Wasm's long double is
//
// It's IEEE's binary128. Some compilers have it as their own long double, as
// for arm64 Linux, and some as __float128, but Apple's have none. For them
// it's Quad, by integers alone, with no more than what the debugger needs.
//
// This is free and unencumbered software released into the public domain.

typedef __int128          i128;
typedef unsigned __int128 u128;


// Numbers of any such format, as integers

enum : i32 { PARTS_FINITE, PARTS_INF, PARTS_NAN };

struct FloatIs {
    i32 frac;       // bits of its fraction
    i32 exp;        //   and of its exponent
};

static FloatIs binary32()  { return {23, 8}; }
static FloatIs binary64()  { return {52, 11}; }
static FloatIs binary128() { return {112, 15}; }

struct FloatParts {
    b32  sign;
    i32  kind;      // PARTS_*
    i32  exp;       // finite: it's sig * 2^exp
    u128 sig;       // or a NaN's fraction
};

static FloatParts floatparts(FloatIs is, u128 u)
{
    i32        most = (1<<is.exp) - 1;
    i32        exp  = (i32)(u>>is.frac) & most;
    FloatParts r    = {};
    r.sign = (i32)(u>>(is.frac+is.exp)) & 1;
    r.sig  = u & (((u128)1<<is.frac) - 1);
    if (exp == most) {
        r.kind = r.sig ? PARTS_NAN : PARTS_INF;
        return r;
    }
    r.sig |= (u128)!!exp << is.frac;
    r.exp  = (exp ? exp : 1) - (most>>1) - is.frac;
    return r;
}

static i32 bitlen(u128 u)
{
    u64 hi = (u64)(u >> 64);
    u64 lo = (u64)u;
    return hi ? 128-__builtin_clzll(hi) : lo ? 64-__builtin_clzll(lo) : 0;
}

// The one nearest to sig * 2^exp, or of two the even one. With rest it's a
// little more than that, by less than sig's last bit.
static u128 floatpack(FloatIs is, b32 sign, i32 exp, u128 sig, b32 rest)
{
    i32  most = (1<<is.exp) - 1;
    i32  low  = 1 - (most>>1) - is.frac;    // the exponent of the last bit there is
    u128 r    = (u128)!!sign << (is.frac+is.exp);
    if (!sig) {
        return r;
    }
    i32 up = is.frac+3 - bitlen(sig);       // two bits more, to round by
    up  = exp-up<low-2 ? exp-low+2 : up;
    exp = exp - up + 2;
    if (up >= 0) {
        sig <<= up;
    } else if (up > -128) {
        rest |= !!(sig << (128+up));
        sig >>= -up;
    } else {
        rest = 1;
        sig  = 0;
    }
    i32 last = (i32)sig & 3;
    sig >>= 2;
    sig  += last>2 || (last==2 && (rest || (sig&1)));
    exp  -= low;                            // now one less than a normal one's
    if (exp >= most-1) {
        return r | (u128)most<<is.frac;
    }
    return r | (((u128)exp<<is.frac) + sig);  // whose top bit adds one, or none
}

// What isn't finite. A NaN is quiet, and keeps what there's room for.
static u128 floatodd(FloatIs is, FloatParts p, FloatIs was)
{
    i32  by   = is.frac - was.frac;
    u128 frac = p.kind==PARTS_INF ? 0 : by<0 ? p.sig>>-by : p.sig<<by;
    frac |= (u128)(p.kind==PARTS_NAN) << (is.frac-1);
    return (u128)p.sign<<(is.frac+is.exp) | (u128)((1<<is.exp)-1)<<is.frac | frac;
}

static u128 floatconvert(FloatIs is, FloatIs was, u128 u)
{
    FloatParts p = floatparts(was, u);
    return p.kind ? floatodd(is, p, was) : floatpack(is, p.sign, p.exp, p.sig, 0);
}


// The number

struct Quad {
    u128 u = 0;

    Quad() = default;
    Quad(i32 v)  : Quad((i128)v) {}
    Quad(i128 v) { u = floatpack(binary128(), v<0, 0, v<0 ? -(u128)v : (u128)v, 0); }
    Quad(u128 v) { u = floatpack(binary128(), 0, 0, v, 0); }
    Quad(f32 v)  { u = floatconvert(binary128(), binary32(), __builtin_bit_cast(u32, v)); }
    Quad(f64 v)  { u = floatconvert(binary128(), binary64(), __builtin_bit_cast(u64, v)); }

    explicit operator f32()
    {
        return __builtin_bit_cast(f32, (u32)floatconvert(binary32(), binary128(), u));
    }

    explicit operator f64()
    {
        return __builtin_bit_cast(f64, (u64)floatconvert(binary64(), binary128(), u));
    }

    explicit operator u128();
    explicit operator i128();
};

static FloatParts quadparts(Quad q)
{
    return floatparts(binary128(), q.u);
}

static Quad quadof(u128 u)
{
    Quad r;
    r.u = u;
    return r;
}

static Quad quadpack(b32 sign, i32 exp, u128 sig, b32 rest)
{
    return quadof(floatpack(binary128(), sign, exp, sig, rest));
}

static Quad quadodd(FloatParts p)
{
    return quadof(floatodd(binary128(), p, binary128()));
}

static Quad quadinf(b32 sign)
{
    return quadodd({sign, PARTS_INF, 0, 0});
}

static Quad quadnan()
{
    return quadodd({0, PARTS_NAN, 0, 0});
}

// Toward zero, and what is too large as the largest.
static u128 quadint(FloatParts p, u128 most)
{
    if (p.kind == PARTS_NAN) {
        return 0;
    } else if (p.kind==PARTS_INF || (p.sig && p.exp+bitlen(p.sig)>128)) {
        return most;
    }
    u128 r = p.exp>=0 ? p.sig<<(p.sig ? p.exp : 0) : p.exp>-128 ? p.sig>>-p.exp : 0;
    return r<most ? r : most;
}

Quad::operator u128()
{
    FloatParts p = quadparts(*this);
    return p.sign ? 0 : quadint(p, ~(u128)0);
}

Quad::operator i128()
{
    FloatParts p = quadparts(*this);
    u128       r = quadint(p, ((u128)1<<127) - !p.sign);
    return (i128)(p.sign ? -r : r);
}

static Quad operator-(Quad x)
{
    return quadof(x.u ^ (u128)1<<127);
}

static Quad operator+(Quad x, Quad y)
{
    if (x.u<<1 < y.u<<1) {  // the larger one first
        Quad t = x;
        x = y;
        y = t;
    }
    FloatParts a = quadparts(x);
    FloatParts b = quadparts(y);
    if (a.kind || b.kind) {
        b32 none = a.kind==PARTS_INF && b.kind==PARTS_INF && a.sign!=b.sign;
        return none ? quadnan() : quadodd(a);
    }
    a.sig <<= 14;           // which leaves a bit for the sum
    a.exp  -= 14;
    i32 by   = a.exp - b.exp;
    b32 rest = 0;
    if (by > 127) {
        rest  = !!b.sig;
        b.sig = 0;
    } else if (by > 0) {
        rest   = !!(b.sig << (128-by));
        b.sig >>= by;
    } else {
        b.sig <<= -by;
    }
    u128 sig = a.sign==b.sign ? a.sig+b.sig : a.sig-b.sig-(u128)rest;
    return quadpack(a.sign && (sig || b.sign), a.exp, sig, rest);
}

static Quad operator-(Quad x, Quad y)
{
    return x + (quadparts(y).kind==PARTS_NAN ? y : -y);
}

static Quad operator*(Quad x, Quad y)
{
    FloatParts a    = quadparts(x);
    FloatParts b    = quadparts(y);
    b32        sign = a.sign ^ b.sign;
    if (a.kind==PARTS_NAN || b.kind==PARTS_NAN) {
        return quadodd(a.kind==PARTS_NAN ? a : b);
    } else if (a.kind || b.kind) {
        return (a.kind || a.sig) && (b.kind || b.sig) ? quadinf(sign) : quadnan();
    }
    u64  a0 = (u64)a.sig, a1 = (u64)(a.sig >> 64);
    u64  b0 = (u64)b.sig, b1 = (u64)(b.sig >> 64);
    u128 lo = (u128)a0*b0;
    u128 m0 = (u128)a1*b0 + (u64)(lo >> 64);
    u128 m1 = (u128)a0*b1 + (u64)m0;
    u128 hi = (u128)a1*b1 + (u64)(m0 >> 64) + (u64)(m1 >> 64);
    lo = m1<<64 | (u64)lo;
    i32 len = bitlen(hi);
    if (!len) {
        return quadpack(sign, a.exp+b.exp, lo, 0);
    }
    return quadpack(sign, a.exp+b.exp+len, hi<<(128-len) | lo>>len, !!(lo<<(128-len)));
}

static Quad operator/(Quad x, Quad y)
{
    FloatParts a    = quadparts(x);
    FloatParts b    = quadparts(y);
    b32        sign = a.sign ^ b.sign;
    b32        a0   = !a.kind && !a.sig;
    b32        b0   = !b.kind && !b.sig;
    if (a.kind==PARTS_NAN || b.kind==PARTS_NAN) {
        return quadodd(a.kind==PARTS_NAN ? a : b);
    } else if ((a.kind && b.kind) || (a0 && b0)) {
        return quadnan();
    } else if (a.kind || b0) {
        return quadinf(sign);
    } else if (b.kind || a0) {
        return quadpack(sign, 0, 0, 0);
    }
    i32 ups[] = {113-bitlen(a.sig), 113-bitlen(b.sig)};
    a.sig <<= ups[0];
    b.sig <<= ups[1];
    u128 q = 0;             // of 117 bits, but for a 0 at the top perhaps
    for (i32 i = 0; i < 117; i++) {
        b32 bit = a.sig >= b.sig;
        a.sig = (a.sig - (bit ? b.sig : 0)) << 1;
        q     = q<<1 | (u128)bit;
    }
    return quadpack(sign, a.exp-ups[0] - (b.exp-ups[1]) - 116, q, !!a.sig);
}

static Quad &operator*=(Quad &x, Quad y) { return x = x * y; }
static Quad &operator/=(Quad &x, Quad y) { return x = x / y; }

static b32 quadnans(Quad x, Quad y)
{
    return quadparts(x).kind==PARTS_NAN || quadparts(y).kind==PARTS_NAN;
}

static i128 quadorder(Quad x)  // as the numbers are, both zeros the same
{
    i128 r = (i128)(x.u<<1 >> 1);
    return x.u>>127 ? -r : r;
}

static b32 operator<(Quad x, Quad y)  { return !quadnans(x, y) && quadorder(x)< quadorder(y); }
static b32 operator<=(Quad x, Quad y) { return !quadnans(x, y) && quadorder(x)<=quadorder(y); }
static b32 operator>(Quad x, Quad y)  { return y < x; }
static b32 operator>=(Quad x, Quad y) { return y <= x; }
static bool operator==(Quad x, Quad y)
{
    return !quadnans(x, y) && quadorder(x)==quadorder(y);
}

#if __LDBL_MANT_DIG__ == 113
typedef long double f128;
#elif defined(__SIZEOF_FLOAT128__)
typedef __float128  f128;
#else
typedef Quad        f128;
#endif
static_assert(sizeof(f128) == 16);
