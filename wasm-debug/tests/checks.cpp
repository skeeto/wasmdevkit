// checks.cpp: what the tests with threads report by, a line for each check
//
// This is free and unencumbered software released into the public domain.
static i32 passed;
static i32 failed;

static void check_(b32 ok, char const *what, char const *file, i32 line)
{
    printf("    %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        printf("         at %s:%d\n", file, line);
    }
    failed += !ok;
    passed += ok;
    fflush(stdout);
}
#define check(c) check_(!!(c), #c, __FILE__, __LINE__)

static i32 rnd(u64 *rng, i32 n)
{
    *rng = *rng*0x3243f6a8885a308d + 1;
    return (i32)(*rng>>33) % n;
}

// Whether a test is among those that the command names after the guests'
// folder, or it names none.
static b32 wanted(int argc, char **argv, char const *test)
{
    b32 r = argc == 2;
    for (i32 i = 2; i < argc; i++) {
        r |= !strcmp(argv[i], test);
    }
    return r;
}
