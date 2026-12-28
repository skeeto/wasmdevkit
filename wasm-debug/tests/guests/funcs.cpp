// A guest for breakpoints on functions. It counts the calls of each, and says
// at the end how many there were, for the test to have stopped as often.
#include <cstdio>
#include <vector>

#define KEEP __attribute((noinline))

static volatile int limit = 5;
static int          counts[16];

KEEP static void turns(int n)       // it begins with a loop
{
    do {
        counts[0] += n == 3;
    } while (--n > 0);
}

KEEP static int whiles(int n)
{
    while (n < 9) {
        n += limit;
        counts[1] += n>=9;
    }
    return n;
}

KEEP static void endless(void)
{
    for (;;) {
        if (limit) {
            counts[2]++;
            return;
        }
    }
}

namespace geo {
    KEEP static int area(int w)        { counts[3]++; return w*w + limit; }
    KEEP static int area(int w, int h) { counts[3]++; return w*h + limit; }

    struct Shape {
        int side;
        KEEP Shape(int n) : side(n) { counts[4]++; }
        KEEP int grow(int by);
        KEEP virtual int sides() { counts[5]++; return limit; }
        virtual ~Shape() = default;
    };

    struct Square : Shape {
        using Shape::Shape;
        KEEP int sides() override { counts[6]++; return 4 + limit; }
    };
}

int geo::Shape::grow(int by)
{
    counts[7]++;
    return side += by;
}

static inline int twice(int n)         // inline in two places, once in a loop
{
    counts[8]++;
    return 2*n + limit;
}

static inline int outer(int n)         // which begins with another
{
    int r = twice(n);
    counts[9]++;
    return r + limit;
}

template<typename T>
KEEP static T most(T a, T b)
{
    counts[10]++;
    return a<b ? b : a;
}

KEEP static int fall(int n)            // recursive
{
    counts[11]++;
    return n ? fall(n-1) + limit : 0;
}

static inline int sum(int n)           // inline, and it begins with a loop
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        r += limit;
        counts[12] += !i;
    }
    return r;
}

int main()
{
    int r = 0;
    for (int i = 0; i < 3; i++) {
        turns(3);
        r += whiles(i);
        endless();
        r += twice(i);
        r += sum(limit);
    }
    r += geo::area(2) + geo::area(2, 3);
    geo::Square  square(3);
    geo::Shape  &shape = square;
    r += shape.grow(1) + shape.sides() + geo::Shape(1).sides();
    r += outer(1) + outer(2) + twice(9);
    r += most(1, limit) + (int)most(1.5, 2.5) + fall(6);
    std::vector<int> v;
    v.push_back(r);
    std::printf("%d\n", v[0] != 0);
    for (int i = 0; i < 13; i++) {
        std::printf("%d%c", counts[i], i<12 ? ' ' : '\n');
    }
}
