// exprs: what C has expressions come to (checked.h), its own too
#include "exprs.h"

int other(int);

struct item { int a, b; };        // others have a local one of this name,
struct pair { int a, b; };        // of this size, too,
enum { MAX = 100, SAME = 5 };     // and some of these
typedef int num;
struct Tag { int a; };
typedef struct { float f; } Tag;  // apart from the one before
struct Two { int a, b; };
typedef struct { char c; } Two;
typedef long long      iptr;      // the debugger's rules have others
typedef unsigned short uptr;
typedef int            Row[4];
typedef struct Flex   *FlexP;
struct Flex { int a; struct { int x, y; } in; union { int i; float f; }; FlexP next; int more[]; };
struct Pack { char c; int i; long long l; } __attribute((packed));
static char const table[2][4] = {"abc", "de"};

__attribute((noinline)) static int before(int n)
{
    struct item { char c[3]; } it = {{1, 2, 3}};
    struct pair { float x, y; } pr = {1, 2};
    enum { MAX = 4, SAME = 5 };
    typedef float num;
    num f = 2;
    C(sizeof(struct item)) C(((struct pair *)&pr)->y) C(MAX) C(SAME) C(sizeof(num)) C((num)7/2) C(it.c[1])
    stop(2);
    return it.c[0] + (int)pr.x + MAX + n + (int)f;
}

__attribute((noinline)) static int files(int n)  // it has the file's
{
    struct item gi = {3, 4};
    struct pair gp = {5, 6};
    num   k = 0x40000000;
    void *p = &gp;
    struct Tag tag = {7};
    Tag   tagf = {1.5f};
    struct Two two = {8, 9};
    Two   twoc = {'c'};
    long long big = 0x100000005;
    iptr  ip = 0x200000001;
    uptr  up = 65535;
    C(sizeof(struct item)) C(((struct item *)&gi)->b) C(((struct pair *)p)->b) C(MAX) C(SAME) C(sizeof(num))
    C(*(num *)&k) C((num)7/2) C((num)-7/2) C(((num)k)/3) C(sizeof(struct Tag)) C(sizeof(Tag)) C(((Tag *)&tagf)->f)
    C(((struct Tag *)&tag)->a) C(sizeof(struct Two)) C(sizeof(Two)) C(((struct Two *)&two)->b) C(((Two *)&twoc)->c)
    C(sizeof(iptr)) C(sizeof(uptr)) C((iptr)big) C((uptr)big) C((iptr)big == big) C((uptr)-1) C(ip) C(up)
    stop(3);
    return gi.a + gp.a + MAX + SAME + k + n + tag.a + (int)tagf.f + two.a + twoc.c + (int)big + (int)ip + up;
}

__attribute((noinline)) static int after(int n)
{
    struct pair { char c[8]; } pc = {"abcdefg"};
    typedef unsigned num;
    enum { MAX = 9 };
    num m = 1;
    return pc.c[n & 7] + MAX + (int)m;
}

__attribute((noinline)) static int sizes(int n)  // which only a run tells
{
    int a[n], b[n][3];
    for (int i = 0; i < n; i++) {
        a[i] = i;
        for (int j = 0; j < 3; j++) b[i][j] = 100*j + i;
    }
    int (*pr)[3] = b + 1;
    C(a[2]) C(b[2][1]) C(sizeof(a)) C(sizeof(b)) C(sizeof(b[0])) C(sizeof(a)/sizeof(a[0])) C(pr[1][2])
    C(*(*(b + 1) + 2)) C(&b[2] - b) C(&a[3] - a) C(b[1] - b[0]) C(sizeof(b)/sizeof(b[0]))
    P(b + 2) P(&b[1]) P(a + 1) P(pr[1])
    stop(4);
    return a[1] + b[1][1] + (*pr)[0];
}

__attribute((noinline)) static int words(int n, int parm[4], char **argv)
{
    int class = 9, new = 2, is = 4, final = 3, namespace = 5, this = 6;  // C++ has them for itself
    int  arr[4] = {1, 2, 3, 4}, *iptr = arr + 1;
    char buf[8] = "abc", *p = buf, *e = buf + 3, *text = "text";
    unsigned char mac[4] = {1, 2, 3, 4}, *pm = mac;
    static struct { struct Flex f; int extra[3]; } big = {{1, {2, 3}, {4}, 0}, {7, 8, 9}};
    struct Flex *fp = &big.f;
    FlexP  fpp = fp;
    fp->next = fp;
    Row    row = {1, 2, 3, 4}, *prow = &row;
    struct Pack pack = {1, 0x01020304, -5};
    void  *vp = &pack;
    char   hi = (char)200;
    int    k  = 200;
    _Atomic int at = 12;
    const volatile int cv = 11;
    _Complex double cd = {1.5, -2.5};
    struct { int n; struct { int m; } deep[2]; } anon = {1, {{2}, {3}}};
    C(class + 1) C((class)*2) C(new - 1) C((new) - 1) C(is) C(-(is)) C(final) C(namespace) C(this) C(*iptr)
    C((iptr)[1]) C(*((iptr) + 1)) C((iptr) - arr) C(iptr == arr + 1)
    C(p == buf) C(e == buf) C(p == &buf[0]) C(p > buf) C(e - p) C(pm == mac) C(text == buf) C(!text)
    C(fp->in.y) C(fp->i) C(fp->next->next->a) C(fp->more[1]) C(big.extra[1]) C(big.f.more[2]) C(sizeof(struct Flex))
    C(sizeof(*fpp)) C(sizeof(fp->in)) C(sizeof(FlexP)) C(((FlexP)vp) == vp) P(fp->more) P(&fp->in.y) P(&fp->more[1])
    C((*prow)[3]) C(prow[0][1]) C(sizeof(Row)) C(sizeof(prow)) C(sizeof(*prow)) C(sizeof(int[4])) C(sizeof(int *[4]))
    C(pack.i) C(pack.l) C(sizeof(pack)) C(((struct Pack *)vp)->i) C(*(int *)((char *)vp + 1)) P(&pack.i)
    C((char *)&pack.l - (char *)&pack) C((vp + 4) - vp) P(vp + 1) C(sizeof(void)) C(parm[2]) C(sizeof(parm))
    C(argv[1] == 0) C(argv[0][0]) C(*(argv + 1) == argv[1]) C(table[1][0]) C(table[0][2]) C(sizeof(table))
    C(sizeof(table)/sizeof(table[0])) C(hi) C(hi == 200) C((char)k) C('\377' == 255) C(hi == '\310') C(hi > 100)
    C(hi == (unsigned char)k) C(at + 1) C(cv) C(anon.deep[1].m) C(sizeof(anon)) C(sizeof(cd)) C(n ? 1 : 2.5)
    C(sizeof('a')) C(sizeof(n == 3)) C(sizeof(!n)) C(sizeof(true)) C(nullptr == 0)
    stop(5);
    return class + new + is + final + namespace + this + *iptr + *p + *e + *pm + *text + fpp->a + row[0] + (*prow)[1] +
           pack.i + hi + k + at + cv + anon.n + parm[0] + **argv + table[0][0] + (int)__real__ cd;
}

__attribute((export_name("run"))) int run(int n)
{
    int   arr[4] = {1, 2, 3, 4};
    char  prog[] = "prog", *argv[] = {prog, 0};
    int   r = common(n) + before(n) + files(n) + after(n) + sizes(n) + words(n, arr, argv);
    return r + other(n);
}
