// resumes: throws in coroutines, constructors, callbacks and initializers
#include <algorithm>
#include <any>
#include <coroutine>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#define NOINLINE __attribute__((noinline))

struct D { int id; ~D() { std::printf("~D %d\n", id); } };
NOINLINE void raise(int k)
{
    if (k == 0) throw k;
    if (k == 1) throw std::runtime_error("one");
    if (k == 2) throw D{2};
    if (k == 3) throw std::make_exception_ptr(3);
    throw std::string("many");
}
struct Task {
    struct promise_type {
        std::exception_ptr e;
        Task get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() { e = std::current_exception(); }
    };
    std::coroutine_handle<promise_type> h;
    ~Task() { h.destroy(); }
};
NOINLINE Task coro(int k)
{
    D d{40};
    co_await std::suspend_always{};
    try {
        raise(k);
    } catch (int i) {
        std::printf("coro int %d\n", i);
    }
    co_await std::suspend_always{};
    raise(k+1);
}
NOINLINE void coroutine(int k)
{
    Task t = coro(k);
    try {
        while (!t.h.done()) t.h.resume();
        if (t.h.promise().e) std::rethrow_exception(t.h.promise().e);
    } catch (std::exception &e) {
        std::printf("coroutine %s\n", e.what());
    } catch (D &d) {
        std::printf("coroutine D %d\n", d.id);
    } catch (...) {
        std::printf("coroutine ...\n");
    }
}
struct M {
    D a;
    std::string s;
    M(int k) try : a{50}, s((raise(k), "x")) {
    } catch (int i) {
        std::printf("ctor int %d\n", i);        // rethrown at its end
    }
};
NOINLINE int guarded(int k)
{
    static int v = (raise(k), 1);
    return v;
}
NOINLINE int cmp(void const *a, void const *)
{
    raise(*(int const *)a % 2);
    return 0;
}
struct Elem {
    static inline int n = 0;
    int id = n++;
    Elem() { if (id == 2) raise(1); }
    ~Elem() { std::printf("~Elem %d\n", id); }
};
NOINLINE void misc(int k)
{
    int v[4] = {2, 4, 6, 8};
    switch (k) {
    case 0: { M m(0); } break;
    case 1: { M m2(1); } break;
    case 2: guarded(0); break;
    case 3: guarded(1); break;
    case 4: std::qsort(v, 4, 4, cmp); break;
    case 5: delete[] new Elem[4]; break;
    case 6: std::sort(v, v+4, [](int a, int b) { raise(a%2+1); return a<b; }); break;
    case 7: { std::vector<std::unique_ptr<D>> u; u.emplace_back(new D{70}); raise(2); } break;
    case 8: (void)std::any_cast<int>(std::any(std::string("x"))); break;
    case 9: { std::function<void(int)> f = [](int i) { D d{90}; raise(i); }; f(3); } break;
    case 10: try { raise(0); } catch (...) { D d{100}; throw std::logic_error("replaced"); } break;
    case 11: try { throw; } catch (...) { } break;
    }
}
int main(int argc, char **)
{
    for (int k = 0; k < 4; k++) coroutine(k);
    for (int k = 0; k < 11; k++) {
        try {
            misc(k);
        } catch (int i) {
            std::printf("%d: int %d\n", k, i);
        } catch (std::logic_error &e) {
            std::printf("%d: logic %s\n", k, e.what());
        } catch (std::exception &e) {
            std::printf("%d: %s\n", k, e.what());
        } catch (...) {
            std::printf("%d: ...\n", k);
        }
    }
    static D last{1000};
    return argc - 1;
}
