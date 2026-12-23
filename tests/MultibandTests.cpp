// The output multiband compressor, the last stage, with its 5 ms lookahead
// (synth/MultibandLimiter.h). There is no limiter after it.
#include "TestHarness.h"

#include "synth/OutputStage.h"
#include "synth/Patch.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using synth::MultibandLimiter;
using synth::MultibandSettings;
using synth::OutputStage;

namespace
{
constexpr double rate = 48000.0, twoPi = 6.283185307179586;
const std::size_t latency = static_cast<std::size_t> (MultibandLimiter::lookaheadSamples (rate));   // 240

struct Stereo { std::vector<float> left, right; };

Stereo sine (double hz, double db, double seconds, double phase = 0.0)
{
    Stereo s;
    const auto n = static_cast<std::size_t> (seconds * rate);
    const double a = std::pow (10.0, db / 20.0);
    for (std::size_t i = 0; i < n; ++i)
    {
        const float v = static_cast<float> (a * std::sin (twoPi * hz * static_cast<double> (i) / rate + phase));
        s.left.push_back (v);
        s.right.push_back (v);
    }
    return s;
}

Stereo noise (double db, double seconds, unsigned seed = 1)
{
    Stereo s;
    synth::Random r;
    r.seed (seed);
    const auto n = static_cast<std::size_t> (seconds * rate);
    const double a = std::pow (10.0, db / 20.0);
    for (std::size_t i = 0; i < n; ++i)
    {
        s.left.push_back (static_cast<float> (a * r.bipolar()));
        s.right.push_back (static_cast<float> (a * r.bipolar()));
    }
    return s;
}

void add (Stereo& to, const Stereo& from)
{
    for (std::size_t i = 0; i < to.left.size() && i < from.left.size(); ++i)
    {
        to.left[i] += from.left[i];
        to.right[i] += from.right[i];
    }
}

// Bass drum and hi-hat hits, a kick every 0.5 s and a hat every 0.125 s.
Stereo drums (double db, double seconds)
{
    Stereo s;
    synth::Random r;
    r.seed (7);
    const auto n = static_cast<std::size_t> (seconds * rate);
    const double a = std::pow (10.0, db / 20.0);
    double kickPhase = 0.0, hpState = 0.0, lastNoise = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double t = static_cast<double> (i) / rate;
        const double kickT = std::fmod (t, 0.5), hatT = std::fmod (t, 0.125);
        kickPhase += twoPi * (50.0 + 120.0 * std::exp (-kickT * 30.0)) / rate;
        const double kick = std::sin (kickPhase) * std::exp (-kickT * 8.0);
        const double white = r.bipolar();
        hpState = white - lastNoise + 0.5 * hpState;       // rough high-pass
        lastNoise = white;
        const double hat = 0.5 * hpState * std::exp (-hatT * 60.0);
        const float v = static_cast<float> (a * (kick + hat));
        s.left.push_back (v);
        s.right.push_back (v);
    }
    return s;
}

struct Run
{
    double peak = 0.0, biggestStep = 0.0;
    bool finite = true;
    Stereo out;
};

Run play (OutputStage& stage, const Stereo& in)
{
    Run r;
    float lastLeft = 0.0f;
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        float l = in.left[i], rr = in.right[i];
        stage.process (l, rr);
        r.finite = r.finite && std::isfinite (l) && std::isfinite (rr);
        r.peak = std::max (r.peak, static_cast<double> (std::max (std::abs (l), std::abs (rr))));
        r.biggestStep = std::max (r.biggestStep, static_cast<double> (std::abs (l - lastLeft)));
        lastLeft = l;
        r.out.left.push_back (l);
        r.out.right.push_back (rr);
    }
    return r;
}

void setUp (OutputStage& stage, const MultibandSettings& s)
{
    stage.prepare (rate, 0, 0.005);
    stage.multiband.setSettings (s, true);
    stage.reset();
}

// A sine sweep from 20 Hz to 20 kHz at +6 dBFS.
Stereo sweep()
{
    Stereo s;
    double phase = 0.0;
    const auto n = static_cast<std::size_t> (8.0 * rate);
    for (std::size_t i = 0; i < n; ++i)
    {
        const double hz = 20.0 * std::pow (1000.0, static_cast<double> (i) / static_cast<double> (n));
        phase += twoPi * hz / rate;
        const float v = static_cast<float> (2.0 * std::sin (phase));
        s.left.push_back (v);
        s.right.push_back (v);
    }
    return s;
}

Stereo bassLine()
{
    auto bass = sine (45.0, 3.0, 4.0);
    add (bass, sine (90.0, -3.0, 4.0, 0.3));
    add (bass, noise (-18.0, 4.0, 3));
    return bass;
}

double dbfs (double linear) { return 20.0 * std::log10 (std::max (1.0e-12, linear)); }

// Level of one frequency in the last `seconds` of a signal, by correlation.
double levelAt (const std::vector<float>& x, double hz, double seconds)
{
    const auto n = static_cast<std::size_t> (seconds * rate);
    const std::size_t from = x.size() - n;
    double re = 0.0, im = 0.0;
    for (std::size_t i = from; i < x.size(); ++i)
    {
        const double w = twoPi * hz * static_cast<double> (i) / rate;
        re += x[i] * std::cos (w);
        im += x[i] * std::sin (w);
    }
    return 2.0 * std::sqrt (re * re + im * im) / static_cast<double> (n);
}
}

TEST_CASE (mb01_below_the_threshold_the_output_is_the_input_delayed_by_the_lookahead_bit_for_bit)
{
    MultibandSettings s;
    s.warmth = 0.0f;                                    // warmth colours on purpose (mb13)
    OutputStage stage;
    setUp (stage, s);
    CHECK (stage.latencySamples() == 240);              // 5 ms at 48 kHz
    // Below the default threshold (-9 dBFS, knee from -12 dBFS) and below 0 dBFS.
    const auto in = noise (-20.0, 2.0);                 // peaks at -20 dBFS
    const auto r = play (stage, in);
    int different = 0;
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        const float wantLeft = i < latency ? 0.0f : in.left[i - latency];
        const float wantRight = i < latency ? 0.0f : in.right[i - latency];
        different += r.out.left[i] != wantLeft || r.out.right[i] != wantRight ? 1 : 0;
    }
    std::printf ("  %d of %zu samples differ from the input %zu samples later\n", different, in.left.size(), latency);
    CHECK (different == 0);
}

TEST_CASE (mb02_equal_band_gains_are_close_to_a_plain_gain)
{
    // Like any graphic equaliser the 16 peaks overlap: the same cut everywhere is a little
    // deeper than each band's own setting, with some ripple between band centres.
    MultibandSettings s;
    s.bandGainDb.fill (-3.0f);
    double lowest = 0.0, highest = -100.0;
    for (double hz : { 50.0, 80.0, 150.0, 400.0, 1000.0, 1800.0, 3000.0, 5000.0, 9000.0 })
    {
        OutputStage stage;
        setUp (stage, s);
        const auto r = play (stage, sine (hz, -24.0, 0.6));
        const double gain = dbfs (levelAt (r.out.left, hz, 0.3)) + 24.0;
        lowest = std::min (lowest, gain);
        highest = std::max (highest, gain);
    }
    std::printf ("  all bands -3 dB: response %.2f to %.2f dB\n", lowest, highest);
    CHECK (highest < -2.5 && lowest > -6.5);
}

TEST_CASE (mb03_one_band_gain_moves_its_own_frequencies)
{
    for (int band : { 2, 8, 13 })
    {
        MultibandSettings s;
        s.bandGainDb[static_cast<std::size_t> (band)] = 6.0f;
        OutputStage stage;
        setUp (stage, s);
        const double centre = MultibandLimiter::centreHz (band);
        const auto inside = play (stage, sine (centre, -24.0, 1.0));
        setUp (stage, s);
        const double far = MultibandLimiter::centreHz (band > 8 ? 2 : 13);
        const auto outside = play (stage, sine (far, -24.0, 1.0));
        const double gainIn = dbfs (levelAt (inside.out.left, centre, 0.5)) + 24.0;
        const double gainOut = dbfs (levelAt (outside.out.left, far, 0.5)) + 24.0;
        std::printf ("  band %d (+6 dB): %.0f Hz %+.2f dB, %.0f Hz %+.2f dB\n", band + 1, centre, gainIn, far, gainOut);
        CHECK (gainIn > 3.0 && gainIn < 7.0);
        CHECK (std::abs (gainOut) < 0.5);
    }
}

TEST_CASE (mb04_peaks_over_0_dbfs_without_a_limiter)
{
    // The owner's question: with no limiter, how far over 0 dBFS do peaks go? Measured on the
    // three test signals at Dry/Wet 50% (the default) and 100%, and with the multiband off.
    struct Material { const char* name; Stereo signal; };
    std::vector<Material> list;
    list.push_back ({ "sweep +6 dBFS", sweep() });
    list.push_back ({ "drums +6 dBFS", drums (6.0, 4.0) });
    list.push_back ({ "bass +3 dBFS", bassLine() });
    for (const auto& m : list)
    {
        double input = 0.0;
        for (std::size_t i = 0; i < m.signal.left.size(); ++i)
            input = std::max (input, static_cast<double> (std::max (std::abs (m.signal.left[i]), std::abs (m.signal.right[i]))));
        double peak[3] = {};
        const float mixes[3] = { 0.5f, 1.0f, 0.5f };
        for (int k = 0; k < 3; ++k)
        {
            MultibandSettings s;
            s.mix = mixes[k];
            s.on = k < 2;
            OutputStage stage;
            setUp (stage, s);
            const auto r = play (stage, m.signal);
            CHECK (r.finite);
            peak[k] = dbfs (r.peak);
        }
        std::printf ("  %-14s input %+.2f dBFS; output peak %+.2f dBFS at 50%% wet, %+.2f dBFS at 100%% wet, %+.2f dBFS off\n",
                     m.name, dbfs (input), peak[0], peak[1], peak[2]);
        // Regression bounds, not a promise of 0 dBFS: fast bass transients get through
        // (a narrow bass cut needs about 12 ms to settle, longer than the 5 ms lookahead).
        CHECK (peak[1] < peak[0] && peak[0] < peak[2]);
        CHECK (peak[1] < dbfs (input) - 3.5);    // 4 dB with D070's -13.1 dB threshold; -9 dB since D124
    }
}

TEST_CASE (mb05_the_lookahead_catches_a_sudden_peak)
{
    // A 2 kHz tone that jumps from silence to +6 dBFS, 100% wet: the cut is in place by the
    // time the first peak comes out.
    MultibandSettings s;
    s.mix = 1.0f;
    s.warmth = 0.0f;
    auto in = sine (2000.0, -200.0, 0.1);
    const auto loud = sine (2000.0, 6.0, 0.4);
    in.left.insert (in.left.end(), loud.left.begin(), loud.left.end());
    in.right.insert (in.right.end(), loud.right.begin(), loud.right.end());
    OutputStage stage;
    setUp (stage, s);
    const auto r = play (stage, in);
    const auto start = static_cast<std::size_t> (0.1 * rate) + latency;
    double first = 0.0;
    for (std::size_t i = start; i < start + static_cast<std::size_t> (0.002 * rate); ++i)
        first = std::max (first, static_cast<double> (std::abs (r.out.left[i])));
    std::printf ("  first 2 ms of a +6 dBFS burst: peak %+.2f dBFS; whole burst %+.2f dBFS\n", dbfs (first), dbfs (r.peak));
    CHECK (dbfs (first) < 1.0);
    CHECK (dbfs (r.peak) < 1.0);
}

// Auto with its compressor part switched out (threshold 0 dBFS, 1:1): only the peak catch,
// whose timing follows each band's frequency.
static void peakCatchOnly (MultibandSettings& s)
{
    s.thresholdDb = 0.0f;
    s.ratio = 1.0f;
}

TEST_CASE (mb06_low_bands_release_slower_than_high_bands)
{
    double releaseSeconds[2] = {};
    const int bands[2] = { 1, 13 };
    for (int k = 0; k < 2; ++k)
    {
        MultibandSettings s;
        peakCatchOnly (s);
        s.bassOptimize = 0.0f;
        s.mix = 1.0f;
        OutputStage stage;
        setUp (stage, s);
        const double hz = MultibandLimiter::centreHz (bands[k]);
        auto loud = sine (hz, 6.0, 0.5);
        const auto quiet = sine (hz, -30.0, 1.0);
        loud.left.insert (loud.left.end(), quiet.left.begin(), quiet.left.end());
        loud.right.insert (loud.right.end(), quiet.right.begin(), quiet.right.end());
        double most = 0.0;
        std::size_t recovered = 0;
        const std::size_t loudEnd = static_cast<std::size_t> (0.5 * rate);
        for (std::size_t i = 0; i < loud.left.size(); ++i)
        {
            float l = loud.left[i], r = loud.right[i];
            stage.process (l, r);
            const double now = stage.multiband.reductionDb (bands[k]);
            if (i < loudEnd)
                most = std::max (most, now);
            else if (recovered == 0 && now < 0.1 * most)
                recovered = i - loudEnd;
        }
        releaseSeconds[k] = static_cast<double> (recovered) / rate;
        std::printf ("  band %d (%.0f Hz): up to %.1f dB, back to 10%% after %.1f ms\n", bands[k] + 1, hz, most,
                     releaseSeconds[k] * 1000.0);
        CHECK (most > 3.0);
        CHECK (recovered > 0);
    }
    CHECK (releaseSeconds[0] > 5.0 * releaseSeconds[1]);
}

TEST_CASE (mb07_low_notes_are_not_distorted_by_the_limiting)
{
    // 50 Hz at +6 dBFS in Auto: after settling, the third harmonic must stay well down.
    // Warmth adds harmonics on purpose, so it is off here.
    for (float mix : { 1.0f, 0.5f })
    {
        MultibandSettings s;
        s.warmth = 0.0f;
        s.mix = mix;
        OutputStage stage;
        setUp (stage, s);
        const auto r = play (stage, sine (50.0, 6.0, 3.0));
        const double fundamental = levelAt (r.out.left, 50.0, 1.0), third = levelAt (r.out.left, 150.0, 1.0);
        std::printf ("  Auto, %3.0f%% wet: third harmonic %.1f dB, output %.2f dBFS\n", mix * 100.0f,
                     dbfs (third / fundamental), dbfs (fundamental));
        CHECK (dbfs (third / fundamental) < -30.0);
    }
}

TEST_CASE (mb16_manual_defaults_on_bass_no_clicks_or_strong_distortion)
{
    // The owner's question: does the 0.1 ms attack (Manual, the defaults: ratio 30:1,
    // release 600 ms, 70% wet) click or distort bass? Threshold -12 dBFS so it works hard.
    MultibandSettings s;
    s.automatic = false;
    s.thresholdDb = -12.0f;
    s.warmth = 0.0f;
    CHECK (s.attackMs == 0.1f && s.releaseMs == 600.0f && s.ratio == 30.0f && s.mix == 0.70f);
    for (double hz : { 40.0, 60.0, 100.0 })
    {
        // A 0 dBFS note that starts at a zero crossing (so the input has no click of its own).
        const auto in = sine (hz, 0.0, 2.0);
        OutputStage stage;
        setUp (stage, s);
        const auto r = play (stage, in);
        double inStep = 0.0;
        for (std::size_t i = 1; i < in.left.size(); ++i)
            inStep = std::max (inStep, static_cast<double> (std::abs (in.left[i] - in.left[i - 1])));
        double outStep = 0.0;
        for (std::size_t i = 1; i < r.out.left.size(); ++i)
            outStep = std::max (outStep, static_cast<double> (std::abs (r.out.left[i] - r.out.left[i - 1])));
        const double fundamental = levelAt (r.out.left, hz, 1.0);
        const double second = dbfs (levelAt (r.out.left, 2.0 * hz, 1.0) / fundamental);
        const double third = dbfs (levelAt (r.out.left, 3.0 * hz, 1.0) / fundamental);
        std::printf ("  %3.0f Hz: reduction %.1f dB, 2nd %.1f dB, 3rd %.1f dB; largest step %.4f (a steady sine: %.4f)\n",
                     hz, stage.multiband.reductionDb (hz < 50.0 ? 1 : (hz < 80.0 ? 2 : 3)), second, third, outStep,
                     twoPi * hz / rate);
        CHECK (third < -30.0 && second < -30.0);
        CHECK (outStep <= inStep * 1.05);               // no step bigger than the sine's own: no click
    }
}

TEST_CASE (mb08_manual_mode_follows_threshold_and_ratio)
{
    MultibandSettings s;
    s.automatic = false;
    s.thresholdDb = -18.0f;
    s.ratio = 4.0f;
    s.kneeDb = 0.0f;
    s.attackMs = 1.0f;
    s.releaseMs = 50.0f;
    OutputStage stage;
    setUp (stage, s);
    const int band = 9;
    const double hz = MultibandLimiter::centreHz (band);
    const auto r = play (stage, sine (hz, -6.0, 1.0));
    const double reduction = stage.multiband.reductionDb (band);
    // Over by 12 dB at ratio 4: 9 dB down, a little less because the band holds slightly
    // less than the whole sine.
    std::printf ("  band %d at -6 dBFS: %.2f dB reduction\n", band + 1, reduction);
    CHECK (reduction > 7.0 && reduction < 9.5);
    CHECK (r.finite);
}

TEST_CASE (mb09_dry_and_off_are_bit_for_bit_and_turning_off_is_smooth)
{
    const auto in = drums (6.0, 1.0);
    MultibandSettings s;
    s.mix = 0.0f;
    s.warmth = 0.0f;
    OutputStage stage;
    setUp (stage, s);
    // With the multiband dry, nothing is cut: compare with it off.
    const auto dry = play (stage, in);
    s.mix = 1.0f;
    s.on = false;
    setUp (stage, s);
    const auto off = play (stage, in);
    int different = 0;
    for (std::size_t i = 0; i < in.left.size(); ++i)
        different += dry.out.left[i] != off.out.left[i] ? 1 : 0;
    CHECK (different == 0);

    // Switching off in the middle of heavy reduction ramps over 5 ms instead of jumping.
    s.on = true;
    setUp (stage, s);
    const auto steady = sine (100.0, 6.0, 1.0);
    double biggest = 0.0;
    float last = 0.0f;
    for (std::size_t i = 0; i < steady.left.size(); ++i)
    {
        if (i == steady.left.size() / 2)
        {
            MultibandSettings offNow;
            offNow.on = false;
            stage.multiband.setSettings (offNow, false);
        }
        float l = steady.left[i], r = steady.right[i];
        stage.process (l, r);
        if (i > 10)
            biggest = std::max (biggest, static_cast<double> (std::abs (l - last)));
        last = l;
    }
    // A 100 Hz sine at 0 dBFS moves at most 2 pi 100 / 48000 = 0.013 each sample.
    std::printf ("  largest step %.4f\n", biggest);
    CHECK (biggest < 0.03);
}

TEST_CASE (mb10_bass_optimize_reduces_low_band_reduction)
{
    double low[2] = {};
    for (int k = 0; k < 2; ++k)
    {
        MultibandSettings s;
        s.bassOptimize = k == 0 ? 0.0f : 1.0f;
        OutputStage stage;
        setUp (stage, s);
        play (stage, sine (40.0, 6.0, 1.0));
        low[k] = stage.multiband.reductionDb (1);
    }
    std::printf ("  40 Hz band reduction: %.2f dB at 0%%, %.2f dB at 100%%\n", low[0], low[1]);
    CHECK (low[1] < low[0]);
}

TEST_CASE (mb11_bad_input_and_every_rate)
{
    for (double r : { 44100.0, 48000.0, 96000.0, 192000.0, 8000.0 })
    {
        OutputStage stage;
        stage.prepare (r, 0, 0.005);
        stage.multiband.setSettings (MultibandSettings(), true);
        bool finite = true;
        for (int i = 0; i < 20000; ++i)
        {
            float l = i == 100 ? std::numeric_limits<float>::quiet_NaN() : static_cast<float> (3.0 * std::sin (i * 0.05));
            float rr = i == 200 ? std::numeric_limits<float>::infinity() : l;
            stage.process (l, rr);
            finite = finite && std::isfinite (l) && std::isfinite (rr);
        }
        CHECK (finite);
    }
}

TEST_CASE (mb12_cost)
{
    OutputStage stage;
    setUp (stage, MultibandSettings());
    const auto in = drums (6.0, 10.0);
    const auto start = std::chrono::steady_clock::now();
    float sink = 0.0f;
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        float l = in.left[i], r = in.right[i];
        stage.process (l, r);
        sink += l;
    }
    const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
    std::printf ("  10 s of stereo at 48 kHz in %.1f ms: %.2f%% of one core (%g)\n", seconds * 1000.0, seconds * 10.0, static_cast<double> (sink));
    CHECK (seconds < 10.0);
}

TEST_CASE (mb13_warmth_adds_soft_low_harmonics_that_grow_with_level)
{
    const auto second = [] (double hz, double db, float warmth)
    {
        MultibandSettings s;
        peakCatchOnly (s);
        s.warmth = warmth;
        OutputStage stage;
        setUp (stage, s);
        const auto r = play (stage, sine (hz, db, 1.0));
        return dbfs (levelAt (r.out.left, 2.0 * hz, 0.5) / levelAt (r.out.left, hz, 0.5));
    };
    const double loud = second (200.0, -3.0, 0.35), quiet = second (200.0, -24.0, 0.35);
    const double full = second (200.0, -3.0, 1.0), off = second (200.0, -3.0, 0.0);
    const double treble = second (6000.0, -3.0, 0.35);
    std::printf ("  2nd harmonic of 200 Hz: %.1f dB at -3 dBFS, %.1f dB at -24 dBFS, %.1f dB at 100%%, %.1f dB off; "
                 "of 6 kHz: %.1f dB\n", loud, quiet, full, off, treble);
    CHECK (loud > -40.0 && loud < -25.0);
    CHECK (quiet < loud - 15.0);
    CHECK (full > loud + 6.0);
    CHECK (off < -100.0);
    CHECK (treble < loud - 10.0);
}

TEST_CASE (mb14_warmth_adds_no_dc_and_silence_stays_silent)
{
    MultibandSettings s;
    peakCatchOnly (s);
    s.warmth = 1.0f;
    OutputStage stage;
    setUp (stage, s);
    auto in = sine (100.0, -2.0, 2.0);
    const auto quiet = sine (100.0, -200.0, 0.2);
    in.left.insert (in.left.end(), quiet.left.size(), 0.0f);
    in.right.insert (in.right.end(), quiet.right.size(), 0.0f);
    const auto r = play (stage, in);
    double mean = 0.0;
    const auto loudEnd = static_cast<std::size_t> (2.0 * rate);
    for (std::size_t i = loudEnd / 2; i < loudEnd; ++i)
        mean += r.out.left[i];
    mean /= static_cast<double> (loudEnd / 2);
    bool silent = true;
    for (std::size_t i = loudEnd + static_cast<std::size_t> (0.02 * rate); i < r.out.left.size(); ++i)
        silent = silent && r.out.left[i] == 0.0f && r.out.right[i] == 0.0f;
    std::size_t lastSound = loudEnd;
    for (std::size_t i = loudEnd; i < r.out.left.size(); ++i)
        if (r.out.left[i] != 0.0f || r.out.right[i] != 0.0f)
            lastSound = i;
    std::printf ("  last non-zero sample %.2f ms after the input stops\n", static_cast<double> (lastSound - loudEnd) * 1000.0 / rate);
    double tailStep = 0.0;                              // the tail fades, it is not cut
    for (std::size_t i = loudEnd + latency + 1; i < r.out.left.size(); ++i)    // after the delayed tone
        tailStep = std::max (tailStep, static_cast<double> (std::abs (r.out.left[i] - r.out.left[i - 1])));
    std::printf ("  DC in the last second: %.2g; exact silence 20 ms after the input stops: %s; "
                 "largest step after it stops: %.2g\n", mean, silent ? "yes" : "no", tailStep);
    CHECK (std::abs (mean) < 1.0e-3);
    CHECK (silent);
    CHECK (tailStep < 1.0e-3);
}

TEST_CASE (mb15_output_level_stays_a_plain_gain_after_the_warmth)
{
    MultibandSettings s;
    peakCatchOnly (s);
    s.warmth = 1.0f;
    const auto in = sine (100.0, -6.0, 1.5);
    OutputStage reference, moved;
    setUp (reference, s);
    setUp (moved, s);
    const auto ramp = static_cast<std::size_t> (std::lround (0.005 * rate));
    const auto down = static_cast<std::size_t> (0.3 * rate), up = static_cast<std::size_t> (0.6 * rate);
    const auto off = static_cast<std::size_t> (1.0 * rate);
    int differ = 0;
    bool zero = true, ramped = false;
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        if (i == down) moved.setLevel (-6.0, false);
        if (i == up)   moved.setLevel (0.0, false);
        if (i == off)  moved.setLevel (OutputStage::offDb, false);
        float l = in.left[i], r = in.right[i], ml = l, mr = r;
        reference.process (l, r);
        moved.process (ml, mr);
        if (i >= up + ramp + latency && i < off)
            differ += ml != l || mr != r ? 1 : 0;           // back at 0 dB: as if never moved
        if (i >= off + ramp + latency)
            zero = zero && ml == 0.0f && mr == 0.0f;        // off: exact zero after the ramp and lookahead
        if (i > off + latency && i < off + latency + ramp / 2)
            ramped = ramped || ml != 0.0f;
    }
    std::printf ("  warmth 100%%: back at 0 dB %d samples differ; exact zero after the off ramp: %s\n",
                 differ, zero ? "yes" : "no");
    CHECK (differ == 0);
    CHECK (zero);
    CHECK (ramped);
}

TEST_CASE (mb17_auto_uses_the_owners_settings_by_default)
{
    // The owner's settings (D070, changed by D124 on 9 December 2026) are the default, and
    // Auto uses all of them.
    MultibandSettings s;
    CHECK (s.on && s.automatic);
    CHECK (s.thresholdDb == -9.0f && s.ratio == 30.0f && s.kneeDb == 5.9f);
    CHECK (s.attackMs == 0.1f && s.releaseMs == 600.0f && s.mix == 0.70f);
    CHECK (s.bassOptimize == 0.0f && s.warmth == 0.165f);
    // A steady 1 kHz tone at -3 dBFS is under 0 dBFS, so only the compressor part can act:
    // 6 dB over the -9 dB threshold, partly inside the 5.9 dB knee, at 30:1 gives about
    // 3 to 4 dB of reduction on its band (about 10 dB with D070's -13.1 dB).
    s.warmth = 0.0f;
    s.mix = 1.0f;
    OutputStage stage;
    setUp (stage, s);
    const auto r = play (stage, sine (1000.0, -3.0, 1.0));
    double most = 0.0;
    for (int b = 0; b < MultibandLimiter::numBands; ++b)
        most = std::max (most, stage.multiband.reductionDb (b));
    // Threshold, then ratio and release, all change what Auto does.
    const auto withSetting = [] (float threshold, float release)
    {
        MultibandSettings t;
        t.warmth = 0.0f;
        t.mix = 1.0f;
        t.thresholdDb = threshold;
        t.releaseMs = release;
        OutputStage o;
        setUp (o, t);
        auto in = sine (1000.0, -3.0, 0.5);
        const auto quiet = sine (1000.0, -40.0, 0.3);
        in.left.insert (in.left.end(), quiet.left.begin(), quiet.left.end());
        in.right.insert (in.right.end(), quiet.right.begin(), quiet.right.end());
        double atEnd = 0.0;
        for (std::size_t i = 0; i < in.left.size(); ++i)
        {
            float l = in.left[i], rr = in.right[i];
            o.process (l, rr);
            atEnd = 0.0;
            for (int b = 0; b < MultibandLimiter::numBands; ++b)
                atEnd = std::max (atEnd, o.multiband.reductionDb (b));
        }
        return atEnd;                                  // 0.3 s after the tone fell
    };
    const double slow = withSetting (-13.1f, 500.0f), fast = withSetting (-13.1f, 20.0f), high = withSetting (-1.0f, 500.0f);
    std::printf ("  -3 dBFS 1 kHz: %.1f dB reduction (output %.2f dBFS); 0.3 s after: %.2f dB at 500 ms release, "
                 "%.2f dB at 20 ms; threshold -1 dB: %.2f dB\n", most, dbfs (r.peak), slow, fast, high);
    CHECK (most > 2.5 && most < 6.0);
    CHECK (slow > 1.0);
    CHECK (fast < 0.1);
    CHECK (high < 0.1);
}

int main() { return testing_::runAll(); }
