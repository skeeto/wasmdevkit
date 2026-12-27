#include <stdio.h>

int main(void)
{
    int n = 0;
    for (int i = 0; i < 10; i++) {
        if (i%2 == 0) {
            printf("two ");
            n++;
        }
        if (i%3 == 0) {
            printf("three ");
            n++;
        }
        if (i == 7) {
            printf("seven ");
            n++;
        }
    }
    printf("%d\n", n);
    return n;
}
