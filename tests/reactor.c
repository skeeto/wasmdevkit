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
