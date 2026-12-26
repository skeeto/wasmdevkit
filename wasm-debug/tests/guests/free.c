// Freestanding exports of each type, state kept between calls, imports.
#define EXPORT(n) __attribute__((export_name(#n)))
#define IMPORT(n) __attribute__((import_module("env"), import_name(#n)))
typedef long long          i64;
typedef unsigned long long u64;
typedef __typeof__(sizeof(0)) uz;

EXPORT(addi32) int    addi32(int a, int b)       { return a + b; }
EXPORT(addi64) i64    addi64(i64 a, i64 b)       { return a + b; }
EXPORT(mulf32) float  mulf32(float a, float b)   { return a * b; }
EXPORT(divf64) double divf64(double a, double b) { return a / b; }
EXPORT(mixed)  double mixed(int a, i64 b, float c, double d)
{
    return a + (double)b + c + d;
}

static int counter;
EXPORT(count) int count(int n) { return counter += n; }

EXPORT(fail) int fail(int a) { return 100 / a; }

EXPORT(spin) void spin(void)
{
    for (volatile unsigned i = 0;; i++) {}
}

IMPORT(ask)  int  ask(int question);
IMPORT(note) void note(char *msg, uz len);
EXPORT(useask) int useask(int x)
{
    note("asking", 6);
    int r = ask(x);
    return r + x;
}

EXPORT(sizeofptr) int sizeofptr(void) { return (int)sizeof(void *); }

// Store and load through addresses beyond those there were at the start
EXPORT(poke) u64 poke(u64 pages)
{
    uz old = __builtin_wasm_memory_grow(0, (uz)pages);
    if (old == (uz)-1) {
        return 0;
    }
    uz   last = ((old + (uz)pages) << 16) - 1;
    volatile unsigned char *p = (unsigned char *)last;
    *p = 0xa5;
    return *p == 0xa5 ? (u64)last : 0;
}
