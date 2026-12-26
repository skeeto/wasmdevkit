// The second build of a program that was edited: see ../edit1.
#include <stdio.h>

// What was here has moved down, and there is more of it.
static int offset = 1;

static int triple(int n)
{
    int r = n * 3;
    return r;
}

int main(void)
{
    puts("second");
    int total = 0;
    for (int i = 0; i < 3; i++) {
        total += triple(i) + offset;
    }
    printf("total %d\n", total);
    return total;
}
