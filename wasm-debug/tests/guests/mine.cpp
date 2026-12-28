// mine: skeeto-style types, freestanding (no libc, no WASI)
using u8   = unsigned char;
using b32  = decltype(0);
using i32  = decltype(0);
using u32  = decltype(0u);
using i64  = decltype(0ll);
using u64  = decltype(0ull);
using iz   = decltype((u8 *)0 - (u8 *)0);
using uz   = decltype(sizeof(0));
using byte = decltype('0');
using c16  = decltype(u'0');

#define assert(c)   while (!(c)) __builtin_unreachable()

template<typename T>
void *operator new(uz, T *p) noexcept { return p; }

struct Arena {
    byte *beg = {};
    byte *end = {};
};

template<typename T>
static T *alloc(Arena *a, iz count = 1)
{
    iz size = sizeof(T);
    iz pad  = -(uz)a->beg & (alignof(T) - 1);
    if (count >= (a->end - a->beg - pad)/size) {
        __builtin_trap();
    }
    T *r = (T *)(a->beg + pad);
    a->beg += pad + count*size;
    for (iz i = 0; i < count; i++) {
        new (r+i) T();
    }
    return r;
}

struct Str {
    union {
        u8         *data = 0;
        char const *cdata;
    };
    iz len = 0;

    Str() = default;
    constexpr Str(u8 *data, iz len) : data{data}, len{len} {}
    template<iz N>
    constexpr Str(char const (&s)[N]) : cdata{s}, len{N-1} {}
    u8 &operator[](iz i)
    {
        assert(i >= 0 && i < len);
        return data[i];
    }
    bool operator==(Str s)
    {
        for (iz i = 0; i<len && len==s.len; i++) if (data[i]!=s.data[i]) return 0;
        return len==s.len;
    }
};

static u64 hash(Str s)
{
    u64 h = 0x100;
    for (iz i = 0; i < s.len; i++) {
        h ^= s[i];
        h *= 1111111111111111111u;
    }
    return h;
}

template<typename T>
struct Slice {
    T *data = {};
    iz len  = {};
    iz cap  = {};
};

template<typename T>
static Slice<T> push(Arena *a, Slice<T> s, T v)
{
    if (s.len == s.cap) {
        if (!s.data || (byte *)(s.data+s.cap) != a->beg) {
            T *data = alloc<T>(a, s.cap);
            for (iz i = 0; i < s.len; i++) {
                data[i] = s.data[i];
            }
            s.data = data;
        }
        iz extend = s.cap ? s.cap : 8;
        alloc<T>(a, extend);
        s.cap += extend;
    }
    s.data[s.len++] = v;
    return s;
}

template<typename V>
struct Map {
    Map *child[4];
    Str  key;
    V    val;
};

template<typename V>
static V *upsert(Map<V> **m, Str key, Arena *a)
{
    for (u64 h = hash(key); *m; h <<= 2) {
        if ((*m)->key == key) {
            return &(*m)->val;
        }
        m = &(*m)->child[h>>62];
    }
    if (!a) {
        return 0;
    }
    *m = alloc<Map<V>>(a);
    (*m)->key = key;
    return &(*m)->val;
}

// A trie that is a set, of ints, 2-ary, with its links after the key
struct IntSet {
    i32     key;
    IntSet *link[2];
};

static b32 insert(IntSet **s, i32 key, Arena *a)
{
    for (u32 h = (u32)key*0x9E3779B1; *s; h <<= 1) {
        if ((*s)->key == key) return 1;
        s = &(*s)->link[h>>31];
    }
    *s = alloc<IntSet>(a);
    (*s)->key = key;
    return 0;
}

struct Node {          // an intrusive list
    Node *next;
    i32   value;
};

struct Task {          // a doubly linked one, in a ring with a head
    Task *next;
    Task *prev;
    Str   name;
};

struct Tree {          // unbalanced, in order
    Tree *left;
    Tree *right;
    i32   key;
};

struct Buf {
    u8    *data = {};
    iz     len  = {};
    iz     cap  = {};
    Arena *a    = {};
};

enum : i32 { LIMIT = 8 };
enum Kind : i32 { K_NONE, K_NUM, K_STR, K_LIST };
struct Value {         // a tagged union
    Kind kind;
    union {
        i64          num;
        Str          str;
        Slice<Value> list;
    };
    Value() : kind{}, num{} {}
    Value(i64 n) : kind{K_NUM}, num{n} {}
    Value(Str s) : kind{K_STR}, str{s} {}
    Value(Slice<Value> l) : kind{K_LIST}, list{l} {}
};

enum Flags : u32 { F_READ = 1<<0, F_WRITE = 1<<1, F_EXEC = 1<<2 };

struct Bits {
    u32  a : 3;
    i32  b : 5;
    Kind k : 4;
    b32  c : 1;
    u64  d : 40;
};

struct Ops {
    i32 (*add)(i32, i32);
    void (*none)();
    i32 (*table[2])(i32, i32);
};

static i32 add(i32 a, i32 b) { return a + b; }
static i32 sub(i32 a, i32 b) { return a - b; }

template<typename T, iz N>
struct Ring {          // a circular buffer
    T  items[N];
    iz head;
    iz count;
};

__attribute((noinline)) static void stop(i32 n)
{
    __asm volatile ("" :: "r"(n));
}

static byte heap[1<<20];

__attribute((noinline)) static i32 run(i32 n)
{
    Arena       perm    = {heap, heap + sizeof(heap)};
    Str         s       = "skeeto";
    Str         empty   = {(u8 *)"", 0};
    Str         null    = {};
    Slice<i32>  nums    = {};
    Slice<Str>  words   = {};
    for (i32 i = 0; i < n; i++) nums = push(&perm, nums, i*i);
    words = push(&perm, words, Str("alpha"));
    words = push(&perm, words, Str("beta"));
    Map<i32>   *map     = 0;
    Map<Str>   *names   = 0;
    Map<i32>   *nomap   = 0;
    *upsert(&map, "one",   &perm) = 1;
    *upsert(&map, "two",   &perm) = 2;
    *upsert(&map, "three", &perm) = 3;
    *upsert(&map, "four",  &perm) = 4;
    *upsert(&map, "five",  &perm) = 5;
    *upsert(&map, "six",   &perm) = 6;
    *upsert(&names, "a",   &perm) = "A";
    *upsert(&names, "b",   &perm) = "B";
    IntSet     *seen    = 0;
    for (i32 i = 0; i < 6; i++) insert(&seen, 10*i, &perm);
    Node       *list    = 0;
    for (i32 i = 0; i < 4; i++) {
        Node *e  = alloc<Node>(&perm);
        e->value = i;
        e->next  = list;
        list     = e;
    }
    Node *loop = alloc<Node>(&perm, 2);       // a cycle
    loop[0] = {loop+1, 1};
    loop[1] = {loop+0, 2};
    Task tasks = {&tasks, &tasks, {}};        // the ring's head
    for (i32 i = 0; i < 3; i++) {
        static Str const each[] = {"parse", "eval", "print"};
        Task *t = alloc<Task>(&perm);
        t->name = each[i];
        t->next = &tasks;
        t->prev = tasks.prev;
        tasks.prev->next = t;
        tasks.prev       = t;
    }
    Tree *tree = 0;
    static i32 const keys[] = {5, 2, 8, 1, 3, 9};
    for (i32 i = 0; i < 6; i++) {
        Tree **t = &tree;
        while (*t) t = keys[i]<(*t)->key ? &(*t)->left : &(*t)->right;
        *t = alloc<Tree>(&perm);
        (*t)->key = keys[i];
    }
    Buf  buf  = {alloc<u8>(&perm, 64), 5, 64, &perm};
    for (i32 i = 0; i < 5; i++) buf.data[i] = "bytes"[i];
    Value num  = (i64)42;
    Value str  = Str("text");
    Slice<Value> kids = {};
    kids = push(&perm, kids, num);
    kids = push(&perm, kids, str);
    Value val  = kids;
    Bits  bits = {5, -3, K_STR, -1, 0x123456789a};
    Flags fl   = (Flags)(F_READ|F_EXEC);
    Kind  odd  = (Kind)77;
    Ops   ops  = {add, 0, {sub, add}};
    Ring<i32, 4> ring = {{10, 11, 12, 13}, 3, 3};
    char  text[16] = "char array";
    u8    raw[4]   = {0xde, 0xad, 0xbe, 0xef};
    u8   *p        = raw;
    i32  *pn       = nums.data;
    char const *cs = "a C string";
    c16   wide[8]  = u"wide";
    c16  *wp       = wide;
    i32   grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
    void *vp       = pn;
    Arena *ap      = &perm;
    perm.beg = perm.end - 1000;  // however wide a pointer is
    stop(n);
    return ops.add(nums.data[n-1], p[0] + text[0] + (vp==0) + wp[0] + cs[0] + grid[0][0] +
                   (i32)bits.a + fl + odd + ring.items[0] + (loop->value) + (nomap!=0) +
                   (ap!=0) + (map!=0) + (names!=0) + (val.kind) + (i32)(empty.len+null.len+s.len) +
                   tree->key + (words.len!=0) + seen->key + list->value + (i32)buf.len);
}

extern "C" __attribute((export_name("run"))) i32 start(i32 n) { return run(n); }
