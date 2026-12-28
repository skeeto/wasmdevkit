// demangle_test.cpp: names of types, as type_infos have them
//
// This is free and unencumbered software released into the public domain.

static void test_demangle(Test *t)
{
    static struct { Str name; Str want; } const all[] = {
        {"i",                         "int"},
        {"PKc",                       "const char *"},
        {"PFviE",                     "void (*)(int)"},
        {"PDoFvvE",                   "void (*)() noexcept"},
        {"M1AFivE",                   "int (A::*)()"},
        {"M1Ai",                      "int A::*"},
        {"M1AKFivE",                  "int (A::*)() const"},
        {"M1AVKFivOE",                "int (A::*)() const volatile &&"},
        {"M1AKDoFivE",                "int (A::*)() const noexcept"},
        {"A3_i",                      "int [3]"},
        {"PA3_i",                     "int (*)[3]"},
        {"PPKi",                      "const int **"},
        {"St13runtime_error",         "std::runtime_error"},
        {"NSt3__212basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEEE", "std::string"},
        {"NSt3__212basic_stringIwNS_11char_traitsIwEENS_9allocatorIwEEEE", "std::wstring"},
        {"NSt3__212basic_stringIcNS_11char_traitsIcEENS_3pmr21polymorphic_allocatorIcEEEE",
         "std::basic_string<char, std::char_traits<char>, std::pmr::polymorphic_allocator<char>>"},
        {"NSt3__212system_errorE",    "std::system_error"},
        {"N3app5ErrorE",              "app::Error"},
        {"N12_GLOBAL__N_16HiddenE",   "(anonymous namespace)::Hidden"},
        {"Z4mainE5Local",             "main::Local"},
        {"Z4mainE5Local_0",           "main::Local"},
        {"Z4mainE3$_0",               "main::$_0"},
        {"Z1fvEUliE_",                "f::(lambda)"},
        {"ZN1A1fEvE1B",               "A::f::B"},
        {"4TmplIiLi3EE",              "Tmpl<int, 3>"},
        {"4TmplIiLin3EE",             "Tmpl<int, -3>"},
        {"4TmplILb1EE",               "Tmpl<true>"},
        {"4PackIJicdEE",              "Pack<int, char, double>"},
        {"4PackIJEE",                 "Pack<>"},
        {"N1AIiE1BIS0_EE",            "A<int>::B<A<int>>"},
        {"1PIJM1AKFiiE1BS3_S0_S0_EE", "P<int (A::*)(int) const, B, B, A, A>"},
        {"3tagB5cxx11",               "tag"},
        {"3tagB1aB1b",                "tag"},
        {"*N1A1BE",                   "A::B"},
        {"ZNK1A1fEvE1B",              "A::f::B"},             // in a const member function,
        {"Z1fIiEvT_E1B",              "f<int>::B"},           // in a template's,
        {"ZZ4mainENKUlvE_clEvE1B",    "main::(lambda)::operator()::B"},
        {"ZZ4mainENKUlvE0_clEvE1B",   "main::(lambda)::operator()::B"},  // in the second one
        {"4PairI1AS0_1BS1_E",         "Pair<A, A, B, B>"},
        {"N1N1TIPNS_1AES2_NS_1BES3_EE", "N::T<N::A *, N::A *, N::B, N::B>"},
        // Not names of types, or more than this can read: as they are
        {"",                          ""},
        {"main",                      "main"},
        {"NSt3__2",                   "NSt3__2"},
        {"99abc",                     "99abc"},
        {"99999999999999999999a",     "99999999999999999999a"},
        {"3abcx",                     "3abcx"},
        {"S_",                        "S_"},
        {"T_",                        "T_"},
        {"4TmplIXadL_Z1fvEEE",        "4TmplIXadL_Z1fvEEE"},
    };
    for (iz i = 0; i < countof(all); i++) {
        Arena a = t->perm;
        expect(t, all[i].name, demangled(&a, all[i].name), all[i].want);
    }

    // However long, however deep, or however much it would come to
    static Str const parts[] = {
        "P", "J", "Z", "N", "K", "I", "F", "M", "A_", "1aB", "Ul", "1aI", "1aIJ", "Dp", "L_Z", "cv",
        "S_", "1aIS_", "PFvPFv", "ZN1a", "M1a", "Do", "N1aI",
    };
    for (iz i = 0; i < countof(parts); i++) {
        Arena a = t->perm;
        Buf   b(&a, 1<<13);
        while (b.len < 4096) {
            print(&b, parts[i]);
        }
        Str s = finish(&b);
        expect(t, parts[i], demangled(&a, s), s);
    }
    Arena a = t->perm;
    Buf   b(&a, 1<<13);
    print(&b, "1aI1bI");  // each has two of the one before
    for (i32 i = 0; i < 40; i++) {
        print(&b, "1cI");
    }
    for (i32 i = 0; i < 40; i++) {
        print(&b, "S_E");
    }
    print(&b, "EE");
    Str s = finish(&b);
    expect(t, "doubled", istr(&a, demangled(&a, s).len < DM_ROOM), "1");
}
