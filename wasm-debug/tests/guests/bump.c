// A library with an allocator of its own, that takes all memory past
// __heap_base for free, and grows it once it's at its end.
extern unsigned char __heap_base[];
static unsigned char *top;

static void *take(unsigned long len)
{
    top = top ? top : __heap_base;
    unsigned char *r = top;
    top += (len + 15) & -16ul;
    while ((unsigned long)top > __builtin_wasm_memory_size(0)<<16) {
        __builtin_wasm_memory_grow(0, 1);
    }
    return __builtin_memset(r, 0, len);
}

__attribute((export_name("letters")))
int letters(char *s, int len)
{
    int r = 0;
    for (int i = 0; i < len; i++) {
        char *copy = take(1024);
        copy[0] = s[i];
        r += copy[0]>='a' && copy[0]<='z';
    }
    return r;
}
