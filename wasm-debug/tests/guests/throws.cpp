// Throws that pass the program's own frames on their way to a handler.
#include <cstdio>

struct Count { int *n; ~Count() { ++*n; } };

static int cleanups;

__attribute((noinline)) static int thrower(int n)
{
    if (n) {
        throw n;
    }
    return 1;
}

__attribute((noinline)) static int middle(int n)
{
    Count c = {&cleanups};
    int r = thrower(n);
    return r + 1;
}

__attribute((noinline)) static int bare(int n)
{
    int r = thrower(n);
    return r + 1;
}

__attribute((noinline)) static int outer(int n, int (*f)(int))
{
    int r = 0;
    try {
        r = f(n);
    } catch (int e) {
        r = e;
    }
    return r;
}

int main()
{
    int r = outer(0, middle);
    r += outer(5, middle);
    r += outer(7, bare);
    printf("%d %d\n", r, cleanups);
    return 0;
}
