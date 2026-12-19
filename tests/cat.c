// Copy a file, named by a path relative to the working directory, to
// standard output. Run by ctest through CMAKE_CROSSCOMPILING_EMULATOR, it
// checks that the emulator mounts the working directory.
#include <stdio.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    char buf[256];
    for (size_t n; (n = fread(buf, 1, sizeof(buf), f));) {
        fwrite(buf, 1, n, stdout);
    }
    fclose(f);
    return 0;
}
