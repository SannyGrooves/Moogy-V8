#pragma once
// Helpers shared by the Phase 1 tests and measurement tools. Not part of the plug-in.
#include "synth/SynthEngine.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

namespace testutil
{
constexpr double hostRates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };

inline double toDb (double gain) { return 20.0 * std::log10 (std::max (gain, 1.0e-12)); }

// One clean voice: a single triangle, filters off, full sustain, no velocity response,
// and the output multiband off (its compression and warmth would change what the voice
// tests measure). Tests of the output stage switch it on themselves.
inline synth::Patch cleanPatch (synth::Waveform wave = synth::Waveform::triangle)
{
    synth::Patch p;
    auto& l = p.layer[0];
    l.osc[0].wave = wave;
    l.osc[0].level = 0.7f;
    l.svf.on = false;
    l.ladder.on = false;
    l.velocitySensitivity = 0.0f;
    for (auto& e : l.env)
        e.sustain = 1.0f;
    p.multiband.warmth = 0.0f;           // the output's analog warmth would colour the clean voice
    p.multiband.on = false;              // its compression would change the voice's level
    return p;
}

struct Rig
{
    std::unique_ptr<synth::SynthEngine> engine = std::make_unique<synth::SynthEngine>();
    std::vector<float> left, right;      // everything rendered so far

    explicit Rig (double rate = 48000.0, int oversampling = 2,
                  synth::DecimatorType type = synth::DecimatorType::linearPhaseFir)
    {
        synth::SynthEngine::Options o;
        o.oversampling = oversampling;
        o.decimator = type;
        engine->prepare (rate, o);
        sampleRate = rate;
    }
    Rig (const synth::Patch& p, double rate = 48000.0, int oversampling = 2) : Rig (rate, oversampling) { set (p); }

    double sampleRate = 48000.0;

    void set (const synth::Patch& p) { engine->publishPatch (p); }
    void midi (int a, int b, int c)
    {
        const std::uint8_t d[3] { static_cast<std::uint8_t> (a), static_cast<std::uint8_t> (b), static_cast<std::uint8_t> (c) };
        engine->handleMidi (d, 3);
    }
    void on (int note, int velocity = 100)  { midi (0x90, note, velocity); }
    void off (int note)                     { midi (0x80, note, 0); }
    void cc (int number, int value)         { midi (0xB0, number, value); }
    void pedal (bool down)                  { cc (64, down ? 127 : 0); }

    // Appends n samples and returns the index where they start.
    std::size_t render (int n)
    {
        const auto at = left.size();
        left.resize (at + static_cast<std::size_t> (n));
        right.resize (at + static_cast<std::size_t> (n));
        engine->render (left.data() + at, right.data() + at, n);
        return at;
    }
    std::size_t seconds (double s) { return render (static_cast<int> (std::lround (s * sampleRate))); }
};

inline double maxStep (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double m = 0.0;
    for (std::size_t i = std::max<std::size_t> (from, 1); i < std::min (to, x.size()); ++i)
        m = std::max (m, std::abs (static_cast<double> (x[i]) - x[i - 1]));
    return m;
}

inline double peak (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double m = 0.0;
    for (std::size_t i = from; i < std::min (to, x.size()); ++i)
        m = std::max (m, std::abs (static_cast<double> (x[i])));
    return m;
}

inline double rms (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i)
        s += static_cast<double> (x[i]) * x[i];
    return std::sqrt (s / static_cast<double> (to - from));
}

// Frequency from interpolated rising zero crossings. Needs one rising crossing per cycle.
inline double frequencyOf (const std::vector<float>& x, std::size_t from, std::size_t to, double rate)
{
    double first = -1.0, last = -1.0;
    int count = 0;
    for (std::size_t i = from + 1; i < std::min (to, x.size()); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = static_cast<double> (i - 1) + x[i - 1] / static_cast<double> (x[i - 1] - x[i]);
            if (first < 0.0) first = t;
            last = t;
            ++count;
        }
    return count < 2 ? 0.0 : (count - 1) * rate / (last - first);
}

inline double noteHz (double note) { return 440.0 * std::pow (2.0, (note - 69.0) / 12.0); }
inline double cents (double measured, double expected) { return 1200.0 * std::log2 (measured / expected); }

// In-place radix-2 FFT. Size must be a power of two.
inline void fft (std::vector<std::complex<double>>& a)
{
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1)
        for (std::size_t k = 0; k < len / 2; ++k)
        {
            const double angle = -2.0 * synth::pi * static_cast<double> (k) / static_cast<double> (len);
            const std::complex<double> w (std::cos (angle), std::sin (angle));
            for (std::size_t i = 0; i < n; i += len)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
}

// The downsampler as one filter at the processing rate, measured from the real code.
inline std::vector<double> equivalentImpulse (int factor, synth::DecimatorType type, int outputs)
{
    std::vector<double> h (static_cast<std::size_t> (outputs * factor + factor), 0.0);
    for (int j = 0; j < factor; ++j)
    {
        synth::Decimator d;
        d.prepare (factor, type);
        for (int m = 0; m < outputs; ++m)
        {
            float in[4] {};
            if (m == 0) in[j] = 1.0f;
            h[static_cast<std::size_t> (m * factor - j + factor - 1)] = d.process (in);
        }
    }
    return h;
}

inline double magnitudeAt (const std::vector<double>& h, double cyclesPerSample)
{
    std::complex<double> sum = 0.0;
    const std::complex<double> w = std::polar (1.0, -2.0 * synth::pi * cyclesPerSample);
    std::complex<double> z = 1.0;
    for (double v : h)
    {
        sum += v * z;
        z *= w;
    }
    return std::abs (sum);
}

struct ResamplerResult { double rippleDb = 0.0, rejectionDb = 0.0; };

// Frequencies are given for a 44.1 kHz output and scale with the rate.
// Rejection covers every band that folds back below the 18 kHz passband edge.
inline ResamplerResult measureResampler (int factor, synth::DecimatorType type)
{
    const auto h = equivalentImpulse (factor, type, type == synth::DecimatorType::linearPhaseFir ? 128 : 4096);
    const double base = 44100.0, os = base * factor;
    double lo = 1.0e9, hi = -1.0e9, worst = 0.0;
    for (double f = 0.0; f <= 18000.0; f += 50.0)
    {
        const double db = toDb (magnitudeAt (h, f / os));
        lo = std::min (lo, db);
        hi = std::max (hi, db);
    }
    for (double f = 26100.0; f <= os / 2.0; f += 25.0)
    {
        const double folded = std::abs (f - base * std::round (f / base));
        if (folded <= 18000.0)
            worst = std::max (worst, magnitudeAt (h, f / os));
    }
    return { std::max (std::abs (lo), std::abs (hi)), -toDb (worst) };
}
} // namespace testutil
