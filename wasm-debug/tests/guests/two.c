// A program of two sources, and a library's besides.
#include "two.h"
#include <stdio.h>
#include <stdlib.h>

static int less(void const *a, void const *b)
{
    return *(int const *)a - *(int const *)b;
}

int main(void)
{
    int v[] = {3, 1, 2};
    int r   = other(v[0]);
    qsort(v, 3, sizeof(*v), less);
    printf("%d %d %d %d\n", r, v[0], v[1], v[2]);
    return 0;
}
