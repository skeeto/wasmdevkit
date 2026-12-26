// A guest for the stepping driver: line numbers matter.
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

struct Vec { int x, y; };

static int counter;

static inline int square(int n)
{
    int r = n * n;
    return r;
}

static inline int sumsq(Vec v)
{
    int a = square(v.x);
    int b = square(v.y);
    return a + b;
}

__attribute((noinline)) static int twice(int n)
{
    counter++;
    return n + n;
}

__attribute((noinline)) static int fact(int n)
{
    if (n < 2) {
        return 1;
    }
    return n * fact(n - 1);
}

__attribute((noinline)) static int risky(int n)
{
    if (n > 2) {
        throw std::runtime_error("too big");
    }
    return n;
}

__attribute((noinline)) static int guard(int n)
{
    int r = 0;
    try {
        r = risky(n);
        r += 100;
    } catch (std::exception &e) {
        r = -1;
    }
    return r;
}

static bool descending(int a, int b)
{
    return a > b;
}

int main(int argc, char **)
{
    Vec v = {argc + 2, argc + 3};
    int s = sumsq(v);
    int t = twice(s) + twice(s + 1);
    int f = fact(4);
    for (int i = 0; i < 2; i++) {
        t += twice(i);
    }
    int g = guard(1);
    g += guard(3);
    std::vector<int> list = {3, 1, 2};
    std::sort(list.begin(), list.end(), descending);
    std::string text = "hi";
    text += "!";
    printf("%d %d %d %d %d %s\n", s, t, f, g, list[0], text.c_str());
    return 0;
}
