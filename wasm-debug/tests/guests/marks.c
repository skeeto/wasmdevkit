// Variables that change, and that don't though it may seem so.
static int peak;

static void swap(int *a, int *b)
{
    int t = *a;
    *a = *b;
    *b = t;
}

static int fact(int n)
{
    if (n < 2) {
        return 1;                   // the innermost
    }
    int r = n * fact(n-1);
    return r;
}

static int shadow(void)
{
    int x = 1;
    int r = 0;
    {
        int x = 100;
        r += x;                     // the inner one
        x++;
        r += x;
    }
    return r + x;                   // the outer one again
}

int main(void)
{
    int x = 1, y = 2;
    swap(&x, &y);                   // both change
    int f = fact(4);
    int s = shadow();
    peak = x + y + f + s;
    return 0;
}
