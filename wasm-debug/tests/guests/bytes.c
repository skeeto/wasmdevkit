// Bytes by their address, for an export's arguments.
#define EXPORT(n) __attribute__((export_name(#n)))

static int depth;

EXPORT(length) int length(char *s)
{
    int n = 0;
    for (; s[n]; n++) {}
    return n;
}

EXPORT(sum) int sum(unsigned char *p, int n)
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        r += p[i];
    }
    return r;
}

EXPORT(fill) int fill(unsigned char *to, char *from, int n)
{
    for (int i = 0; i < n; i++) {
        to[i] = (unsigned char)from[i];
    }
    return sum(to, n) - sum((unsigned char *)from, n);
}

EXPORT(both) double both(float a, double b, long long c)
{
    depth++;
    return a + b + (double)c;
}
