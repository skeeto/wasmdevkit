// faults: a way to trap for each number that it's given
#include <assert.h>
#include <exception>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

typedef int Fn0(void);
typedef int Fn2(int, int);

static int seven() { return 7; }
static int add(int a, int b) { return a + b; }

[[gnu::noinline]] static int recurse(int n)
{
    volatile char big[1024];
    big[n&1023] = (char)n;
    return n ? recurse(n+1) + big[(n+1)&1023] : 0;
}

[[gnu::noinline]] static int small(int n)
{
    int r = n ? small(n+1) : 0;
    __asm__ volatile ("" : "+r"(r));
    return r ^ n;
}

struct Base {
    Base()  { call(); }
    void call() { virt(); }
    virtual void virt() = 0;
};

struct Derived : Base {
    void virt() override {}
};

struct Late {
    virtual void virt() = 0;
    [[gnu::noinline]] void call() { virt(); }  // the last thing that it does
    ~Late() { call(); }
};

struct Later : Late {
    void virt() override {}
};

[[gnu::noinline]] static int leaf(int n)       // whose frame isn't claimed
{
    volatile int a[24];
    for (int i = 0; i < 24; i++) {
        a[i] = n + i;
    }
    return a[n&15];
}

[[gnu::noinline]] static int leaves(int n)     // without end
{
    volatile int x = n;
    int r = leaf(n);
    r += leaves(n+1);
    return r + x;
}

int main(int argc, char **argv)
{
    int k = argc>1 ? atoi(argv[1]) : 0;
    volatile intptr_t n = argc - 2;     // 0
    volatile double  one = 1.0;
    Fn0 *volatile f0 = seven;
    Fn2 *volatile f2 = add;
    switch (k) {
    case  0: return *(int *)(n - 4);
    case  1: *(int *)(n - 4) = 1234;                                        break;
    case  2: return ((Fn2 *)f0)(1, 2);
    case  3: return ((Fn0 *)n)();
    case  4: return ((Fn0 *)(n + 5000))();
    case  5: return 1 / (int)n;
    case  6: return (int)(-2147483647-1-n) / (int)(n-1);
    case  7: return __builtin_wasm_trunc_s_i32_f64(one*1e30);
    case  8: return __builtin_wasm_trunc_s_i32_f64(__builtin_nan("")*one);
    case  9: return recurse(1);
    case 10: return small(1);
    case 11: assert(n == 1);                                                break;
    case 12: abort();
    case 13: __builtin_trap();
    case 14: return ((volatile int *)(n+65532))[(n+1)<<28];
    case 15: __builtin_memset((char *)n + 65536*100, 0, (size_t)(n+1)<<20); break;
    case 16: __builtin_memcpy((char *)n + 65536, (char *)n - 100, (size_t)(n+40)); break;
    case 17: __builtin_verbose_trap("My category", "my reason");
    case 18: std::terminate();
    case 19: { Derived d; }                                                 break;
    case 20: { std::vector<int> v(3); return v[(size_t)n+7]; }
    case 21: { short s; memcpy(&s, (char *)n - 1, 2); return s; }
    case 22: return *(volatile signed char *)(n - 1);
    case 23: *(volatile double *)(n - 8) = one;                             break;
    case 24: exit(3);
    case 25: { Later l; }                                                   break;
    case 26: return leaves(1);
    case 27: *(volatile char *)(n - 1) = (char)n;                           break;
    }
    printf("%d\n", f2(1, 2));
}
