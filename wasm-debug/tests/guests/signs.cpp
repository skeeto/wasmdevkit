// signs: exports for the list of what can be called: by odd names, and with
// signatures that Wasm has in another way
#define EXPORT(n) extern "C" __attribute__((export_name(n)))

struct Big  { int a, b, c; };
struct None {};
struct Pt   { int x, y; };

static Big last;

EXPORT("make")       Big   make(int n)            { return last = {n, n+1, n+2}; }
EXPORT("maker")      int   maker(void)            { return last.a + last.b + last.c; }
EXPORT("remake")     int   remake(Pt a, Pt b)     { return a.x*b.x + a.y*b.y; }
EXPORT("empty")      int   empty(None, int n)     { return n; }
EXPORT("variadic")   int   variadic(int n, ...)   { return n; }
EXPORT("two words")  int   words(int a, int b)    { return a*b; }
EXPORT("say \"hi\"") int   say(void)              { return 7; }
EXPORT("apply")      void  apply(void (*fn)(Pt *), Pt *p, unsigned char const *s, float (&r)[3])
{
    fn(p);
    r[0] = s[0];
}
