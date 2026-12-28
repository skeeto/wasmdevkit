// ways: how a program throws as it goes on and as it ends, one for each number
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <wasi/api.h>

static volatile unsigned turns;

static void flush(int n)
{
    if (n) {
        throw std::runtime_error("disk full");
    }
}

struct File {
    ~File()
    {
        try {
            flush(1);
        } catch (std::exception &e) {
            printf("cannot flush: %s\n", e.what());
        }
    }
};

static void closes()                // nothing catches the one that ends it, but
{                                   // on its way another is thrown and caught
    File f;
    throw std::logic_error("the real reason");
}

struct Fatal {
    [[noreturn]] ~Fatal()
    {
        exit(3);
    }
};

static void leaves()                // a destructor ends the program
{
    Fatal f;
    throw std::runtime_error("x");
}

static void numbers(int n, int of)  // so many throws, of so many different ones
{
    for (int i = 0; i < n; i++) {
        try {
            throw i%of;
        } catch (int) {
        }
    }
}

static void slowly(size_t size)     // each before a call that nothing cuts short
{
    unsigned char *buf = (unsigned char *)malloc(size);
    for (int i = 0;; i++) {
        try {
            throw i&1;
        } catch (int) {
        }
        (void)!__wasi_random_get(buf, size);
    }
}

template<typename F> static void retry(int times, F f)
{
    for (int i = 0; i < times; i++) {
        try {
            f(i);
            return;
        } catch (std::exception &e) {
            printf("%d: %s\n", i, e.what());
        }
    }
}

int main(int argc, char **argv)
{
    int k = argc>1 ? atoi(argv[1]) : 0;
    int n = argc>2 ? atoi(argv[2]) : 0;
    int m = argc>3 ? atoi(argv[3]) : 1;
    switch (k) {
    case 0:                         // nothing, and without end
        for (;;) {
            turns++;
        }
    case 1:
        numbers(n, m);
        break;
    case 2:
        closes();
        break;
    case 3:
        try {
            leaves();
        } catch (std::exception &) {
            puts("caught");
        }
        break;
    case 4:
        slowly((size_t)n << 20);
        break;
    case 5: {                       // from a function with a long name
        std::string name = "input";
        retry(3, [&](int i) {
            if (i < 2) {
                throw std::runtime_error("cannot open " + name);
            }
        });
    } break;
    }
}
