// deep64: a wasm64 program that overflows its stack
static int recurse(int n)
{
    volatile char big[1024];
    big[n&1023] = (char)n;
    return n ? recurse(n+1) + big[(n+1)&1023] : 0;
}

__attribute((export_name("_start"))) void start(void) { recurse(1); }
