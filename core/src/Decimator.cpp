#include "synth/Decimator.h"
#include "synth/Math.h"

namespace synth
{
namespace
{
    double besselI0 (double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 64; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1.0e-18 * sum)
                break;
        }
        return sum;
    }
}

// Kaiser-windowed ideal half-band. Every second tap is zero, except the centre (0.5).
void FirHalfBand::design (int taps, double beta) noexcept
{
    numTaps = taps;
    const int centre = (taps - 1) / 2;
    numPairs = (centre + 1) / 2;

    double sum = 0.0;
    for (int i = 0; i < numPairs; ++i)
    {
        const int m = 2 * i + 1;
        const double ideal = std::sin (pi * m / 2.0) / (pi * m);
        const double r = static_cast<double> (m) / (centre + 1);
        const double window = besselI0 (beta * std::sqrt (1.0 - r * r)) / besselI0 (beta);
        pairs[static_cast<std::size_t> (i)] = ideal * window;
        sum += 2.0 * ideal * window;
    }
    for (int i = 0; i < numPairs; ++i)        // make the gain at 0 Hz exactly 1
        pairs[static_cast<std::size_t> (i)] *= 0.5 / sum;
    reset();
}

void FirHalfBand::reset() noexcept
{
    history.fill (0.0f);
    write = 0;
}

// Elliptic half-band design for two allpass chains (standard theta-function series).
void IirHalfBand::design (int n, double transition) noexcept
{
    count = n;
    double k = std::tan ((1.0 - 2.0 * transition) * pi / 4.0);
    k *= k;
    const double kk = std::pow (1.0 - k * k, 0.25);
    const double e = 0.5 * (1.0 - kk) / (1.0 + kk);
    const double e4 = e * e * e * e;
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    const int order = 2 * n + 1;

    for (int index = 0; index < n; ++index)
    {
        const int c = index + 1;
        double num = 0.0, den = 0.5, sign = 1.0;
        for (int i = 0; i < 12; ++i, sign = -sign)
            num += sign * std::pow (q, i * (i + 1)) * std::sin ((2 * i + 1) * c * pi / order);
        sign = -1.0;
        for (int i = 1; i < 12; ++i, sign = -sign)
            den += sign * std::pow (q, i * i) * std::cos (2 * i * c * pi / order);
        const double w = std::pow (q, 0.25) * num / den;
        const double w2 = w * w;
        const double x = std::sqrt ((1.0 - w2 * k) * (1.0 - w2 / k)) / (1.0 + w2);
        coef[static_cast<std::size_t> (index)] = (1.0 - x) / (1.0 + x);
    }
    reset();
}

void IirHalfBand::reset() noexcept
{
    x1.fill (0.0);
    y1.fill (0.0);
}

float IirHalfBand::process (float first, float second) noexcept
{
    double path0 = second, path1 = first;
    for (int i = 0; i < count; ++i)
    {
        const auto s = static_cast<std::size_t> (i);
        double& x = (i & 1) == 0 ? path0 : path1;
        const double y = coef[s] * (x - y1[s]) + x1[s];
        x1[s] = x;
        y1[s] = flushTiny (y);
        x = y;
    }
    return static_cast<float> (0.5 * (path0 + path1));
}

double IirHalfBand::lowFrequencyDelay() const noexcept
{
    // Each allpass (a + z^-2) / (1 + a z^-2) delays 2(1 - a)/(1 + a) input samples at 0 Hz.
    // Path 0 sees the later sample, path 1 the earlier one (one extra input sample).
    double d0 = 0.0, d1 = 1.0;
    for (int i = 0; i < count; ++i)
    {
        const double a = coef[static_cast<std::size_t> (i)];
        ((i & 1) == 0 ? d0 : d1) += 2.0 * (1.0 - a) / (1.0 + a);
    }
    // The two paths have equal gain at 0 Hz, so their delays average.
    // The output is formed when the second sample (index 1) has arrived.
    return 0.5 * (d0 + d1) - 1.0;
}

void Decimator::prepare (int factor, DecimatorType type) noexcept
{
    namespace d = decimator_design;
    factor_ = factor == 4 ? 4 : 2;
    type_ = type;

    // Final stage: pass to 18/88.2 of its input rate, stop from 26.1/88.2.
    firFinal.design (d::firTapsFinal, d::firKaiserBeta);
    iirFinal.design (d::iirCoefsFinal, 0.5 - 2.0 * d::passbandEdge);
    // First 4x stage: same audio band at twice the rate, so its transition is much wider.
    firFirst.design (d::firTapsFirst, d::firKaiserBeta);
    iirFirst.design (d::iirCoefsFirst, 0.5 - d::passbandEdge);

    // Delay in processing samples, measured from the first sample of each output group.
    double delay = sourceDelay;
    if (type_ == DecimatorType::linearPhaseFir)
    {
        delay += firFinal.delayInInputSamples() * (factor_ == 4 ? 2 : 1);
        if (factor_ == 4)
            delay += firFirst.delayInInputSamples();
        delay -= factor_ - 1;
        const int whole = static_cast<int> (delay);
        padding = (factor_ - whole % factor_) % factor_;
        latency = (whole + padding) / factor_;
    }
    else
    {
        if (factor_ == 4)
            delay += iirFirst.lowFrequencyDelay() + 2.0 * iirFinal.lowFrequencyDelay();
        else
            delay += iirFinal.lowFrequencyDelay();
        padding = 0;                                       // not linear phase: round for the report
        latency = std::max (0, static_cast<int> (std::lround (delay / factor_)));
    }
    reset();
}

void Decimator::reset() noexcept
{
    firFirst.reset();
    firFinal.reset();
    iirFirst.reset();
    iirFinal.reset();
    padLine.fill (0.0f);
    padWrite = 0;
}

float Decimator::pad (float x) noexcept
{
    if (padding == 0)
        return x;
    const float out = padLine[static_cast<std::size_t> (padWrite)];
    padLine[static_cast<std::size_t> (padWrite)] = x;
    padWrite = padWrite + 1 == padding ? 0 : padWrite + 1;
    return out;
}

float Decimator::process (const float* in) noexcept
{
    float v[4] {};
    for (int i = 0; i < factor_; ++i)
        v[i] = pad (in[i]);

    if (type_ == DecimatorType::linearPhaseFir)
    {
        if (factor_ == 4)
        {
            // Each stage forms its output on the second sample of a pair.
            for (int p = 0; p < 2; ++p)
            {
                firFirst.push (v[2 * p]);
                firFirst.push (v[2 * p + 1]);
                v[p] = firFirst.output();
            }
        }
        firFinal.push (v[0]);
        firFinal.push (v[1]);
        return firFinal.output();
    }

    if (factor_ == 4)
    {
        v[0] = iirFirst.process (v[0], v[1]);
        v[1] = iirFirst.process (v[2], v[3]);
    }
    return iirFinal.process (v[0], v[1]);
}
} // namespace synth
