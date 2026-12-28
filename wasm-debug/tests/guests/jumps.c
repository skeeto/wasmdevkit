// jumps: longjmp, and calls with more than one setjmp
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

static jmp_buf outer, inner;

static void deep(int n, int val)
{
    if (n) {
        deep(n-1, val);
    } else {
        longjmp(outer, val);
    }
    printf("never\n");
}

static int two(int which)           // two setjmps in one function
{
    static jmp_buf a, b;
    int r;
    if ((r = setjmp(a))) {
        return 100 + r;
    }
    if ((r = setjmp(b))) {
        return 200 + r;
    }
    longjmp(which ? b : a, 7);
}

static int nested(void)             // past a frame with a setjmp of its own
{
    int r = setjmp(inner);
    if (r) {
        return 300 + r;
    }
    deep(3, 0);                     // 0 becomes 1
    return 0;
}

static int retry(void)              // the same one again and again
{
    static jmp_buf j;
    volatile int n = 0;
    setjmp(j);
    if (n++ < 3) {
        longjmp(j, n);
    }
    return n;
}

static void fail(jmp_buf *j, int val)
{
    longjmp(*j, val);
}

static int looped(void)             // set anew at each turn
{
    volatile int n = 0;
    for (int i = 0; i < 2; i++) {
        int r = setjmp(inner);
        if (r) {
            n = n + r;
            continue;
        }
        fail(&inner, i+1);
    }
    return n;
}

static int several(int which)
{
    static jmp_buf j[3];
    int r = setjmp(j[0]);
    if (r) {
        return 10 + r;
    }
    r = setjmp(j[1]);
    if (r) {
        return 20 + r;
    }
    r = setjmp(j[2]);
    if (r) {
        return 30 + r;
    }
    fail(&j[which], 1);
    return 0;
}

int main(int argc, char **argv)
{
    int r = setjmp(outer);
    if (!r) {
        deep(4, 5);
    }
    printf("outer %d\n", r);
    printf("two %d\n", two(0));
    printf("two %d\n", two(1));
    r = setjmp(outer);
    if (!r) {
        r = nested();
    }
    printf("nested %d\n", r);
    printf("retry %d\n", retry());
    printf("looped %d\n", looped());
    printf("several %d %d %d\n", several(0), several(1), several(2));
    if (argc > 1) {
        longjmp(inner, 9);          // its frame has returned
    }
    return 0;
}
