// Lines that run a number of times: //@N, where a breakpoint is to stop as
// often, however the compiler turned the code about. With a dash before it
// that isn't for optimized code, which may have none for the line, and with
// a plus after it that is for -O2 as well.
#include <stdio.h>
#include <string>
#include <c++/shelf.h>

static volatile int zero;

__attribute((noinline)) static int less(int n)
{
    return n < 3 + zero;                        //@4
}

// A loop where an object's life begins, which has the loop in a try_table
__attribute((noinline)) static void object()
{
    std::string s;
    int         n = 0;
    while (less(n)) {                           //@4
        s += (char)('a' + n);                   //@3
        n++;                                    //@-3
    }
    puts(s.c_str());                            //@1
}

// A loop after something else, whose turn is no line's in optimized code
__attribute((noinline)) static void hex(unsigned n)
{
    char text[9] = {};
    n += (unsigned)zero;                        //@1
    for (int i = 0; i < 8; i++) {
        text[i] = "0123456789abcdef"[n >> (28 - i*4) & 15];  //@8
    }
    puts(text);                                 //@1
}

// One that is all of a call put inline
static void greet(char const *s)
{
    while (*s) {
        putchar(*s);                            //@6
        s++;                                    //@-6
    }
}

__attribute((noinline)) static void greeting()
{
    greet("hello\n");                           //@1+
    puts("done");                               //@1
}

// One that a branch leaves, whose place in the source LLVM gives its end
__attribute((noinline)) static int count(int k)
{
    int r = 1;
    while (k > 0) {
        k--;                                    //@-3
        if (k == 5) {                           //@3+
            break;                              //@-0
        }
        r ^= k;                                 //@3
    }
    do {
        r += 3;                                 //@4
        printf("%d\n", r);                      //@4+
    } while (r < 12);
    return r;                                   //@1
}

// Those that call a function inline, some before they first turn
static int next(int x)
{
    return x*7 % 11;                            //@7+
}

static void show(int n)
{
    if (n) {
        printf("%d\n", n);                      //@5
    } else {
        puts("none");                           //@2
    }
}

__attribute((noinline)) static void calls(int n)
{
    int x = 2 + zero;
    for (;;) {
        x = next(x);                            //@7+
        if (x == 1) {
            break;                              //@-1
        }
        printf("%d\n", x);                      //@6
    }
    for (int i = n; i < 4; i++) {
        show(i);                                //@3
    }
    for (int i = n; i < 5; i++) {
        show(i & 2);                            //@4
        puts("turn");                           //@4
    }
}

// One that is unrolled
__attribute((noinline)) static void turns()
{
    for (int i = 0; i < 4; i++) {
        printf("turn %d\n", i);                 //@4+
    }
}

// Statements over several lines, whose first has more code after the others'
static int is(int n)
{
    return n == zero;                           //@-5
}

__attribute((noinline)) static int lines(int n)
{
    int r = is(n+1) ||                          //@-1
            is(n+2) ||                          //@-1
            is(n+3);                            //@-1
    puts(r ? "one" : "none");                   //@1
    return n > 4                                //@1
         ? n                                    //@-0
         : -n;                                  //@-1
}

struct Life {
    int n;
    ~Life() { puts("over"); }                   //@1
};

// An arm that ends an object's life on the line of the next condition
__attribute((noinline)) static void arms(int n)
{
    for (int i = 0; i < 3; i++) {
        if (i == n) {                           //@3
            Life a{i};
            puts("first");                      //@1
        } else if (is(i-1)) {                   //@3
            puts("second");                     //@1
        } else {
            puts("third");                      //@1
        }
    }
}

int main()
{
    object();                                   //@1
    hex(0xdeadbeef);                            //@1
    greeting();                                 //@1
    printf("%d\n", count(3 + zero));            //@1
    calls(1);                                   //@1
    turns();                                    //@1
    printf("%d\n", lines(1));                   //@1
    arms(0);                                    //@1
    printf("%d\n", emptied(3 + zero));          //@1
    return 0;                                   //@1
}
