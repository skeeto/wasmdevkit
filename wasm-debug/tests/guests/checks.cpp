// checks: something undefined for each number that it's given, for a sanitizer
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum Letter : unsigned char { A, B, C };

struct Point {
    int x;
    int a[4];
};

[[gnu::noinline]] static int noreturn(int n)
{
    if (n > 100) return 1;
}

[[gnu::noinline]] static int run(int k, volatile int n, volatile unsigned u)
{
    int a[8] = {};
    switch (k) {
    case  0: return 2147483647 + n;
    case  1: return -2147483647 - 1 - n;
    case  2: return 2147483647 * (n+1);
    case  3: return 1 / (n-1);
    case  4: return 1 << (n+40);
    case  5: return a[n+7];
    case  6: { Point *p = (Point *)(intptr_t)(n-1); return p->x; }
    case  7: { bool b; char c = (char)(n+4); memcpy(&b, &c, 1); return b; }
    case  8: { Letter l; char c = (char)(n+4); memcpy(&l, &c, 1); return l==B; }
    case  9: { double d = 1e30*n; return (int)d; }
    case 10: { int *p = (int *)((char *)a + n); return *p; }
    case 11: { int m = -2147483647 - n; return m / -1; }
    case 12: { int m = -2147483647 - n; return -m; }
    case 13: { Point p = {}; return p.a[n+5]; }
    case 14: { int v[n-3]; return v[0]; }
    case 15: { char *p = (char *)a; return *(p + (uintptr_t)-1*u - (uintptr_t)0xf0000000u); }
    case 16: return noreturn(n);
    case 17: __builtin_unreachable();
    }
    return 0;
}

int main(int argc, char **argv)
{
    return run(argc>1 ? atoi(argv[1]) : 0, argc-1, (unsigned)argc-1);
}
