// A library with a constructor: the linker wraps its exports for that.
struct Room {
    int left;
    Room() { left = begin(); }
    static int begin();
};

int Room::begin()
{
    volatile int n = 655;
    return n;
}

static Room all;

extern "C" __attribute((export_name("room")))
int room(int want)
{
    int r = all.left - want;    // the export's first line
    return r;
}
