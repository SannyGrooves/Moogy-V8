// The tube stage (docs/TUBE_AND_FINAL_PLAN.md, TU01 to TU11 and TU14). The limits were
// written before the code. HOW TO CHANGE a voicing: edit synth/Tube.h, then run this.
#include "Spectrum.h"
#include "TestHarness.h"
#include "synth/Effects.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr double fs = 96000.0;
    constexpr int window = 48000;               // whole cycles of 110, 220, 330 and 6000 Hz
    constexpr int settle = 48000;
    constexpr int ramp = 480;
    const double referenceRms = 0.25 * std::sqrt (0.5);

    using Signal = std::function<double (long)>;
    Signal sine (double hz, double amp = 0.25)
    {
        return [=] (long i) { return amp * std::sin (2.0 * pi * hz * static_cast<double> (i % 960000) / fs); };
    }

    // A band-limited saw, one period of 110 or 220 Hz repeated, peak 0.25.
    std::vector<double> sawTable (double hz)
    {
        std::vector<double> t (static_cast<std::size_t> (window), 0.0);
        const int top = static_cast<int> (20000.0 / hz);
        for (int h = 1; h <= top; ++h)
            for (int i = 0; i < window; ++i)
                t[static_cast<std::size_t> (i)] += std::sin (2.0 * pi * h * hz * i / fs) / h;
        double most = 0.0;
        for (double v : t) most = std::max (most, std::abs (v));
        for (double& v : t) v *= 0.25 / most;
        return t;
    }
    Signal saw (double hz)
    {
        static const std::vector<double> low = sawTable (110.0), high = sawTable (220.0);
        const std::vector<double>* t = hz < 150.0 ? &low : &high;
        return [t] (long i) { return (*t)[static_cast<std::size_t> (i % window)]; };
    }

    // `window` samples after `skip`, from a stage that was set before the first sample.
    std::vector<double> through (int type, double saturation, double warmth, double colour, const Signal& in,
                                 int skip = settle, int n = window)
    {
        TubeStage stage;
        stage.prepare (fs);
        stage.apply (type, saturation, warmth, colour, true, ramp);
        std::vector<double> out;
        out.reserve (static_cast<std::size_t> (n));
        for (long i = 0; i < skip + n; ++i)
        {
            double l = in (i), r = l;
            if (stage.isActive()) stage.process (l, r);
            if (i >= skip) out.push_back (l);
        }
        return out;
    }

    double mean (const std::vector<double>& x)
    {
        double s = 0.0;
        for (double v : x) s += v;
        return s / static_cast<double> (x.size());
    }
    double acRms (const std::vector<double>& x, std::size_t from, std::size_t n)
    {
        double m = 0.0, q = 0.0;
        for (std::size_t i = from; i < from + n; ++i) { m += x[i]; q += x[i] * x[i]; }
        m /= static_cast<double> (n);
        return std::sqrt (std::max (0.0, q / static_cast<double> (n) - m * m));
    }
    double acRms (const std::vector<double>& x) { return acRms (x, 0, x.size()); }

    // Amplitude of a frequency that has a whole number of cycles in x.
    double bin (const std::vector<double>& x, double hz)
    {
        // A rotating phasor: no cosine per sample.
        const double step = 2.0 * pi * hz / fs, c = std::cos (step), s = std::sin (step);
        double pr = 1.0, pi_ = 0.0, re = 0.0, im = 0.0;
        for (double v : x)
        {
            re += v * pr;
            im += v * pi_;
            const double next = pr * c - pi_ * s;
            pi_ = pr * s + pi_ * c;
            pr = next;
        }
        return 2.0 * std::sqrt (re * re + im * im) / static_cast<double> (x.size());
    }

    struct Harmonics { double thdDb, second, third; };
    Harmonics harmonics (int type, double saturation, double warmth = 0.0, double colour = 0.0)
    {
        const auto y = through (type, saturation, warmth, colour, sine (220.0));
        const double first = bin (y, 220.0);
        double sum = 0.0, h2 = 0.0, h3 = 0.0;
        for (int h = 2; h <= 20; ++h)
        {
            const double a = bin (y, 220.0 * h);
            sum += a * a;
            if (h == 2) h2 = a;
            if (h == 3) h3 = a;
        }
        return { toDb (std::sqrt (sum) / first), toDb (h2 / first), toDb (h3 / first) };
    }

    // Energy above 4 kHz relative to energy below 500 Hz, for a 110 Hz saw, in dB.
    double highToLow (int type, double saturation, double warmth, double colour)
    {
        const auto y = through (type, saturation, warmth, colour, saw (110.0));
        double low = 0.0, high = 0.0;
        for (int h = 1; h * 110.0 < 20000.0; ++h)
        {
            const double hz = h * 110.0;
            if (hz >= 500.0 && hz <= 4000.0)
                continue;
            const double a = bin (y, hz);
            (hz < 500.0 ? low : high) += a * a;
        }
        return 10.0 * std::log10 (high / low);
    }

    const char* const names[numTubeVoicings] = { "Clean", "Subtle", "Warm", "ECC83", "Russian", "NOS", "ECC81", "ECC82",
                                                 "ECC88", "EF86", "EL34", "EL84", "6L6", "6V6", "KT88", "300B", "2A3",
                                                 "PushPull", "Starved", "Triple" };
}

// ---------------------------------------------------------------- TU01

TEST_CASE (tu01_off_leaves_the_audio_bit_for_bit)
{
    // The stage, alone and inside the chain.
    EffectSettings s;
    s.tubeType = 0;
    s.tubeSaturation = 2.0f; s.tubeWarmth = 1.0f; s.tubeColour = -1.0f;
    VoiceRateEffects chain;
    chain.prepare (fs);
    chain.apply (s, true);
    CHECK (! chain.isActive());

    // In the engine: the other three controls change nothing while the tube is off.
    const auto run = [] (bool extremes)
    {
        auto p = cleanPatch (Waveform::saw);
        p.layer[0].ladder.on = true;
        p.layer[0].ladder.cutoffHz = 2000.0f;
        if (extremes)
        {
            p.layer[0].fx.tubeSaturation = 2.0f;
            p.layer[0].fx.tubeWarmth = 1.0f;
            p.layer[0].fx.tubeColour = 1.0f;
        }
        Rig rig (p);
        rig.on (45);
        rig.seconds (0.2);
        rig.off (45);
        rig.seconds (0.3);
        return rig.left;
    };
    CHECK (run (false) == run (true));

    // Switched on and off again, the audio returns to the untouched signal exactly.
    chain.apply (EffectSettings {}, true);
    auto on = EffectSettings {};
    on.tubeType = 4;
    chain.apply (on, false);
    for (int i = 0; i < 4800; ++i)
    {
        float l = 0.2f, r = -0.1f;
        chain.process (l, r);
    }
    chain.apply (EffectSettings {}, false);
    int after = 0;
    while (chain.isActive() && after < 96000)
    {
        float l = 0.2f, r = -0.1f;
        chain.process (l, r);
        ++after;
    }
    std::printf ("  after switching off, the stage is out of the path after %d samples (%.1f ms)\n", after, after / 96.0);
    CHECK (! chain.isActive());
    CHECK (after <= ramp + 1);
}

// ---------------------------------------------------------------- TU02

TEST_CASE (tu02_all_20_voicings_differ)
{
    const Signal signals[3] = { sine (220.0, 0.25), sine (220.0, 0.5),
                                [] (long i) { return 0.125 * std::sin (2.0 * pi * 220.0 * static_cast<double> (i % 960000) / fs)
                                                     + 0.125 * std::sin (2.0 * pi * 330.0 * static_cast<double> (i % 960000) / fs); } };
    std::vector<std::vector<double>> out[3];
    for (int s = 0; s < 3; ++s)
        for (int v = 1; v <= numTubeVoicings; ++v)
            out[s].push_back (through (v, 1.0, 0.0, 0.0, signals[s]));
    double closest = 100.0;
    int pairs = 0, tooClose = 0, closestA = 0, closestB = 0;
    for (int a = 0; a < numTubeVoicings; ++a)
        for (int b = a + 1; b < numTubeVoicings; ++b, ++pairs)
        {
            double most = -400.0;
            for (int s = 0; s < 3; ++s)
            {
                const auto& x = out[s][static_cast<std::size_t> (a)];
                const auto& y = out[s][static_cast<std::size_t> (b)];
                double xy = 0.0, yy = 0.0, xx = 0.0;
                for (std::size_t i = 0; i < x.size(); ++i) { xy += x[i] * y[i]; yy += y[i] * y[i]; xx += x[i] * x[i]; }
                const double g = xy / yy;
                double rest = 0.0;
                for (std::size_t i = 0; i < x.size(); ++i) rest += (x[i] - g * y[i]) * (x[i] - g * y[i]);
                most = std::max (most, 10.0 * std::log10 (rest / xx + 1.0e-30));
            }
            if (most < closest) { closest = most; closestA = a; closestB = b; }
            if (most < -34.0)
            {
                ++tooClose;
                std::printf ("  too alike: %s and %s, %.1f dB\n", names[a], names[b], most);
            }
        }
    std::printf ("  %d pairs; the most alike are %s and %s, %.1f dB apart (limit -34)\n", pairs, names[closestA],
                 names[closestB], closest);
    CHECK (pairs == 190);
    CHECK (tooClose == 0);
}

// ---------------------------------------------------------------- TU03

TEST_CASE (tu03_saturation_raises_the_harmonics)
{
    int failures = 0;
    std::printf ("  total harmonics, dB, at Saturation 0, 40, 80, 100, 120, 160, 200 (2nd and 3rd at 100)\n");
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        std::array<double, 11> thd {};
        for (int i = 0; i <= 10; ++i)
            thd[static_cast<std::size_t> (i)] = harmonics (v, 0.2 * i).thdDb;
        double fall = 0.0;
        for (std::size_t i = 1; i < thd.size(); ++i)
            fall = std::max (fall, thd[i - 1] - thd[i]);
        const auto mid = harmonics (v, 1.0);
        std::printf ("  %-8s %6.1f %6.1f %6.1f %6.1f %6.1f %6.1f %6.1f  (%6.1f %6.1f) biggest fall %.2f\n",
                     names[v - 1], thd[0], thd[2], thd[4], mid.thdDb, thd[6], thd[8], thd[10], mid.second, mid.third, fall);
        failures += (thd[0] <= -30.0 && fall <= 0.5 && thd[10] - thd[0] >= 12.0) ? 0 : 1;
    }
    CHECK (failures == 0);
}

// ---------------------------------------------------------------- TU04

TEST_CASE (tu04_level_is_held)
{
    double plain = 0.0, extremes = 0.0, saws = 0.0;
    std::string plainAt, extremeAt, sawAt;
    const auto note = [] (double& worst, std::string& at, double db, int v, double s, double w, double c)
    {
        if (std::abs (db) > worst)
        {
            worst = std::abs (db);
            char text[96];
            std::snprintf (text, sizeof (text), "%s sat %.1f warmth %.0f colour %.0f: %+.2f dB", names[v - 1], s, w, c, db);
            at = text;
        }
    };
    const double sawRms = acRms (through (0, 0.0, 0.0, 0.0, saw (220.0)));
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        for (int i = 0; i <= 20; ++i)
            note (plain, plainAt, toDb (acRms (through (v, 0.1 * i, 0.0, 0.0, sine (220.0))) / referenceRms), v, 0.1 * i, 0.0, 0.0);
        for (double s : { 0.0, 1.0, 2.0 })
            for (double w : { 0.0, 1.0 })
                for (double c : { -1.0, 0.0, 1.0 })
                {
                    note (extremes, extremeAt, toDb (acRms (through (v, s, w, c, sine (220.0))) / referenceRms), v, s, w, c);
                    note (saws, sawAt, toDb (acRms (through (v, s, w, c, saw (220.0))) / sawRms), v, s, w, c);
                }
    }
    std::printf ("  sine, warmth and colour at 0: worst %.2f dB (limit 1): %s\n", plain, plainAt.c_str());
    std::printf ("  sine, extremes: worst %.2f dB (limit 4): %s\n", extremes, extremeAt.c_str());
    std::printf ("  saw: worst %.2f dB (limit 6): %s\n", saws, sawAt.c_str());
    CHECK (plain <= 1.0);
    CHECK (extremes <= 4.0);
    CHECK (saws <= 6.0);
}

// ---------------------------------------------------------------- TU05, TU06

TEST_CASE (tu05_warmth_takes_the_top_down)
{
    double least = 400.0;
    int failures = 0;
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        const double fall = highToLow (v, 0.5, 0.0, 0.0) - highToLow (v, 0.5, 1.0, 0.0);
        least = std::min (least, fall);
        if (fall < 4.0) { ++failures; std::printf ("  %s: only %.1f dB\n", names[v - 1], fall); }
    }
    std::printf ("  warmth 0 to 100: high against low falls by at least %.1f dB (limit 4)\n", least);
    CHECK (failures == 0);
}

TEST_CASE (tu06_colour_goes_from_lo_to_hi)
{
    double least = 400.0;
    int failures = 0;
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        const double lo = highToLow (v, 0.5, 0.0, -1.0), mid = highToLow (v, 0.5, 0.0, 0.0), hi = highToLow (v, 0.5, 0.0, 1.0);
        least = std::min (least, hi - lo);
        if (! (hi - lo >= 6.0 && mid > lo && mid < hi))
        {
            ++failures;
            std::printf ("  %s: LO %.1f, middle %.1f, HI %.1f dB\n", names[v - 1], lo, mid, hi);
        }
    }
    std::printf ("  colour LO to HI: high against low rises by at least %.1f dB (limit 6)\n", least);
    CHECK (failures == 0);
}

// ---------------------------------------------------------------- TU07

TEST_CASE (tu07_every_description_is_true)
{
    int failures = 0;
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        const auto& row = tubeVoicings[static_cast<std::size_t> (v - 1)];
        const std::string text = row.description;
        const auto says = [&text] (const char* word) { return text.find (word) != std::string::npos; };

        const auto h = harmonics (v, 1.0);
        const char* strength = h.thdDb < -20.0 ? "Light drive" : (h.thdDb <= -12.0 ? "Medium drive" : "Heavy drive");
        const char* lead = h.second >= h.third + 3.0 ? "even-led" : (h.third >= h.second + 6.0 ? "odd-led" : "even and odd");

        const double tilt = toDb (bin (through (v, 0.0, 0.0, 0.0, sine (6000.0)), 6000.0))
                            - toDb (bin (through (v, 0.0, 0.0, 0.0, sine (220.0)), 220.0));
        const char* tone = tilt >= 1.0 ? "brighter" : (tilt <= -1.0 ? "darker" : "");

        // Gain for a 0.5-peak sine, one cycle at a time (about 4.5 ms), from the start.
        const auto y = through (v, 1.0, 0.0, 0.0, sine (220.0, 0.5), 0, 16000);
        double first = 0.0;
        for (std::size_t at = 0; at + 436 <= 2880; at += 436)               // the first 30 ms
            first = std::max (first, acRms (y, at, 436));
        const double drop = toDb (first / acRms (y, 14400 - 436, 436));     // against 150 ms
        const bool sags = drop >= 0.5;

        const bool ok = says (strength) && says (lead)
                        && says ("brighter") == (std::strcmp (tone, "brighter") == 0)
                        && says ("darker") == (std::strcmp (tone, "darker") == 0)
                        && says ("sags") == sags
                        && says ("Two stages") == (row.stages == 2) && says ("Three stages") == (row.stages == 3);
        std::printf ("  %-8s %s THD %6.1f, 2nd-3rd %+6.1f, tilt %+5.1f dB, drop %+5.2f dB: %s\n", names[v - 1],
                     ok ? "ok " : "NOT", h.thdDb, h.second - h.third, tilt, drop, row.description);
        failures += ok ? 0 : 1;
    }
    CHECK (failures == 0);
}

// ---------------------------------------------------------------- TU08

TEST_CASE (tu08_no_offset)
{
    double worst = 0.0;
    for (int v = 1; v <= numTubeVoicings; ++v)
        worst = std::max (worst, std::abs (mean (through (v, 2.0, 1.0, 0.0, sine (220.0)))));
    std::printf ("  largest average output %.6f (limit 0.001)\n", worst);
    CHECK (worst <= 0.001);
}

// ---------------------------------------------------------------- TU09

TEST_CASE (tu09_aliasing_d107)
{
    int over = 0, cases = 0;
    double worstAll = -400.0;
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        double worst = -400.0;
        int mine = 0;
        for (float colour : { 0.0f, 1.0f })
            for (int factor : { 2, 4 })
                for (double rate : { 44100.0, 48000.0 })
                    for (int note : { 72, 84, 96, 108 })
                    {
                        auto p = cleanPatch();
                        p.layer[0].osc[0].shape = 0.0f;
                        p.layer[0].fx.tubeType = v;
                        p.layer[0].fx.tubeSaturation = 2.0f;
                        p.layer[0].fx.tubeColour = colour;
                        Rig rig (p, rate, factor);
                        rig.on (note, 127);
                        rig.seconds (0.25);
                        const auto from = rig.render (static_cast<int> (fftSize));
                        const std::vector<double> y (rig.left.begin() + static_cast<std::ptrdiff_t> (from), rig.left.end());
                        const double db = analyse (y, noteHz (note), rate).belowFundamentalDb;
                        worst = std::max (worst, db);
                        ++cases;
                        if (! (db <= -35.0)) ++mine;
                    }
        std::printf ("  %-8s worst %6.1f dB, %d of 32 over\n", names[v - 1], worst, mine);
        over += mine;
        worstAll = std::max (worstAll, worst);
    }
    std::printf ("  %d of %d cases over -35 dB; worst %.1f dB\n", over, cases, worstAll);
    CHECK (cases == 640);
    CHECK (over == 0);
}

// ---------------------------------------------------------------- TU10

TEST_CASE (tu10_always_finite_bounded_and_silent_afterwards)
{
    Random r;
    r.seed (77);
    double most = 0.0, longestTail = 0.0;
    int bad = 0, loudAfter = 0;
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        TubeStage stage;
        stage.prepare (fs);
        stage.apply (v, 1.0, 0.0, 0.0, true, ramp);
        for (long i = 0; i < static_cast<long> (10.0 * fs); ++i)
        {
            if (i % 64 == 0)
            {
                const auto pick = [&r] (double lo, double hi)
                {
                    const auto k = r.next() % 4;
                    return k == 0 ? lo : (k == 1 ? hi : lo + r.unipolar() * (hi - lo));
                };
                // Mostly this voicing; sometimes another one or off.
                const int type = r.next() % 20 == 0 ? static_cast<int> (r.next() % (numTubeVoicings + 1)) : v;
                stage.apply (type, pick (0.0, 2.0), pick (0.0, 1.0), pick (-1.0, 1.0), r.next() % 50 == 0, ramp);
            }
            double l = 4.0 * r.bipolar(), rr = 4.0 * r.bipolar();
            if (stage.isActive()) stage.process (l, rr);
            if (! std::isfinite (l) || ! std::isfinite (rr)) ++bad;
            // While the tube is off the noise passes through, so only the stage's own output counts.
            else if (stage.isRunning()) most = std::max (most, std::max (std::abs (l), std::abs (rr)));
        }
        stage.apply (v, 2.0, 1.0, 1.0, false, ramp);
        for (int i = 0; i < 4800; ++i)
        {
            double l = 4.0 * r.bipolar(), rr = l;
            stage.process (l, rr);
        }
        double lastLoud = 0.0;
        for (long i = 0; i < static_cast<long> (2.0 * fs); ++i)
        {
            double l = 0.0, rr = 0.0;
            stage.process (l, rr);
            if (std::max (std::abs (l), std::abs (rr)) >= 1.0e-6) lastLoud = static_cast<double> (i + 1) / fs;
        }
        longestTail = std::max (longestTail, lastLoud);
        loudAfter += lastLoud < 1.0 ? 0 : 1;
    }
    std::printf ("  largest output %.2f (limit 8); not finite: %d; longest tail %.3f s (limit 1)\n", most, bad, longestTail);
    CHECK (bad == 0);
    CHECK (most <= 8.0);
    CHECK (loudAfter == 0);
}

// ---------------------------------------------------------------- TU11

TEST_CASE (tu11_switching_makes_no_click)
{
    struct Setting { int type; double s, w, c; };
    const auto steady = [] (const Setting& x)
    {
        const auto y = through (x.type, x.s, x.w, x.c, sine (220.0));
        double m = 0.0;
        for (std::size_t i = 1; i < y.size(); ++i) m = std::max (m, std::abs (y[i] - y[i - 1]));
        return m;
    };
    double worst = 0.0;
    int changes = 0;
    std::string where;
    const auto tryChange = [&] (const Setting& a, const Setting& b, const char* what)
    {
        const double allowed = std::max (steady (a), steady (b));
        // The change is made at 7 places in the cycle.
        for (int k = 0; k < 7; ++k)
        {
            TubeStage stage;
            stage.prepare (fs);
            stage.apply (a.type, a.s, a.w, a.c, true, ramp);
            const long at = 9600 + k * 62;
            double last = 0.0, most = 0.0;
            for (long i = 0; i < at + 3840; ++i)                  // 40 ms after the change
            {
                if (i == at) stage.apply (b.type, b.s, b.w, b.c, false, ramp);
                double l = 0.25 * std::sin (2.0 * pi * 220.0 * static_cast<double> (i) / fs), r = l;
                if (stage.isActive()) stage.process (l, r);
                if (i >= at) most = std::max (most, std::abs (l - last));
                last = l;
            }
            ++changes;
            if (most / allowed > worst)
            {
                worst = most / allowed;
                char text[96];
                std::snprintf (text, sizeof (text), "%s, voicing %d to %d, place %d", what, a.type, b.type, k);
                where = text;
            }
        }
    };
    for (int v = 1; v <= numTubeVoicings; ++v)
    {
        const int next = v % numTubeVoicings + 1;
        tryChange ({ 0, 1.0, 0.0, 0.0 }, { v, 1.0, 0.0, 0.0 }, "on");
        tryChange ({ v, 1.0, 0.0, 0.0 }, { 0, 1.0, 0.0, 0.0 }, "off");
        tryChange ({ v, 1.0, 0.0, 0.0 }, { next, 1.0, 0.0, 0.0 }, "voicing");
        tryChange ({ v, 0.0, 0.0, 0.0 }, { v, 2.0, 0.0, 0.0 }, "saturation");
        tryChange ({ v, 1.0, 0.0, 0.0 }, { v, 1.0, 1.0, 0.0 }, "warmth");
        tryChange ({ v, 1.0, 0.0, -1.0 }, { v, 1.0, 0.0, 1.0 }, "colour");
    }
    std::printf ("  %d changes; largest step against the steady sounds: %.2f times (limit 1.25): %s\n", changes, worst,
                 where.c_str());
    CHECK (worst <= 1.25);
}

// ---------------------------------------------------------------- TU14

TEST_CASE (tu14_cost)
{
    // Tube off and on are timed in turn, many times, and the fastest of each is used, so
    // that a passing load on the machine falls on both alike.
    for (int factor : { 2, 4 })
    {
        const auto make = [factor] (int type)
        {
            Patch p = cleanPatch (Waveform::saw);
            for (int l = 0; l < numLayers; ++l)
            {
                p.layer[static_cast<std::size_t> (l)] = p.layer[0];
                p.layer[static_cast<std::size_t> (l)].ladder.on = true;
                p.layer[static_cast<std::size_t> (l)].fx.tubeType = type;
                p.layer[static_cast<std::size_t> (l)].fx.tubeWarmth = 0.5f;
            }
            auto rig = std::make_unique<Rig> (p, 48000.0, factor);
            for (int n = 0; n < 5; ++n)
                rig->on (48 + 3 * n);
            rig->seconds (0.2);
            return rig;
        };
        const auto once = [] (Rig& rig)
        {
            rig.left.clear(); rig.right.clear();
            const auto before = std::chrono::steady_clock::now();
            rig.seconds (0.5);
            return std::chrono::duration<double> (std::chrono::steady_clock::now() - before).count() / 0.5 * 100.0;
        };
        for (int type : { 1, 12, 11, 20 })          // the plainest, one with sag, two stages, three stages
        {
            auto off = make (0), on = make (type);
            double bestOff = 1.0e9, bestOn = 1.0e9;
            for (int repeat = 0; repeat < 24; ++repeat)
            {
                bestOff = std::min (bestOff, once (*off));
                bestOn = std::min (bestOn, once (*on));
            }
            const double each = (bestOn - bestOff) / 3.0;
            std::printf ("  %dx, 3 layers, 15 voices: tube off %.2f%% of one core, %s on all layers %.2f%%: "
                         "%.2f%% per layer (target at 2x: 1%%)\n", factor, bestOff, names[type - 1], bestOn, each);
            if (factor == 2)
                CHECK (each <= 1.0);
        }
    }
    // The stage by itself, as a second view: the costliest voicing.
    for (int factor : { 2, 4 })
    {
        double dearest = 0.0;
        int which = 0;
        for (int v = 1; v <= numTubeVoicings; ++v)
        {
            TubeStage stage;
            stage.prepare (48000.0 * factor);
            stage.apply (v, 1.0, 0.5, 0.0, true, ramp);
            double best = 1.0e9, sum = 0.0;
            for (int repeat = 0; repeat < 5; ++repeat)
            {
                const auto before = std::chrono::steady_clock::now();
                for (int i = 0; i < 24000 * factor; ++i)
                {
                    double l = 0.2 * ((i % 219) / 109.5 - 1.0), r = -l;
                    stage.process (l, r);
                    sum += l + r;
                }
                best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - before).count() / 0.5 * 100.0);
            }
            if (best > dearest && std::isfinite (sum)) { dearest = best; which = v; }
        }
        std::printf ("  %dx, one stage alone: at most %.2f%% of one core (%s)\n", factor, dearest, names[which - 1]);
    }
}

int main (int argc, char** argv)
{
    const auto before = std::chrono::steady_clock::now();
    TubeLevels::get();
    std::printf ("level tables: built once, in %.3f s\n",
                 std::chrono::duration<double> (std::chrono::steady_clock::now() - before).count());
    if (argc == 2)                                           // run the cases whose name holds the argument
    {
        auto& all = testing_::cases();
        for (std::size_t i = all.size(); i-- > 0;)
            if (std::string (all[i].name).find (argv[1]) == std::string::npos)
                all.erase (all.begin() + static_cast<std::ptrdiff_t> (i));
    }
    return testing_::runAll();
}
