// Long instructions: each fills nearly 4 GiB.
#include <stddef.h>

int main(void)
{
    size_t pages = 65000;
    size_t have  = __builtin_wasm_memory_size(0);
    if (__builtin_wasm_memory_grow(0, pages-have) == (size_t)-1) {
        return 4;
    }
    char *p = (char *)(have<<16);
    for (int i = 0;; i++) {
        __builtin_memset(p, i, (pages-have)<<16);
        __asm__ volatile ("" : : "r"(p) : "memory");
    }
}
