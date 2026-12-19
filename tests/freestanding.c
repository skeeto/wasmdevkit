// Freestanding module with no libc: 128-bit integer and long double math
// need compiler-rt, and the struct copy needs bulk memory.
typedef unsigned long long u64;

__attribute__((export_name("mulhi")))
u64 mulhi(u64 a, u64 b)
{
    return (u64)(((unsigned __int128)a * b) >> 64);
}

__attribute__((export_name("quot")))
long long quot(long long a, long long b)
{
    long double x = a;
    return (long long)(x / b);
}

static struct { signed char buf[256]; } src, dst;

__attribute__((export_name("copy")))
int copy(int n)
{
    for (int i = 0; i < 256; i++) {
        src.buf[i] = (signed char)(i * n);
    }
    dst = src;
    int sum = 0;
    for (int i = 0; i < 256; i++) {
        sum += dst.buf[i];
    }
    return sum;
}
