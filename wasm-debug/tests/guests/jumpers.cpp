// jumpers: longjmp among C++'s destructors and handlers
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdexcept>

static jmp_buf j;

struct D {
    int id;
    ~D() { printf("~D %d\n", id); }
};

__attribute__((noinline)) static void jump(int v) { longjmp(j, v); }

__attribute__((noinline)) static void destructor(int v)
{
    D d = {v};
    jump(v);
}

__attribute__((noinline)) static void anything(int v)
{
    try {
        jump(v);
    } catch (...) {                 // not for longjmp
        printf("caught?\n");
    }
}

__attribute__((noinline)) static void typed(int v)
{
    D d = {v};
    try {
        destructor(v);
    } catch (int) {
        printf("int?\n");
    } catch (std::exception &e) {
        printf("exception?\n");
    }
}

__attribute__((noinline)) static void quiet(int v) noexcept
{
    jump(v);
    printf("never\n");
}

__attribute__((noinline)) static int mixed(int v)     // both in one function
{
    volatile int n = 0;
    int r = setjmp(j);
    if (r) {
        printf("mixed %d\n", r);
        if (r > 2) return r;
    }
    n = n + 1;
    try {
        if (n == 1) throw 1;
        if (n == 2) longjmp(j, 2);
        throw std::runtime_error("mixed");
    } catch (int i) {
        printf("int %d\n", i);
        longjmp(j, 1);
    } catch (std::exception &e) {
        printf("%s\n", e.what());
        jump(3);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int r;
    if ((r = setjmp(j))) printf("got %d\n", r); else destructor(10);
    if ((r = setjmp(j))) printf("got %d\n", r); else anything(20);
    if ((r = setjmp(j))) printf("got %d\n", r); else typed(30);
    printf("%d\n", mixed(0));
    if (argc > 1) {
        if ((r = setjmp(j))) printf("got %d\n", r); else quiet(40);
    }
}
