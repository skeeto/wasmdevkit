// A library's function that calls two of the program's own, one after the
// other: a step out of the first goes past the second.
#include <cstdio>
#include <numeric>

__attribute((noinline)) static int times(int a, int b)
{
    int r = a * b;
    return r;
}

__attribute((noinline)) static int plus(int a, int b)
{
    int r = a + b;
    return r;
}

int main()
{
    int a[] = {1, 2, 3, 4};
    int b[] = {5, 6, 7, 8};
    int r = std::inner_product(a, a + 4, b, 0, plus, times);
    printf("%d\n", r);
    return r != 70;
}
