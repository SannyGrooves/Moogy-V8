// Compares the two downsampler designs (D024, D114). Prints Markdown.
#include "TestUtil.h"

#include <chrono>
#include <cstdio>

using namespace testutil;
using namespace synth;

namespace
{
    // Group delay at the 44.1 kHz audio frequency f, in output samples, from the measured response.
    double groupDelay (const std::vector<double>& h, double f, int factor)
    {
        const double os = 44100.0 * factor;
        std::complex<double> sum = 0.0, weighted = 0.0;
        for (std::size_t n = 0; n < h.size(); ++n)
        {
            const auto term = h[n] * std::polar (1.0, -2.0 * pi * f / os * static_cast<double> (n));
            sum += term;
            weighted += term * static_cast<double> (n);
        }
        return (weighted / sum).real() / factor;
    }

    double nanosecondsPerOutput (int factor, DecimatorType type)
    {
        Decimator d;
        d.prepare (factor, type);
        Random r;
        r.seed (1);
        float in[256];
        for (auto& v : in)
            v = static_cast<float> (r.bipolar());
        volatile float sink = 0.0f;
        constexpr int count = 5000000;
        const auto start = std::chrono::steady_clock::now();
        float total = 0.0f;
        for (int i = 0; i < count; ++i)
            total += d.process (in + (i % 60) * 4);
        sink = total;
        (void) sink;
        return std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / count;
    }
}

int main()
{
    std::printf ("## Downsampler comparison\n\n");
    std::printf ("Measured from the real code at a 44.1 kHz output. Limits: ripple at most 0.1 dB to 18 kHz; rejection at least 80 dB "
                 "from 26.1 kHz for bands that fold below 18 kHz. Frequencies scale with the output rate.\n\n");
    std::printf ("| Design | Factor | Ripple dB | Rejection dB | Delay change 20 Hz to 10 / 18 kHz, samples | Added latency, samples | ns per output sample, one channel |\n");
    std::printf ("|---|---|---|---|---|---|---|\n");
    for (auto type : { DecimatorType::linearPhaseFir, DecimatorType::polyphaseIir })
        for (int factor : { 2, 4 })
        {
            const bool fir = type == DecimatorType::linearPhaseFir;
            const auto m = measureResampler (factor, type);
            const auto h = equivalentImpulse (factor, type, fir ? 128 : 4096);
            const double base = groupDelay (h, 20.0, factor);
            Decimator d;
            d.prepare (factor, type);
            std::printf ("| %s | %dx | %.5f | %.1f | %.2f / %.2f | %d | %.0f |\n", fir ? "Linear-phase FIR" : "Polyphase IIR",
                         factor, m.rippleDb, m.rejectionDb,
                         groupDelay (h, 10000.0, factor) - base, groupDelay (h, 18000.0, factor) - base,
                         d.latencySamples(), nanosecondsPerOutput (factor, type));
        }
    std::printf ("\n## Engine latency (FIR)\n\n| Host rate | 2x samples | 2x ms | 4x samples | 4x ms | Scaled passband edge | Scaled stopband start |\n|---|---|---|---|---|---|---|\n");
    for (double rate : hostRates)
    {
        Rig two (rate, 2), four (rate, 4);
        std::printf ("| %.1f kHz | %d | %.3f | %d | %.3f | %.1f kHz | %.1f kHz |\n", rate / 1000.0,
                     two.engine->latencySamples(), two.engine->latencySamples() * 1000.0 / rate,
                     four.engine->latencySamples(), four.engine->latencySamples() * 1000.0 / rate,
                     18.0 * rate / 44100.0, 26.1 * rate / 44100.0);
    }
}
