// iostream pulls in every locale facet. With -Os -flto it must come out
// no larger than with -Os alone: the libraries are LTO bitcode built for
// speed, and the driver picks LTO level 1 for -Os so they are not inlined
// for speed.
#include <iostream>
#include <vector>

static int f()
{
    std::vector<int> v;
    std::cout << "hello world" << std::endl;
    return v.at(0);
}

int main()
{
    try {
        f();
    } catch (...) {
        std::cout << "caught" << std::endl;
    }
}
