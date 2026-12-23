#pragma once
// Minimal test runner used with CTest (D103). No downloads or dependencies.
#include <cstdio>
#include <functional>
#include <vector>

namespace testing_
{
struct Case { const char* name; std::function<void()> run; };
inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int& failures() { static int f = 0; return f; }
struct Register { Register (const char* n, void (*fn)()) { cases().push_back ({ n, fn }); } };

inline int runAll()
{
    int failedCases = 0;
    for (const auto& c : cases())
    {
        const int before = failures();
        c.run();
        const bool ok = failures() == before;
        failedCases += ok ? 0 : 1;
        std::printf ("[%s] %s\n", ok ? "pass" : "FAIL", c.name);
    }
    std::printf ("%zu cases, %d failed\n", cases().size(), failedCases);
    return cases().empty() || failedCases != 0 ? 1 : 0;
}
}

#define TEST_CASE(id) \
    static void id(); \
    static const testing_::Register register_##id (#id, &id); \
    static void id()

#define CHECK(condition) \
    do { if (! (condition)) { ++testing_::failures(); \
         std::printf ("  %s:%d: CHECK(%s)\n", __FILE__, __LINE__, #condition); } } while (false)
