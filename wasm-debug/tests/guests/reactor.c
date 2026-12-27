// WASI reactor: the constructor runs from _initialize before any export.
#include <stdlib.h>
#include <string.h>

static char *greeting;

__attribute__((constructor))
static void init(void)
{
    greeting = strdup("ok");
}

__attribute__((export_name("check")))
int check(int x)
{
    return x + (int)strlen(greeting);
}

#include <stdio.h>
__attribute__((export_name("say")))
int say(int x)
{
    static int calls;
    printf("say(%d), call %d\n", x, ++calls);
    return calls;
}

__attribute__((export_name("leave")))
int leave(int x)  // by an exit, or for 0 by a trap
{
    if (x) {
        exit(x);
    }
    __builtin_trap();
}
