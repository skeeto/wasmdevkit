// Two sources of one name: one that is here, and one of another folder.
#include "two.h"
#include "more/two.h"

int main(void)
{
    return other(1) - another(1);
}
