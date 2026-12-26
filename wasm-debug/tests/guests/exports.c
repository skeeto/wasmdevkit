// A module of no WASI, for the tests: its exports are called one by one
volatile int started, stop;

int add(int a, int b)
{
    int r = a + b;
    return r;
}

int spin(void)  // until it is told to stop
{
    started = 1;
    while (!stop) {
        started++;
    }
    return 7;
}

int outer(void)
{
    int r = spin();
    return r + 1;
}
