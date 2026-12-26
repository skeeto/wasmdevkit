// Traps on a division by zero, for a backtrace to say on which line.
#include <stdio.h>

__attribute__((noinline))
static int divide(int a, int b)
{
    return a / b;
}

int main(int argc, char **argv)
{
    (void)argv;
    printf("%d\n", divide(1000, argc-1));
}
