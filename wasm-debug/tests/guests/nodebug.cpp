// nodebug: a part of foreign that is built without debug info
#include <string>

void fail(char const *why)
{
    throw std::string(why);
}
