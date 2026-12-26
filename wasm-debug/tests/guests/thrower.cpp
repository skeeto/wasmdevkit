// An exception out of main.
#include <cstdio>
#include <stdexcept>

int main(int argc, char **)
{
    std::puts("before");
    std::fflush(stdout);
    if (argc) throw std::runtime_error("nobody catches this");
}
