// onetry: a program with one try alone, as most have. Optimized without debug
// info, wasm-opt puts the personality function inline in its pad.
#include <cstdio>
#include <stdexcept>
#include <string>

static int parse(char const *s)
{
    if (*s == '!') throw 5;  // which nothing catches
    if (*s<'0' || *s>'9') throw std::runtime_error(std::string("not a number: ") + s);
    return *s - '0';
}

int main(int argc, char **argv)
{
    try {
        std::printf("%d\n", parse(argc>1 ? argv[1] : "x"));
    } catch (std::exception &e) {
        std::printf("error: %s\n", e.what());
        return 1;
    }
    return 0;
}
