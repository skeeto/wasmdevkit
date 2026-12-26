// A tight loop, with no calls in it.
int main(void)
{
    for (volatile unsigned i = 0;; i++) {}
}
