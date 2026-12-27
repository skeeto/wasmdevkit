// Asks its host each time, and then for input.
#include <stdio.h>

__attribute((import_module("env"), import_name("ask"))) int ask(int);

int main(void)
{
    int sum = 0;
    for (int i = 0; i < 2; i++) {
        sum += ask(i);
        sum *= 2;       // the goal
    }
    printf("sum %d\n", sum);
    fflush(stdout);
    return getchar() == 'x';
}
