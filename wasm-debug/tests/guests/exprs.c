// exprs: what C has expressions come to (exprs.h)
#include "exprs.h"

int other(int);

__attribute((export_name("run"))) int run(int n)
{
    return common(n) + other(n);
}
