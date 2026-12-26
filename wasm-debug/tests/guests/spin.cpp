#include <cstdio>
#include <cstring>
#include <stdexcept>
volatile int stop;
static int work(int n)
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        r += i ^ stop;
    }
    return r;
}
struct Guard { int *p; ~Guard() { ++*p; } };
static int divide(int a, int b)
{
    return a / b;
}
int main(int argc, char **argv)
{
    int n = 0;
    if (argc > 1 && !strcmp(argv[1], "spin")) {
        for (;;) {
            n += work(1000);
        }
    }
    if (argc > 1 && !strcmp(argv[1], "trap")) {
        Guard g = {&n};
        n = divide(argc, n);
    }
    if (argc > 1 && !strcmp(argv[1], "throw")) {
        Guard g = {&n};
        throw std::logic_error("nobody catches this");
    }
    int buf[4] = {1, 2, 3, 4};
    for (int i = 0; i < 4; i++) n += buf[i];
    printf("n = %d\n", n); return n > 10 ? 0 : 1;
}
