#include "common/move_only_function.h"
#include "Testing.h"

#include <array>
#include <memory>
#include <string>
#include <type_traits>

using namespace ailo;

namespace {

// Counts how many instances are alive, to check that every stored callable is destroyed exactly once.
struct Counted {
    static inline int alive = 0;

    Counted() { alive++; }
    Counted(const Counted&) { alive++; }
    Counted(Counted&&) noexcept { alive++; }
    ~Counted() { alive--; }
};

void testEmpty() {
    move_only_function<void()> empty;
    CHECK(!empty);

    move_only_function<void()> fromNull = nullptr;
    CHECK(!fromNull);

    void (*nullPointer)() = nullptr;
    move_only_function<void()> fromNullPointer = nullPointer;
    CHECK(!fromNullPointer);
}

void testCalls() {
    move_only_function<int(int, int)> add = [](int a, int b) { return a + b; };
    REQUIRE(add);
    CHECK_EQ(add(2, 3), 5);

    int counter = 0;
    move_only_function<void(int&)> increment = [](int& value) { value++; };
    increment(counter);
    increment(counter);
    CHECK_EQ(counter, 2);

    move_only_function<std::string(std::string)> twice = [](std::string s) { return s + s; };
    CHECK_EQ(twice("ab"), std::string("abab"));

    // A mutable lambda keeps its state between calls.
    move_only_function<int()> next = [n = 0]() mutable { return ++n; };
    next();
    CHECK_EQ(next(), 2);
}

void testMoveOnlyCallable() {
    auto value = std::make_unique<int>(7);
    move_only_function<int()> f = [value = std::move(value)] { return *value; };
    CHECK_EQ(f(), 7);

    move_only_function<int()> moved = std::move(f);
    CHECK(!f);
    CHECK_EQ(moved(), 7);
}

void testLifetime(bool large) {
    Counted::alive = 0;
    {
        std::array<char, 64> padding {};
        move_only_function<int()> f;
        if (large) {
            f = [counted = Counted {}, padding] { return int(padding.size()); };
        } else {
            f = [counted = Counted {}] { return 1; };
        }
        CHECK_EQ(Counted::alive, 1);

        move_only_function<int()> g = std::move(f);
        CHECK_EQ(Counted::alive, 1);
        CHECK_EQ(g(), large ? 64 : 1);

        g = nullptr;
        CHECK_EQ(Counted::alive, 0);

        g = [counted = Counted {}] { return 2; };
        f = std::move(g);
        CHECK_EQ(Counted::alive, 1);
    }
    CHECK_EQ(Counted::alive, 0);
}

void testSelfMove() {
    move_only_function<int()> f = [] { return 3; };
    auto& alias = f;
    f = std::move(alias);
    REQUIRE(f);
    CHECK_EQ(f(), 3);
}

void testQualifiers() {
    // A const signature calls the callable as const, so it works through a const reference.
    const move_only_function<int() const> constant = [] { return 4; };
    CHECK_EQ(constant(), 4);
    static_assert(!std::is_constructible_v<move_only_function<int() const>, decltype([n = 0]() mutable { return ++n; })>);

    move_only_function<int(int) noexcept> doubled = [](int x) noexcept { return 2 * x; };
    static_assert(noexcept(doubled(1)));
    CHECK_EQ(doubled(3), 6);
    static_assert(!std::is_constructible_v<move_only_function<void() noexcept>, void (*)()>);

    const move_only_function<int() const noexcept> both = []() noexcept { return 5; };
    CHECK_EQ(both(), 5);
}

void testSwapAndNull() {
    move_only_function<int()> a = [] { return 1; };
    move_only_function<int()> b;
    CHECK(b == nullptr);
    CHECK(a != nullptr);

    swap(a, b);
    CHECK(a == nullptr);
    REQUIRE(b);
    CHECK_EQ(b(), 1);

    move_only_function<int()> c = [] { return 2; };
    b.swap(c);
    CHECK_EQ(b(), 2);
    CHECK_EQ(c(), 1);
}

}

void runMoveOnlyFunctionTests() {
    ailo::test::run("move_only_function/testEmpty", testEmpty);
    ailo::test::run("move_only_function/testCalls", testCalls);
    ailo::test::run("move_only_function/testMoveOnlyCallable", testMoveOnlyCallable);
    ailo::test::run("move_only_function/testLifetimeInline", [] { testLifetime(false); });
    ailo::test::run("move_only_function/testLifetimeHeap", [] { testLifetime(true); });
    ailo::test::run("move_only_function/testSelfMove", testSelfMove);
    ailo::test::run("move_only_function/testQualifiers", testQualifiers);
    ailo::test::run("move_only_function/testSwapAndNull", testSwapAndNull);
}
