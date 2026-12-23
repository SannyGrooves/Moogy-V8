// Phase 1: F01 oscillators and F02 mixer.
#include "TestHarness.h"
#include "Spectrum.h"

#include <array>

using namespace testutil;
using synth::Oscillator;
using synth::Waveform;

namespace
{
    std::vector<double> runOscillator (Waveform w, double dt, double shape, double width, int n, double startPhase = 0.0)
    {
        Oscillator o;
        o.reset (startPhase);
        o.setWaveform (w, 0);
        std::vector<double> y;
        for (int i = 0; i < n; ++i)
            y.push_back (o.process (dt, shape, width, nullptr, nullptr));
        return y;
    }
}

// The approved pitch test: every note, wave and octave from 20 Hz to 5 kHz, 6 rates.
TEST_CASE (pitch_within_1_cent)
{
    double worst = 0.0;
    int measured = 0;
    for (double rate : hostRates)
        for (auto wave : { Waveform::triangle, Waveform::saw, Waveform::pulse })
            for (int octave = -2; octave <= 2; ++octave)
            {
                auto patch = cleanPatch (wave);
                patch.layer[0].osc[0].octave = octave;
                Rig rig (patch, rate);
                for (int note = 21; note <= 108; ++note)
                {
                    const double expected = noteHz (note + 12.0 * octave);
                    if (expected < 20.0 || expected > 5000.0)
                        continue;
                    rig.engine->reset();
                    rig.left.clear();
                    rig.right.clear();
                    rig.on (note, 127);
                    rig.seconds (0.02);
                    const auto from = rig.left.size();
                    rig.seconds (std::max (0.25, 12.0 / expected));
                    const double error = std::abs (cents (frequencyOf (rig.left, from, rig.left.size(), rate), expected));
                    worst = std::max (worst, std::isfinite (error) ? error : 1.0e9);
                    ++measured;
                }
            }
    std::printf ("  %d notes measured, worst error %.4f cents\n", measured, worst);
    CHECK (measured > 5000);
    CHECK (worst <= 1.0);
}

TEST_CASE (oscillator_frequency_knob_and_clamp)
{
    auto patch = cleanPatch (Waveform::saw);
    patch.layer[0].osc[0].semitones = 7.0f;
    Rig rig (patch);
    rig.on (57);
    rig.seconds (0.02);
    const auto from = rig.left.size();
    rig.seconds (1.0);
    CHECK (std::abs (cents (frequencyOf (rig.left, from, rig.left.size(), 48000.0), noteHz (64))) <= 1.0);

    for (double v : runOscillator (Waveform::pulse, 5.0, 1.0, 0.05, 1000))
        CHECK (std::isfinite (v) && std::abs (v) < 3.0);
}

TEST_CASE (oscillator_peaks_and_dc)
{
    for (auto wave : { Waveform::triangle, Waveform::saw, Waveform::pulse })
    {
        const auto y = runOscillator (wave, 0.001, 0.0, 0.5, 100000);
        double top = 0.0, mean = 0.0;
        for (double v : y)
        {
            top = std::max (top, std::abs (v));
            mean += v / static_cast<double> (y.size());
        }
        CHECK (top > 0.99 && top < 1.01);
        CHECK (std::abs (mean) < 0.01);
    }
}

TEST_CASE (pulse_width_sets_the_duty_cycle)
{
    for (double width : { 0.05, 0.25, 0.5, 0.95 })
    {
        const auto y = runOscillator (Waveform::pulse, 0.001, 0.0, width, 100000);
        double high = 0.0;
        for (std::size_t i = 1; i < y.size(); ++i)
            high += y[i] > 0.0 ? 1.0 : 0.0;
        CHECK (std::abs (high / static_cast<double> (y.size()) - width) < 0.003);
    }
}

TEST_CASE (shape_moves_the_peak_and_keeps_two_falling_samples)
{
    const double dt = 0.01;
    for (double shape : { 0.0, 0.5, 1.0 })
    {
        const auto y = runOscillator (Waveform::triangle, dt, shape, 0.5, 10001);
        int rising = 0, total = 0;
        for (std::size_t i = 2001; i < y.size(); ++i, ++total)
            rising += y[i] > y[i - 1] ? 1 : 0;
        const double expected = std::min (0.5 + 0.5 * shape, 1.0 - 2.0 * dt);
        // Corner rounding moves up to one sample at each corner, so allow 2 samples in 100.
        CHECK (std::abs (rising / static_cast<double> (total) - expected) < 2.0 * dt + 0.005);
        // A fall of 2 units takes at least 2 samples, so no sample falls by more than 1.
        double steepest = 0.0;
        for (std::size_t i = 2001; i < y.size(); ++i)
            steepest = std::max (steepest, y[i - 1] - y[i]);
        CHECK (steepest <= 1.0);
    }
}

TEST_CASE (hard_sync_repeats_at_the_master_period)
{
    Oscillator master, follower;
    master.reset (0.0);
    follower.reset (0.3);
    master.setWaveform (Waveform::saw, 0);
    follower.setWaveform (Waveform::saw, 0);
    const int period = 200;                 // exact binary-friendly master period
    const double dt = 1.0 / period;
    std::vector<double> y;
    for (int i = 0; i < 20 * period; ++i)
    {
        synth::SyncPoint wrap;
        master.process (dt, 0.0, 0.5, nullptr, &wrap);
        y.push_back (follower.process (dt * 2.7, 0.0, 0.5, &wrap, nullptr));
    }
    for (int i = 5 * period; i < 18 * period; ++i)
        CHECK (std::abs (y[static_cast<std::size_t> (i)] - y[static_cast<std::size_t> (i + period)]) < 1.0e-6);
}

TEST_CASE (sync_is_a_switch_per_follower_oscillator)
{
    const auto renderSynced = [] (bool sync)
    {
        auto patch = cleanPatch (Waveform::saw);
        patch.layer[0].osc[0].level = 0.0f;
        patch.layer[0].osc[1].wave = Waveform::saw;
        patch.layer[0].osc[1].level = 0.7f;
        patch.layer[0].osc[1].semitones = 5.0f;
        patch.layer[0].osc[1].sync = sync;
        Rig rig (patch);
        rig.on (45);
        rig.seconds (1.0);
        return frequencyOf (rig.left, 4800, rig.left.size(), 48000.0);
    };
    CHECK (std::abs (cents (renderSynced (false), noteHz (50))) < 2.0);
    // With sync, the period is the master's, with more than one rising crossing per period.
    CHECK (std::abs (cents (renderSynced (true), noteHz (50))) > 50.0);
}

TEST_CASE (noise_is_seeded_and_bounded)
{
    synth::NoiseSource a, b;
    a.reset (11);
    b.reset (11);
    double sum = 0.0, squares = 0.0;
    for (int i = 0; i < 200000; ++i)
    {
        const double v = a.process();
        CHECK (v == b.process());
        CHECK (std::abs (v) <= 1.0);
        sum += v;
        squares += v * v;
    }
    CHECK (std::abs (sum / 200000) < 0.01);
    CHECK (std::abs (squares / 200000 - 1.0 / 3.0) < 0.01);
}

TEST_CASE (drive_zero_is_exact_and_level_stays_within_3db)
{
    synth::MixerDrive d;
    synth::Random r;
    r.seed (5);
    for (int i = 0; i < 10000; ++i)
    {
        const double x = r.bipolar() * 4.0;
        CHECK (d.process (x, 0.0) == x);
    }
    double lowest = 100.0, highest = -100.0;
    for (int step = 0; step <= 100; ++step)
    {
        double in = 0.0, out = 0.0;
        for (int i = 0; i < 4096; ++i)
        {
            const double x = 0.5 * std::sin (2.0 * synth::pi * i / 4096.0);
            const double y = d.process (x, step / 100.0);
            in += x * x;
            out += y * y;
        }
        const double change = 10.0 * std::log10 (out / in);
        lowest = std::min (lowest, change);
        highest = std::max (highest, change);
        CHECK (std::abs (d.process (0.5, step / 100.0) - 0.5) < 1.0e-12);
    }
    std::printf ("  drive level change: %.2f to %.2f dB RMS\n", lowest, highest);
    CHECK (lowest >= -3.0 && highest <= 3.0);
}

TEST_CASE (mixer_levels_add_linearly_at_zero_drive)
{
    const auto renderLevels = [] (float a, float b)
    {
        auto patch = cleanPatch (Waveform::saw);
        patch.layer[0].osc[0].level = a;
        patch.layer[0].osc[1].level = b;
        patch.layer[0].osc[1].octave = 1;
        Rig rig (patch);
        rig.on (60);
        rig.seconds (0.2);
        return rig.left;
    };
    const auto both = renderLevels (0.4f, 0.3f), first = renderLevels (0.4f, 0.0f), second = renderLevels (0.0f, 0.3f);
    double worst = 0.0;
    for (std::size_t i = 0; i < both.size(); ++i)
        worst = std::max (worst, std::abs (static_cast<double> (both[i]) - first[i] - second[i]));
    CHECK (worst < 1.0e-6);
    // Documented level: one source at 100% gives a 0.25 peak per voice (-12 dB).
    const auto full = renderLevels (1.0f, 0.0f);
    // RMS is used because band-limited saw edges overshoot the nominal peak.
    CHECK (std::abs (rms (full, 4800, full.size()) / (0.25 / std::sqrt (3.0)) - 1.0) < 0.03);
}

TEST_CASE (waveform_change_crossfades)
{
    auto patch = cleanPatch (Waveform::triangle);
    Rig rig (patch);
    rig.on (45, 127);
    rig.seconds (0.3);
    const double steadyTriangle = maxStep (rig.left, 4800, rig.left.size());
    patch.layer[0].osc[0].wave = Waveform::saw;
    const auto at = rig.left.size();
    rig.set (patch);
    rig.seconds (0.3);
    const double steadySaw = maxStep (rig.left, at + 4800, rig.left.size());
    CHECK (maxStep (rig.left, at, at + 480) <= 1.5 * (steadySaw + steadyTriangle));
}

// NOT the T05 judgement: D107 is not set. This only fails if anti-aliasing stops working.
// Without it, a saw at note 108 reads about -16 dB.
TEST_CASE (anti_aliasing_is_active)
{
    for (auto wave : { Waveform::saw, Waveform::pulse })
    {
        Rig rig (cleanPatch (wave), 44100.0);
        rig.on (108, 127);
        rig.seconds (0.25);
        const auto from = rig.render (static_cast<int> (fftSize));
        const std::vector<double> y (rig.left.begin() + static_cast<std::ptrdiff_t> (from), rig.left.end());
        CHECK (analyse (y, noteHz (108), 44100.0).belowFundamentalDb < -45.0);
    }
}

// D034. Limit chosen before the first run: within 0.25 dB of the 48 kHz, 2x level.
TEST_CASE (noise_level_below_20khz_is_the_same_at_every_rate_and_factor)
{
    const auto level = [] (double rate, int factor)
    {
        auto p = cleanPatch();
        p.layer[0].osc[0].level = 0.0f;
        p.layer[0].noiseLevel = 1.0f;
        Rig rig (p, rate, factor);
        rig.on (60);
        rig.seconds (0.5);
        double total = 0.0;
        constexpr int blocks = 16;
        for (int k = 0; k < blocks; ++k)
        {
            const auto at = rig.render (static_cast<int> (fftSize));
            std::vector<std::complex<double>> a (fftSize);
            for (std::size_t n = 0; n < fftSize; ++n)
                a[n] = rig.left[at + n];
            fft (a);
            for (std::size_t b = 1; b < fftSize / 2 && static_cast<double> (b) * rate / fftSize < 20000.0; ++b)
                total += 2.0 * std::norm (a[b]);
        }
        return 10.0 * std::log10 (total / (blocks * static_cast<double> (fftSize) * fftSize));
    };
    const double reference = level (48000.0, 2);
    double worst = 0.0;
    for (double rate : hostRates)
        for (int factor : { 2, 4 })
        {
            const double db = level (rate, factor);
            std::printf ("  noise %.1f kHz %dx: %.2f dBFS RMS below 20 kHz\n", rate / 1000.0, factor, db);
            worst = std::max (worst, std::abs (db - reference));
        }
    std::printf ("  largest difference from 48 kHz 2x: %.3f dB (limit 0.25)\n", worst);
    CHECK (worst <= 0.25);
}

int main() { return testing_::runAll(); }
