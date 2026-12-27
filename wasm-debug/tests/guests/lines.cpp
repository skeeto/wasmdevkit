// Lines whose code is in pieces, that the program comes to by one way or
// another: a breakpoint on each must stop wherever a step does. The objects
// that die at a brace put code there that belongs to the arm before it.
#include <stdio.h>
#include <stdlib.h>

static int alive;
static int seen;

struct Life {
    int n;
    Life(int n) : n(n) { alive++; }
    ~Life() { alive--; seen += n; }
    operator int() { return n; }
};

static int side(int n)
{
    seen ^= n;
    return n & 1;
}

static int more()
{
    return seen >= 0;
}

static int arms(int n)
{
    if (n == 0) {
        Life a(1);
        side(a);
    } else if (n == 1) {
        Life b(2);
        side(b);
    } else if (side(n) && n > 2) {
        side(3);
    } else {
        Life c(4);
        side(c);
    }
    return seen;
}

static int turns(int n)
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        Life a(i);
        if (i == 2) {
            continue;
        } else if (i > 5) {
            break;
        }
        r += a.n;
    }
    while (r > 3) {
        Life b(r);
        r -= side(r) ? 1 : 2;
    }
    do {
        Life c(r);
        r++;
    } while (r < 3 && more());
    return r;
}

static int cases(int n)
{
    switch (n) {
    case 0: {
        Life a(7);
        return a.n;
    }
    case 1:
        side(1);
        // fallthrough
    case 2: {
        Life b(8);
        side(b);
    } break;
    default:
        return side(n) ? n
                       : -n;
    }
    return n;
}

static int early(int n)
{
    Life a(n);
    if (n < 0) return -1;
    if (n > 3) { Life b(1); return b + 1; }
    return side(n) || side(n+1)
         ? n * 2
         : n * 3;
}

int main(int argc, char **argv)
{
    int r = 0;
    for (int i = 0; i < 4; i++) {
        r += arms(i);
        r += turns(i*3);
        r += cases(i);
        r += early(i*2 - 1);
    }
    printf("%d %d %d\n", r, seen, alive);
    return 0;
}
