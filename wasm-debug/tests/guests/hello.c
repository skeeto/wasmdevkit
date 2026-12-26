// Arguments, environment, a mounted file, and an exit status.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    for (int i = 0; i < argc; i++) {
        printf("argv[%d] = %s\n", i, argv[i]);
    }
    char *v = getenv("NAME");
    printf("NAME = %s\n", v ? v : "(unset)");
    FILE *f = fopen("mnt/input.txt", "r");
    char line[64] = {0};
    if (f) {
        fgets(line, sizeof(line), f);
    }
    printf("file: %s", f ? line : "(none)\n");
    fprintf(stderr, "to stderr\n");
    static int count;               // stale state would show here
    printf("count = %d\n", ++count);
    return argc>1 ? atoi(argv[1]) : 0;
}
