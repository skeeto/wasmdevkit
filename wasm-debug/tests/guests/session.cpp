// A guest for the scripted sessions, whose tests know its lines by number.
#include <cstdio>
#include <stdexcept>

struct Vec { int x, y; };

static volatile int stop, turns;

static inline int scale(int n, int by)
{
    int r = n * by;
    return r;
}

static inline int mix(Vec v)
{
    int a = scale(v.x, 3);
    int b = scale(v.y, 5);
    return a ^ b;
}

__attribute((noinline)) static int check(int n)
{
    if (n > 100) {
        throw std::out_of_range("too far");
    }
    return n / 2;
}

__attribute((noinline)) static int guarded(int n)
{
    int r = 0;
    try {
        r = check(n);
    } catch (std::out_of_range &) {
        r = -n;
    }
    return r;
}

__attribute((noinline)) static int work(int n)
{
    int sum = 0;
    for (int i = 0; i < n && !stop; i++) {
        sum += mix({i, sum & 7});
        turns++;
    }
    return sum;
}

int main(int argc, char **)
{
    volatile int limit = 7;
    int sum = 0;
    for (int i = 0; i < limit; i++) {
        sum += mix({i, 1});
    }
    printf("limit %d, sum %d\n", limit, sum);
    int g = guarded(8);
    g += guarded(800);
    printf("guarded %d\n", g);
    int n = 0;
    if (scanf("%d", &n) != 1) {
        return 2;
    }
    int w = work(n);
    printf("work %d\n", w);
    if (argc > 1) {
        check(n);
    }
    return 0;
}
