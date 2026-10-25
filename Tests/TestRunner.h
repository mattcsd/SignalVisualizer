#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace test
{
struct TestCase
{
    const char* name = "";
    std::function<void()> fn;
};

struct Registry
{
    std::vector<TestCase> cases;

    void add (const char* name, std::function<void()> fn) { cases.push_back ({ name, std::move (fn) }); }

    static Registry& get()
    {
        static Registry r;
        return r;
    }

    int runAll()
    {
        int failed = 0;
        for (auto& c : cases)
        {
            std::printf ("[ RUN  ] %s\n", c.name);
            const int before = failures();
            c.fn();
            const int delta = failures() - before;
            if (delta == 0)
                std::printf ("[  OK  ] %s\n", c.name);
            else
            {
                std::printf ("[ FAIL ] %s (%d failure%s)\n", c.name, delta, delta == 1 ? "" : "s");
                ++failed;
            }
        }

        std::printf ("\n%d/%zu test cases passed, %d assertion failure(s)\n",
                     static_cast<int> (cases.size()) - failed, cases.size(), failures());
        return failed == 0 ? 0 : 1;
    }

    static int& failures()
    {
        static int f = 0;
        return f;
    }
};

struct Registrar
{
    Registrar (const char* name, std::function<void()> fn) { Registry::get().add (name, std::move (fn)); }
};
} // namespace test

#define TEST_CONCAT_IMPL(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT_IMPL (a, b)

#define TEST(name)                                                                  \
    static void test_##name();                                                      \
    static test::Registrar TEST_CONCAT (registrar_, name) (#name, test_##name);     \
    static void test_##name()

#define CHECK(cond)                                                                 \
    do                                                                              \
    {                                                                               \
        if (! (cond))                                                               \
        {                                                                           \
            ++test::Registry::failures();                                           \
            std::printf ("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                           \
    } while (false)

#define CHECK_EQ(a, b)                                                              \
    do                                                                              \
    {                                                                               \
        const auto _a = (a);                                                        \
        const auto _b = (b);                                                        \
        if (! (_a == _b))                                                           \
        {                                                                           \
            ++test::Registry::failures();                                           \
            std::printf ("    FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b); \
        }                                                                           \
    } while (false)

#define CHECK_NEAR(a, b, tol)                                                       \
    do                                                                              \
    {                                                                               \
        const double _a = static_cast<double> (a);                                  \
        const double _b = static_cast<double> (b);                                  \
        const double _t = static_cast<double> (tol);                                \
        if (std::fabs (_a - _b) > _t)                                               \
        {                                                                           \
            ++test::Registry::failures();                                           \
            std::printf ("    FAIL %s:%d: %s (%.9g) != %s (%.9g), tol %g\n",        \
                         __FILE__, __LINE__, #a, _a, #b, _b, _t);                   \
        }                                                                           \
    } while (false)
