typedef int v4 __attribute__((vector_size(16)));
__attribute__((export_name("addv"))) v4 addv(v4 a, v4 b) { return a + b; }
