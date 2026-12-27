// Reads all of its input, asking each time whether there is any, as a
// program does that has work of its own. It says what its input is first.
#include <poll.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    static char buf[4096];
    long total = 0;
    long size  = lseek(0, 0, SEEK_END);
    printf("%s, %ld\n", isatty(0) ? "terminal" : "file", size);
    fflush(stdout);
    if (size >= 0) {
        lseek(0, 0, SEEK_SET);
    }
    for (;;) {
        struct pollfd p = {0, POLLIN, 0};
        if (poll(&p, 1, 0) > 0) {
            long n = read(0, buf, sizeof(buf));
            if (n <= 0) break;
            total += n;
        }
    }
    printf("%ld bytes\n", total);
}
