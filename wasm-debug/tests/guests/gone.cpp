// gone.cpp: optimized methods that have no this any more, where there are
// globals with their members' names. A name is the member's all the same.
//
// This is free and unencumbered software released into the public domain.

__attribute((noinline)) static void stop(int n)
{
    __asm volatile ("" :: "r"(n));
}

int        size  = 2000;
int        count = 2001;
static int width = 2002;

struct Box {
    int        size  = 5;
    int        count = 6;
    int        width = 7;
    static int total;
    enum { LIMIT = 9 };

    [[gnu::noinline]] int area(int n)  // r and k take the locals of this and n
    {
        int r = size*width + n + LIMIT;
        int k = size - n;
        stop(2);
        return r*k;
    }

    [[gnu::noinline]] int sum(int n)
    {
        int r = size + width + n;
        stop(3);
        return r + count;
    }
};

int Box::total = 8;

[[gnu::noinline]] static int apply(Box *b, int n)
{
    int  k   = b->size;
    auto add = [=](int m) __attribute((noinline)) {
        stop(1);
        return m + k;
    };
    return add(n) + b->area(n) + b->sum(n);
}

extern "C" [[clang::export_name("_start")]] void start()
{
    Box b;
    b.count += size + ++count + width++;
    b.size  += apply(&b, 1);
    size     = b.size + Box::total++;
}
