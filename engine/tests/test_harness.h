// test_harness.h — a tiny test framework with no dependencies.
//
//   TEST(name) { CHECK(cond); CHECK_EQ(a, b); }
//
// Each test registers itself before main() runs. A failed CHECK prints the
// file, line and expression, then ends that test (the others still run).

#pragma once

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace khel::test {

struct Failure {};

struct TestCase {
    const char* name;
    std::function<void()> body;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> body) {
        registry().push_back({name, std::move(body)});
    }
};

inline void fail(const char* file, int line, const std::string& what) {
    std::printf("    FAILED %s:%d: %s\n", file, line, what.c_str());
    throw Failure{};
}

inline int run_all() {
    int failed = 0;
    for (const auto& t : registry()) {
        std::printf("[ RUN  ] %s\n", t.name);
        try {
            t.body();
            std::printf("[  OK  ] %s\n", t.name);
        } catch (const Failure&) {
            ++failed;
            std::printf("[ FAIL ] %s\n", t.name);
        }
    }
    std::printf("\n%zu tests, %d failed\n", registry().size(), failed);
    return failed == 0 ? 0 : 1;
}

}  // namespace khel::test

#define KHEL_CAT2(a, b) a##b
#define KHEL_CAT(a, b) KHEL_CAT2(a, b)

#define TEST(name)                                                       \
    static void name();                                                  \
    static ::khel::test::Registrar KHEL_CAT(reg_, name){#name, &name};   \
    static void name()

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) ::khel::test::fail(__FILE__, __LINE__, #cond);      \
    } while (0)

#define CHECK_EQ(a, b)                                                   \
    do {                                                                 \
        const auto va = (a);                                             \
        const auto vb = (b);                                             \
        if (!(va == vb))                                                 \
            ::khel::test::fail(__FILE__, __LINE__,                       \
                               std::string(#a " == " #b "  (got ") +     \
                                   std::to_string(va) + " vs " +         \
                                   std::to_string(vb) + ")");            \
    } while (0)
