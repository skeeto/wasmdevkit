// main_test.cpp: tests of the engine, Prospero's own for the most part
//
//   $ c++ -std=c++20 -Ideps/swashm -DWASM_DEBUG_GUEST -c -o guest.o guest.cpp
//   $ c++ -std=c++20 -fno-math-errno -c -o swashm.o deps/swashm/src/swashm.cpp
//   $ c++ -std=c++20 -Ideps/swashm -o main_test main_test.cpp threads_linux.cpp
//         guest.o swashm.o
//
// On Windows with threads_win32.cpp and -lntdll -lbcrypt, on macOS with
// threads_darwin.cpp. These modules are Prospero's test plugins
// (tests/prospero/), or freestanding ones, and their debug information is of
// several clangs.
//
// This is free and unencumbered software released into the public domain.
#include "engine.cpp"
#include "tests/testos.cpp"
#include "tests/harness.cpp"
#include "tests/rig.cpp"
#include "tests/lineinfo_test.cpp"
#include "tests/debug_test.cpp"
#include "tests/dwarfvars_test.cpp"
#include "tests/steps_test.cpp"
#include "tests/arenacheck_test.cpp"
#include "tests/demangle_test.cpp"
#include "tests/quad_test.cpp"
#include "tests/threads_test.cpp"

static void test_debug(Test *t)
{
    static struct { Str name; Str wasm; } mods[] = {
        {"stops",   db_stops},
        {"stops64", db_stops64},
    };
    for (iz i = 0; i < countof(mods); i++) {
        Arena a = t->perm;
        testdebugplaces(t, &a, mods[i].wasm);
        a = t->perm;
        testdebugsteps(t, &a, mods[i].wasm);
        a = t->perm;
        testdebugedits(t, &a, mods[i].wasm);
        a = t->perm;
        testdebugrows(t, &a, mods[i].wasm);
    }
    Arena a = t->perm;
    testdebuginlined(t, &a);
    a = t->perm;
    testdebugshapes(t, &a);
    a = t->perm;
    testdebugtexts(t, &a);
    a = t->perm;
    testdebugsettle(t, &a);
    a = t->perm;
    testdebugmove(t, &a);
    a = t->perm;
    testdebugfollow(t, &a);
}

static void run(Test *t, char const *name, void test(Test *))
{
    i32 n = t->run;
    i32 f = t->failed;
    test(t);
    printf("%-10s %5d checks, %d failed\n", name, t->run-n, t->failed-f);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    char const *only = argc>1 ? argv[1] : 0;
    static struct { char const *name; void (*test)(Test *); } all[] = {
        {"arenacheck", test_arenacheck},
        {"lineinfo",   test_lineinfo},
        {"debug",      test_debug},
        {"demangle",   test_demangle},
        {"dwarfvars",  test_dwarfvars},
        {"quad",       test_quad},
        {"steps",      test_steps},
        {"threads",    test_threads},
    };
    Test t = {};
    t.perm = newarena(os_reserve((iz)1<<30));
    t.room = newarena(os_reserve((iz)1<<28));
    for (iz i = 0; i < countof(all); i++) {
        b32 is = 1;
        for (i32 k = 0; only && is && only[k]; k++) {
            is = all[i].name[k] == only[k];
        }
        if (is) {
            run(&t, all[i].name, all[i].test);
        }
    }
    printf("%d checks, %d failed\n", t.run, t.failed);
    return !!t.failed;
}
