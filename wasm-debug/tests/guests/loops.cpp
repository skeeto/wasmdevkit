// Calls that a loop follows at once, one that begins an inlined function.
static volatile int turns, pings;

__attribute((noinline)) static int poll()
{
    return ++turns % 3 == 0;
}

static inline void waitfor()
{
    while (!poll()) {
    }
}

__attribute((noinline)) static void ping()
{
    pings++;
}

__attribute((noinline)) static void pong()
{
    pings--;
}

int main()
{
    ping();
    waitfor();
    pong();
    return 0;
}
