// The first build of a program that is edited: see ../edit2.
#include <stdio.h>

static int triple(int n)
{
    int r = n * 3;
    return r;
}

int main(void)
{
    int total = 0;
    for (int i = 0; i < 3; i++) {
        total += triple(i);
    }
    printf("total %d\n", total);
    return total;
}
