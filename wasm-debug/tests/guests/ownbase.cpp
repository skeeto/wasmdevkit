// ownbase: it has overwritten a type_info, so that a class is its own base, twice
#include <cstdio>
#include <typeinfo>
struct A { int a; };
struct B { int b; };
struct C : A, B { int c; };
struct Other { int o; };
int main()
{
    void **ti = (void **)&typeid(C);    // vtable, name, flags, count, bases
    __asm__ volatile ("" : "+r"(ti));
    ti[4] = ti;
    ti[6] = ti;
    try {
        throw C{};
    } catch (Other &) {
        std::puts("other?");
    } catch (...) {
        std::puts("any");
    }
}
