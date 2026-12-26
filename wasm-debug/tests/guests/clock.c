// Host calls without end.
#include <time.h>

int main(void)
{
    struct timespec t;
    for (;;) {
        clock_gettime(CLOCK_MONOTONIC, &t);
    }
}
