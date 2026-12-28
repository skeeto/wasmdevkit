// foreign: what it catches comes from code without debug info (nodebug.cpp),
// and its own has no more of that type than the name
#include <cstdio>
#include <string>

void fail(char const *why);

int main()
{
    try {
        fail("no such file");
    } catch (std::string const &s) {
        std::puts(s.c_str());
    }
}
