// A program whose main isn't the first function of its module, nor the only
// one of that name. In optimized code it begins with one that is put inline.
#include <stdio.h>

namespace tool {
int main(int n)
{
    return n + 1;
}
}

struct Early {
    int n;
    Early() { n = tool::main(40); }
};
static Early early;

int apart(int n)
{
    return n > 100 ? puts("many") : n;
}

static inline int inlined(int n)
{
    int r = n;
    for (int i = 0; i < n; i++) {
        r += i * early.n;
        apart(r);
    }
    return r;
}

int main(int argc, char **argv)
{
    int r = inlined(argc);  // main's first line
    printf("%d %d\n", r, apart(early.n));
    return 0;
}
