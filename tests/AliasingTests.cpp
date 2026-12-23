// T05: every approved case against the D107 limit. FM cases are added when F12 is built.
#include "AliasingCases.h"
#include "TestHarness.h"

#include <cstdio>

using namespace testutil;
using namespace testutil::t05;

TEST_CASE (t05_the_limit_rejects_a_saw_without_anti_aliasing)
{
    const double rate = 44100.0, f0 = noteHz (108);
    std::vector<double> naive (fftSize);
    double phase = 0.123;
    for (auto& v : naive)
    {
        v = 2.0 * phase - 1.0;
        phase += f0 / rate;
        phase -= std::floor (phase);
    }
    CHECK (analyse (naive, f0, rate).belowFundamentalDb > limitDb);
}

TEST_CASE (t05_every_case_meets_d107)
{
    int cases = 0;
    double worst[2] { -400.0, -400.0 };
    const auto judge = [&] (const Shape& s, int note, double ratio, double rate, int factor)
    {
        const double db = measure (s, note, ratio, rate, factor).belowFundamentalDb;
        ++cases;
        auto& w = worst[factor == 2 ? 0 : 1];
        w = std::max (w, db);
        if (! (db <= limitDb))
            std::printf ("  over the limit: %s, note %d, ratio %.1f, %.0f Hz, %dx: %.1f dB\n", s.name, note, ratio, rate, factor, db);
        CHECK (db <= limitDb);
    };
    for (int factor : { 2, 4 })
        for (double rate : { 44100.0, 48000.0 })
        {
            for (const auto& s : shapes)
                for (int note : { 72, 84, 96, 108 })
                    judge (s, note, 0.0, rate, factor);
            for (const auto* s : syncFollowers)
                for (int note : { 84, 96 })
                    for (double ratio : { 1.5, 2.7 })
                        judge (*s, note, ratio, rate, factor);
        }
    std::printf ("  %d cases; worst %.1f dB at 2x, %.1f dB at 4x (limit %.0f)\n", cases, worst[0], worst[1], limitDb);
    CHECK (cases == 128);
}

int main() { return testing_::runAll(); }
