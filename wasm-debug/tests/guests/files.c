// Files left open, directories left open, memory left allocated.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    for (int i = 0; i < 20; i++) {
        FILE *f = fopen("mnt/input.txt", "r");
        if (!f) return 2;
        DIR *d = opendir("mnt");
        if (!d || !readdir(d)) return 3;
    }
    char *p = malloc(64<<20);
    if (!p) return 4;
    memset(p, 1, 64<<20);
    return 0;
}
