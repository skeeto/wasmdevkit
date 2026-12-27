// Writes blocks of so many bytes, and no end of them or so many.
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    static char buf[1<<20];
    int  size = argc>1 ? atoi(argv[1]) : 4096;
    long n    = argc>2 ? atol(argv[2]) : -1;
    memset(buf, '.', sizeof(buf));
    for (int i = 63; i < size; i += 64) {
        buf[i] = '\n';
    }
    for (long i = 0; i != n; i++) {
        write(1, buf, (size_t)size);
    }
    return 0;
}
