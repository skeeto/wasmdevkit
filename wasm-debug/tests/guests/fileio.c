// Writes and reads a file in a mount without end.
#include <stdio.h>

int main(void)
{
    static char buf[1<<20];
    for (;;) {
        FILE *f = fopen("mnt/big.bin", "w+");
        if (!f) return 2;
        for (int i = 0; i < 64; i++) {
            fwrite(buf, 1, sizeof(buf), f);
        }
        rewind(f);
        while (fread(buf, 1, sizeof(buf), f)) {}
        fclose(f);
    }
}
