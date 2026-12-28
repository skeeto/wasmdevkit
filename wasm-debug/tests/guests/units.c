// Two sources, each with a variable of its own that the other changes.
static int here = 1;

void there(int *);                  // unit.c's

int main(void)
{
    there(&here);                   // at first
    there(&here);                   // and then
    return here;
}
