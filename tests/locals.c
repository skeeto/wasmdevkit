// At -O2, put() keeps old in the local that had i, which is no longer used.
#include <stdio.h>

typedef struct {
    int key;
    int value;
} Slot;

__attribute__((noinline))
static int put(Slot *slots, int i, int value)
{
    Slot *s = slots + i;
    int old = s->value;
    s->value = value;
    if (old < 0) {
        __builtin_trap();
    }
    return old;
}

int main(void)
{
    static Slot slots[2] = {{1, 10}, {2, 20}};
    printf("%d %d\n", put(slots, 0, 5), put(slots, 1, 6));
}
