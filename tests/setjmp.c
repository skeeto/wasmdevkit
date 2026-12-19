#include <setjmp.h>
#include <stdio.h>

static jmp_buf jb;

static void dive(int n)
{
    if (n == 3) {
        longjmp(jb, n);
    }
    dive(n + 1);
}

int main(void)
{
    int r = setjmp(jb);
    if (!r) {
        dive(0);
        return 1;
    }
    printf("longjmp %d\n", r);
}
