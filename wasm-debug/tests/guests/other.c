// other: a source of its own, whose types have names that exprs.h has too
#ifdef __cplusplus
extern "C"
#endif
int other(int);

struct node { struct node *next; char pad[20]; int value; };
typedef struct { short v; } Entry;
enum State  { IDLE = 4, BUSY, DONE = 3 };

static struct node first;

static int before(int n)
{
    enum { MOST = 40, FEW = 3 };
    struct Item { int b; int a; } item = {FEW, MOST};
    return n<MOST ? item.a : item.b;
}

int other(int n)
{
    struct node mine  = {&first, "other", n};
    Entry       entry = {(short)n};
    enum State  state = n ? DONE : BUSY;
    return mine.value + entry.v + state + before(n);
}
