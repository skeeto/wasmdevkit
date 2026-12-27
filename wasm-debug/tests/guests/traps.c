// Assertions that trap, which an optimizing compiler merges.
#define affirm(c)  while (!(c)) __builtin_trap()

static int head(int len, int n)
{
    affirm(n <= len);
    return n;
}

__attribute((export_name("run"))) int run(int n)
{
    affirm(n > 0);
    int a = head(5, n);
    int b = head(7, a);
    return a * b;
}

__attribute((export_name("apart"))) int apart(int n)
{
    if (n < 0) {
        [[clang::nomerge]] __builtin_trap();   // the one
    }
    if (n > 9) {
        [[clang::nomerge]] __builtin_trap();
    }
    return n;
}

__attribute((export_name("undefined"))) int undefined(int n)
{
    while (n > 9) __builtin_unreachable();     // UBSan's
    return n;
}
