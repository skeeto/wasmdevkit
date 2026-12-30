// quad_test.cpp: Quad, by what a compiler's own 128-bit float does
//
// Where there is one, the results of many pairs of numbers have to be the
// same, bit for bit. Elsewhere a hash of its results stands for them. To
// have new ones, print them where there is one.
//
// This is free and unencumbered software released into the public domain.

#if __LDBL_MANT_DIG__==113 || defined(__SIZEOF_FLOAT128__)
enum : i32 { QUADNATIVE = 1 };
#else
enum : i32 { QUADNATIVE = 0 };
#endif

enum : i32 { QUADOPS = 15 };

static u128 quadbits(f128 f)
{
    u128 u = 0;
    copybytes(&u, &f, 16);
    return u;
}

static f128 quadfrom(u128 u)
{
    f128 f = 0;
    copybytes(&f, &u, 16);
    return f;
}

static u128 quadone(u128 u, FloatIs is)  // any NaN is as good as another
{
    return floatparts(is, u).kind==PARTS_NAN ? 1 : u;
}

// One result, by a type's own operators.
template<typename T>
static u128 quadresult(i32 op, T x, T y, u128 u)
{
    T   r = {};
    f32 f = 0;
    f64 d = 0;
    copybytes(&f, &u, 4);
    copybytes(&d, &u, 8);
    switch (op) {
    case  0: r = x + y;             break;
    case  1: r = x - y;             break;
    case  2: r = x * y;             break;
    case  3: r = x / y;             break;
    case  4: r = -x;                break;
    case  5: r = (T)(i128)u;        break;
    case  6: r = (T)u;              break;
    case  7: r = (T)f;              break;
    case  8: r = (T)d;              break;
    case  9: r = (T)(i32)u;         break;
    case 10: f = (f32)x; return quadone(__builtin_bit_cast(u32, f), binary32());
    case 11: d = (f64)x; return quadone(__builtin_bit_cast(u64, d), binary64());
    case 12: return x>-1 && x<(T)((u128)1<<127)*2 ? (u128)x : 0;
    case 13: return x>=-(T)((u128)1<<127) && x<(T)((u128)1<<127) ? (u128)(i128)x : 0;
    case 14: return (u128)((x<y) | (x<=y)<<1 | (x>y)<<2 | (x>=y)<<3 | (x==y)<<4 | (x!=y)<<5);
    }
    u128 bits = 0;
    copybytes(&bits, &r, 16);
    return quadone(bits, binary128());
}

static u64 quadrandom(u64 *rng)
{
    *rng = *rng*0x3243f6a8885a308d + 1;
    return *rng ^ *rng>>32;
}

// Its bits, of a kind that is likely to go wrong.
static u128 quadpick(u64 *rng, u128 other)
{
    u64  how  = quadrandom(rng)>>8;
    u128 u    = (u128)quadrandom(rng)<<64 | quadrandom(rng);
    u128 frac = ((u128)1<<112) - 1;
    i32  exp  = (i32)(other>>112) & 0x7fff;
    i32  near = (i32)(how>>16 & 255) - 128;
    switch (how>>4 & 3) {       // few bits, at one end or both
    case 0: u &= ~(frac>>(how>>32&127)); break;
    case 1: u |= frac>>(how>>32&127);    break;
    }
    switch (how & 15) {
    case 0: return u & (u128)1<<127;                            // a zero
    case 1: return u & ((u128)1<<127 | frac);                   // not normal
    case 2: return (u & ((u128)1<<127)) | (u128)0x7fff<<112;    // infinite
    case 3: return u | (u128)0x7fff<<112;                       // NaN, most likely
    case 4: return other ^ (u & ((u128)1<<127 | 1));            // the same, or nearly
    case 5: exp = (i32)(how>>8 & 255); break;                   // small, or large
    case 6: exp = 0x7ffe - (i32)(how>>8 & 255); break;
    case 7: exp = 16383 + near; break;                          // an integer, perhaps
    case 8: exp = 16383 - 1100 + (i32)(how>>8 & 255); break;    // about f64's least
    case 9: exp = 16383 + 1023 + near/32; break;                //   and most,
    case 10: exp = 16383 - 160 + (i32)(how>>8 & 63); break;     //   and f32's
    case 11: exp = 16383 + 127 + near/32; break;
    case 12: return u;
    default: exp = exp+near>0 && exp+near<0x7fff ? exp+near : exp; break;
    }
    return (u & ((u128)1<<127 | frac)) | (u128)exp<<112;
}

static void test_quad(Test *t)
{
    static char const *names[QUADOPS] = {
        "+", "-", "*", "/", "negated", "of i128", "of u128", "of f32", "of f64", "of i32",
        "as f32", "as f64", "as u128", "as i128", "compared",
    };
    static u64 const wants[QUADOPS] = {
        0x4351e27ef73457a9, 0xa44c19930ff8403e, 0x1b3c5cc0a28dcefd,
        0x4eec1df8701db0ba, 0xa4c44c8adea11580, 0x18c121f0aa2ee894,
        0xa94a5d657fe8653d, 0x5f694d3c5dbc0792, 0x75f5ada291ca8f28,
        0xaef94196f44a97fb, 0xf79ee95ffda62bff, 0x81256cfc4d280a73,
        0xb66f4e79f9e0d087, 0xa0e85dc79062dcbf, 0x350c7dfe24721f33,
    };
    for (i32 op = 0; op < QUADOPS; op++) {
        u64 rng  = 1;
        u64 hash = 0;
        i32 bad  = 0;
        for (i32 i = 0; i < 100000; i++) {
            u128 u    = quadpick(&rng, 0);
            u128 v    = quadpick(&rng, u);
            u128 got  = quadresult(op, quadof(u), quadof(v), u);
            u128 want = QUADNATIVE ? quadresult(op, quadfrom(u), quadfrom(v), u) : got;
            if (got!=want && !bad++) {
                u128 all[] = {u, v, got, want};
                for (i32 k = 0; k < 4; k++) {
                    printf("    %s%016llx%016llx\n", k==2 ? "got " : k==3 ? "want" : "    ",
                           (unsigned long long)(all[k]>>64), (unsigned long long)all[k]);
                }
            }
            hash = (hash ^ (u64)want)*1111111111111111111;
            hash = (hash ^ hash>>32 ^ (u64)(want>>64))*1111111111111111111;
        }
        Arena a = t->perm;
        Str   name = concat(&a, "quad ", strof(names[op]));
        expect(t, name, istr(&a, bad), "0");
        t->run++;
        if (hash != wants[op]) {
            t->failed++;
            fprintf(stderr, "FAIL: quad %s: 0x%016llx\n", names[op], (unsigned long long)hash);
        }
    }
}
