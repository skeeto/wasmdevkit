// Built with -fno-exceptions: must link the noeh libc++ and contain no
// exception-handling instructions or tags.
#include <cstdio>
#include <string>
#include <vector>

int main()
{
    std::vector<std::string> v;
    for (int i = 0; i < 3; i++) {
        v.push_back(std::to_string(i));
    }
    std::printf("%s%s%s\n", v[0].c_str(), v[1].c_str(), v[2].c_str());
}
