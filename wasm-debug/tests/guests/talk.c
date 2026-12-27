// Says what it's told to: "m N" for N lines, "w N" for a line of N letters,
// "b N" for N KiB by one write, "q" to end.
#include <stdio.h>
#include <unistd.h>

static char block[1<<24];

int main(void)
{
    char what;
    int  n;
    int  lines = 0;
    printf("ready\n");
    fflush(stdout);
    while (scanf(" %c", &what)==1 && what!='q' && scanf("%d", &n)==1) {
        if (what == 'b') {
            write(1, block, (size_t)n<<10);
            continue;
        }
        for (int i = 0; i < n; i++) {
            if (what == 'm') {
                printf("line %d\n", ++lines);
            } else {
                putchar('a' + i%26);
            }
        }
        if (what == 'w') putchar('\n');
        printf("done\n");
        fflush(stdout);
    }
    return lines;
}
