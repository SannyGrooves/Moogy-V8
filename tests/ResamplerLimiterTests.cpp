// Phase 1: oversampling (D114). (The F28 safety limiter and its tests were removed in 1.3:
// the output multiband compressor is the last stage, tested in MultibandTests.cpp.)
#include "TestHarness.h"
#include "TestUtil.h"

using namespace testutil;
using synth::DecimatorType;

TEST_CASE (fir_meets_ripple_and_rejection_at_2x_and_4x)
{
    for (int factor : { 2, 4 })
    {
        const auto r = measureResampler (factor, DecimatorType::linearPhaseFir);
        std::printf ("  FIR %dx: ripple %.5f dB, rejection %.1f dB\n", factor, r.rippleDb, r.rejectionDb);
        CHECK (r.rippleDb <= 0.1);
        CHECK (r.rejectionDb >= 80.0);
    }
}

TEST_CASE (fir_latency_matches_report_and_is_at_most_1ms)
{
    for (int factor : { 2, 4 })
        for (double rate : hostRates)
        {
            synth::Decimator d;
            d.prepare (factor, DecimatorType::linearPhaseFir);
            CHECK (d.latencySamples() * 1000.0 / rate <= 1.0);

            // A source impulse for output time 10 leaves the oscillator 1 processing sample late.
            std::vector<float> in (static_cast<std::size_t> (200 * factor), 0.0f), out;
            in[static_cast<std::size_t> (10 * factor + synth::Decimator::sourceDelay)] = 1.0f;
            for (int m = 0; m < 200; ++m)
                out.push_back (d.process (in.data() + m * factor));
            const int expected = 10 + d.latencySamples();
            const auto top = std::max_element (out.begin(), out.end()) - out.begin();
            CHECK (top == expected);
            for (int k = 1; k < d.latencySamples(); ++k)     // linear phase: symmetric around it
                CHECK (std::abs (out[static_cast<std::size_t> (expected - k)] - out[static_cast<std::size_t> (expected + k)]) < 1.0e-6f);
        }
}

TEST_CASE (downsampler_flushes_to_exact_zero)
{
    synth::Decimator d;
    d.prepare (4, DecimatorType::linearPhaseFir);
    float in[4] { 1.0f, -1.0f, 1.0f, -1.0f };
    d.process (in);
    float zero[4] {};
    float last = 1.0f;
    for (int i = 0; i < 80; ++i)
        last = d.process (zero);
    CHECK (last == 0.0f);
}

// D033: at most 18 samples and 0.5 ms at every supported rate, 2x and 4x, plus the output
// multiband's 5 ms lookahead (added in 1.3 at the owner's request).
TEST_CASE (engine_latency_is_within_d033_plus_the_lookahead)
{
    for (int factor : { 2, 4 })
        for (double rate : hostRates)
        {
            Rig rig (rate, factor);
            const int lookahead = synth::MultibandLimiter::lookaheadSamples (rate);
            const int engine = rig.engine->latencySamples() - lookahead;
            CHECK (lookahead == static_cast<int> (std::lround (0.005 * rate)));
            CHECK (engine > 0);
            CHECK (engine <= 18);
            CHECK (engine * 1000.0 / rate <= 0.5);
        }
}

int main() { return testing_::runAll(); }
