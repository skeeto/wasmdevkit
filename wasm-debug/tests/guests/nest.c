// Calls within calls, for steps that something comes in the way of.
#define EXPORT(n) __attribute__((export_name(#n)))
#define NOINLINE  __attribute__((noinline))

static volatile int sink;

NOINLINE static int leaf(int x)
{
    sink = x;
    return x*31 + 7;
}

NOINLINE static int mid(int x)
{
    return leaf(x) ^ 1;
}

NOINLINE static int rare(int x)
{
    sink = x;
    return x + 1;
}

NOINLINE static int work(int n)
{
    int t = 0;
    for (int i = 0; i < n; i++) {
        t += mid(i);
    }
    return t;
}

EXPORT(two) int two(int n)
{
    int a = work(n);
    int b = work(n + 1);
    if (a == 12345678) {
        a = rare(b);
    }
    return a ^ b;
}
