// Freestanding C++: classes, templates, and virtual calls with no runtime
// library at all.
struct Shape {
    virtual int area() const { return 0; }
};

struct Square : Shape {
    int side;
    explicit Square(int s) : side{s} {}
    int area() const override { return side * side; }
};

template<typename T>
static T twice(T x)
{
    return x + x;
}

__attribute__((noinline))
static int measure(const Shape &s)
{
    return s.area();
}

extern "C" __attribute__((export_name("area")))
int area(int side)
{
    Square sq{side};
    return twice(measure(sq));
}
