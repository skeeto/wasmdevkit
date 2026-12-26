// Output without end.
#include <stdio.h>

int main(void)
{
    for (unsigned i = 0;; i++) {
        printf("line %u of the flood, which goes on and on\n", i);
    }
}
