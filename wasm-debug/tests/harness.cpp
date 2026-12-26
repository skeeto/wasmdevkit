// harness.cpp: what the tests report by, from Prospero's main_test.cpp
//
// This is free and unencumbered software released into the public domain.

// Cases that need much scratch work in copies of the room.
struct Test {
    Arena perm;
    Arena room;
    i32   run;
    i32   failed;
};

static void printstr(FILE *f, Str s)
{
    fwrite(s.data, 1, (uz)s.len, f);
}

// Compare strings, printing both on mismatch.
static b32 expect(Test *t, Str name, Str got, Str want)
{
    t->run++;
    #ifdef SHOW  // to see where one hangs
    fprintf(stderr, "%.*s [%.*s]\n", (int)name.len, (char *)name.data, (int)got.len, got.len ? (char *)got.data : "");
    #endif
    if (got == want) {
        return 1;
    }
    t->failed++;
    fprintf(stderr, "FAIL: ");
    printstr(stderr, name);
    fprintf(stderr, "\n  got:  [");
    printstr(stderr, got);
    fprintf(stderr, "]\n  want: [");
    printstr(stderr, want);
    fprintf(stderr, "]\n");
    return 0;
}

// Render an integer for comparison with expect.
static Str istr(Arena *a, i64 v)
{
    Buf b(a, 24);
    print(&b, v);
    return finish(&b);
}
