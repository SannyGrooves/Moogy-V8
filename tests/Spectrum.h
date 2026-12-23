#pragma once
// The T05 spectrum method: 65,536 points with a 7-term Blackman-Harris window.
#include "TestUtil.h"

namespace testutil
{
using synth::pi;
constexpr std::size_t fftSize = 65536;

// 7-term Blackman-Harris window.
inline double spectrumWindow (std::size_t n)
{
    static const double a[] = { 0.27105140069342, 0.43329793923448, 0.21812299954311, 0.06592544638803,
                                0.01081174209837, 0.00077658482522, 0.00001388721735 };
    double sum = 0.0;
    for (int k = 0; k < 7; ++k)
        sum += (k % 2 == 0 ? 1.0 : -1.0) * a[k] * std::cos (2.0 * pi * k * static_cast<double> (n) / fftSize);
    return sum;
}

struct SpectrumResult
{
    double belowFundamentalDb = 0.0, belowStrongestDb = 0.0, worstHz = 0.0, below18kDb = 0.0;
};

inline SpectrumResult analyse (const std::vector<double>& y, double f0, double rate)
{
    std::vector<std::complex<double>> a (fftSize);
    for (std::size_t n = 0; n < fftSize; ++n)
        a[n] = y[n] * spectrumWindow (n);
    fft (a);
    const double binHz = rate / fftSize;
    std::vector<char> wanted (fftSize / 2, 0);
    for (int b = 0; b <= 8; ++b)
        wanted[static_cast<std::size_t> (b)] = 1;
    double fundamental = 0.0, strongest = 0.0;
    for (int h = 1; h * f0 < rate / 2.0; ++h)
    {
        const long centre = std::lround (h * f0 / binHz);
        for (long b = centre - 8; b <= centre + 8; ++b)
            if (b >= 0 && b < static_cast<long> (fftSize / 2))
            {
                wanted[static_cast<std::size_t> (b)] = 1;
                const double m = std::abs (a[static_cast<std::size_t> (b)]);
                if (h == 1) fundamental = std::max (fundamental, m);
                if (h * f0 < 20000.0) strongest = std::max (strongest, m);
            }
    }
    double worst = 0.0, worst18 = 0.0, worstHz = 0.0;
    for (std::size_t b = 0; b < fftSize / 2 && b * binHz < 20000.0; ++b)
        if (! wanted[b])
        {
            const double m = std::abs (a[b]);
            if (m > worst) { worst = m; worstHz = b * binHz; }
            if (b * binHz < 18000.0) worst18 = std::max (worst18, m);
        }
    return { toDb (worst / fundamental), toDb (worst / strongest), worstHz, toDb (worst18 / fundamental) };
}
} // namespace testutil
