// Sleeps for an hour, or for its argument in milliseconds.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

int main(int argc, char **argv)
{
    long ms = argc>1 ? atol(argv[1]) : 3600*1000L;
    struct timespec a, b, t = {ms/1000, ms%1000*1000000};
    clock_gettime(CLOCK_MONOTONIC, &a);
    int r = nanosleep(&t, 0);
    clock_gettime(CLOCK_MONOTONIC, &b);
    long long ns = (b.tv_sec - a.tv_sec)*1000000000LL + b.tv_nsec - a.tv_nsec;
    printf("slept %lld ms, %d\n", ns/1000000, r);
}
