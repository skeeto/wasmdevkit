// Waits for input with a timeout, by poll.
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    int ms = argc>1 ? atoi(argv[1]) : 1000;
    for (int i = 0; i < 3; i++) {
        struct pollfd p = {0, POLLIN, 0};
        int  r = poll(&p, 1, ms);
        char buf[64];
        long n = r>0 ? (long)read(0, buf, sizeof(buf)) : -1;
        printf("poll %d, revents %d, read %ld\n", r, p.revents, n);
        fflush(stdout);
        if (!n) break;
    }
}
