// Reads standard input by lines.
#include <stdio.h>
#include <string.h>

int main(void)
{
    char line[256];
    int  n = 0;
    printf("name? ");
    fflush(stdout);
    while (fgets(line, sizeof(line), stdin)) {
        line[strcspn(line, "\n")] = 0;
        printf("%d: hello, %s\n", ++n, line);
        fflush(stdout);
    }
    printf("end of input after %d\n", n);
    return n;
}
