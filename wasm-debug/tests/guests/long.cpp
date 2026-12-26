#include <cstdio>
volatile int stop;
static int leaf(int n)
{
    int r = n ^ stop;
    return r;
}
static int work(int n)
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        r += leaf(i);
    }
    return r;
}
int main()
{
    int n = 0;
    for (int k = 0; k < 40; k++) {
        n += work(1000000);
        n ^= k;
    }
    printf("n = %d\n", n);
}
