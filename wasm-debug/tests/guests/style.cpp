// Strings as a program of one's own has them, and what is hovered over.
using u8 = unsigned char;
using iz = decltype((u8 *)0 - (u8 *)0);

struct Str {
    union {
        u8         *data = 0;
        char const *cdata;
    };
    iz len = 0;

    Str() = default;
    constexpr Str(u8 *d, iz n) : data{d}, len{n} {}
    template<iz N>
    constexpr Str(char const (&s)[N]) : cdata{s}, len{N-1} {}
};

struct Plain { u8 *data; iz len; };

struct Map {
    Map *child[4];
    int  key;
    Str  val;
};

static Str find(Map **m, int key)
{
    for (; *m; m = &(*m)->child[key & 3]) {
        if ((*m)->key == key) {
            return (*m)->val;
        }
    }
    return {};
}

extern "C" [[clang::export_name("run")]] iz run(int n)
{
    Str   text  = "one,two,three";
    Str   head  = {text.data, 3};
    Plain plain = {text.data+4, 3};
    Map   leaf  = {{}, 2, text};
    Map   root  = {{0, 0, &leaf}, 1, head};
    Map  *top   = &root;
    Str   found = find(&top, n);
    return found.len + plain.len;  // the end
}
