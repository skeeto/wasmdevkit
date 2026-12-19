#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

static int dive(int n)
{
    std::vector<std::string> v(n, "x");
    if (n == 5) {
        throw std::runtime_error("depth " + std::to_string(n));
    }
    return dive(n + 1);
}

int main()
{
    try {
        dive(0);
    } catch (const std::exception &e) {
        std::printf("caught %s\n", e.what());
    }
}
