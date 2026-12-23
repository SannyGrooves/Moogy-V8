// Phases 10 to 18: each effect against its definition, its stability and its bypass.
#include "Spectrum.h"
#include "TestHarness.h"
#include "synth/Effects.h"
#include "synth/Reverb.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <string>

using namespace testutil;
using namespace synth;

namespace
{
    using Stereo = std::pair<std::vector<float>, std::vector<float>>;

    // Runs the voice-rate chain over a signal made by `in`.
    std::vector<double> voiceFx (const EffectSettings& s, double rate, int n, const std::function<double (int)>& in,
                                 int skip = 0)
    {
        VoiceRateEffects fx;
        fx.prepare (rate);
        fx.apply (s, true);
        std::vector<double> out;
        for (int i = 0; i < n + skip; ++i)
        {
            float l = static_cast<float> (in (i)), r = l;
            if (fx.isActive()) fx.process (l, r);
            if (i >= skip) out.push_back (l);
        }
        return out;
    }

    struct Host
    {
        HostRateEffects fx;
        double rate, quarters = 0.0, tempo;
        Host (const EffectSettings& s, double r = 48000.0, double bpm = 120.0) : rate (r), tempo (bpm)
        {
            fx.prepare (r);
            fx.apply (s, tempo, true);
        }
        void set (const EffectSettings& s) { fx.apply (s, tempo, false); }
        Stereo run (int n, const std::function<double (long)>& in)
        {
            Stereo out;
            for (int i = 0; i < n; ++i)
            {
                float l = static_cast<float> (in (at++)), r = l;
                if (fx.isActive()) fx.process (l, r, quarters, tempo);
                quarters += tempo / 60.0 / rate;
                out.first.push_back (l);
                out.second.push_back (r);
            }
            return out;
        }
        long at = 0;
    };

    std::function<double (long)> sineAt (double hz, double rate, double amp = 0.25)
    {
        return [=] (long i) { return amp * std::sin (2.0 * pi * hz * static_cast<double> (i) / rate); };
    }
    std::function<double (long)> noiseSource (double amp = 0.5)
    {
        auto r = std::make_shared<Random>();
        r->seed (21);
        return [r, amp] (long) { return amp * r->bipolar(); };
    }

    // Amplitude of one frequency in a stretch of signal (Hann window).
    template <typename T>
    double toneLevel (const std::vector<T>& x, std::size_t from, std::size_t n, double hz, double rate)
    {
        double re = 0.0, im = 0.0, w = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            const double window = 0.5 - 0.5 * std::cos (2.0 * pi * i / n);
            re += window * x[from + i] * std::cos (2.0 * pi * hz * i / rate);
            im += window * x[from + i] * std::sin (2.0 * pi * hz * i / rate);
            w += window;
        }
        return 2.0 * std::sqrt (re * re + im * im) / w;
    }

    bool allFinite (const std::vector<float>& x)
    {
        for (float v : x)
            if (! std::isfinite (v)) return false;
        return true;
    }
}

// ---------------------------------------------------------------- bypass, all effects

TEST_CASE (fx_off_is_bit_exact_and_switching_off_returns_to_it)
{
    const auto run = [] (const std::function<void (Patch&)>& change, bool toggle)
    {
        auto p = cleanPatch (Waveform::saw);
        p.layer[0].ladder.on = true;
        change (p);
        Rig rig (p);
        rig.on (50);
        rig.seconds (0.2);
        if (toggle)
        {
            auto q = p;
            auto& f = q.layer[0].fx;
            f.saturation = SaturationType::valve; f.lowPassOn = f.ringOn = f.phaserOn = f.delayOn = true;
            f.delay2On = f.chorusOn = true;
            q.reverb.on = true;
            rig.set (q);
            rig.seconds (0.2);
            rig.set (p);
        }
        else
            rig.seconds (0.2);
        rig.seconds (0.2);
        return rig.left;
    };
    const auto plain = run ([] (Patch&) {}, false);
    // Every setting moved but every effect off: nothing changes.
    CHECK (plain == run ([] (Patch& p)
    {
        auto& f = p.layer[0].fx;
        f.saturationDrive = f.saturationMix = f.lowPassResonance = f.ringMix = f.phaserMix = f.delayMix = 1.0f;
        f.lowPassCutoffHz = 100.0f; f.delayFeedback = 0.9f; f.flanger = true;
        f.delayLowCutHz = 500.0f; f.delayHighCutHz = 2000.0f; f.delay2Mix = f.delay2ModDepth = f.delay2Duck = 1.0f;
        f.delay2PingPong = true; f.delay2LowCutHz = 500.0f;
        p.reverb.mix = 1.0f; p.reverb.type = ReverbType::space; p.reverb.decaySeconds = 20.0f;
        p.reverb.lowCutHz = 500.0f; p.reverb.highCutHz = 2000.0f; p.reverb.impulseIndex = 7;
    }, false));
    // Everything on and off again: after the 5 ms fades the signal is the dry one again.
    // The saturation's removal is the longest: allow 40 ms.
    const auto toggled = run ([] (Patch&) {}, true);
    CHECK (toggled != plain);
    const std::size_t from = static_cast<std::size_t> (0.44 * 48000);
    bool same = true;
    for (std::size_t i = from; i < plain.size(); ++i)
        same = same && std::abs (toggled[i] - plain[i]) < 1.0e-6f;
    CHECK (same);
}

TEST_CASE (fx_switching_does_not_click)
{
    const char* names[] = { "saturation", "low-pass", "ring", "phaser", "delay", "delay 2", "chorus", "reverb" };
    for (int which = 0; which < 8; ++which)
    {
        auto p = cleanPatch();
        Rig rig (p);
        rig.on (45);
        rig.seconds (0.3);
        const double normal = maxStep (rig.left, 4800, rig.left.size());
        auto q = p;
        auto& f = q.layer[0].fx;
        if (which == 0) { f.saturation = SaturationType::valve; f.saturationDrive = 0.3f; }
        if (which == 1) { f.lowPassOn = true; f.lowPassCutoffHz = 800.0f; }
        if (which == 2) { f.ringOn = true; f.ringHz = 100.0f; f.ringMix = 0.5f; }
        if (which == 3) f.phaserOn = true;
        if (which == 4) f.delayOn = true;
        if (which == 5) f.delay2On = true;
        if (which == 6) f.chorusOn = true;
        if (which == 7) q.reverb.on = true;
        double worst = 0.0;
        for (int i = 0; i < 6; ++i)
        {
            rig.set ((i % 2) == 0 ? q : p);
            const auto from = rig.render (7200);
            worst = std::max (worst, maxStep (rig.left, from, rig.left.size()));
        }
        if (worst > 3.0 * normal)
            std::printf ("  %s: largest step %.1f times the dry tone's\n", names[which], worst / normal);
        CHECK (worst <= 3.0 * normal);
    }
}

TEST_CASE (fx_tails_ring_on_after_the_note_and_end_in_exact_silence)
{
    for (int which = 0; which < 2; ++which)
    {
        auto p = cleanPatch();
        for (auto& e : p.layer[0].env) e.release = 0.01f;
        if (which == 0) { p.layer[0].fx.delayOn = true; p.layer[0].fx.delayFeedback = 0.5f; }
        else { p.reverb.on = true; p.reverb.decaySeconds = 1.0f; p.reverb.mix = 0.5f; }
        Rig rig (p);
        rig.on (60);
        rig.seconds (0.2);
        rig.off (60);
        rig.seconds (0.2);
        const auto tail = rig.seconds (0.3);
        CHECK (peak (rig.left, tail, rig.left.size()) > 1.0e-4);
        rig.seconds (20.0);
        const auto end = rig.seconds (0.5);
        CHECK (peak (rig.left, end, rig.left.size()) == 0.0);
        CHECK (peak (rig.right, end, rig.right.size()) == 0.0);
    }
}

// ---------------------------------------------------------------- Phase 10: low-pass

TEST_CASE (p10_low_pass_matches_its_definition)
{
    // Independent reference: a second-order low-pass 1 / (s^2 + k s + 1), mapped with the
    // bilinear transform with the cutoff pre-warped.
    const double rate = 96000.0;
    double worst = 0.0;
    for (double cutoff : { 100.0, 1000.0, 8000.0 })
        for (double resonance : { 0.0, 0.5, 1.0 })
            for (double ratio : { 0.25, 0.5, 1.0, 2.0, 2.4 })
            {
                EffectSettings s;
                s.lowPassOn = true;
                s.lowPassCutoffHz = static_cast<float> (cutoff);
                s.lowPassResonance = static_cast<float> (resonance);
                const double hz = cutoff * ratio;
                const auto y = voiceFx (s, rate, 65536, [&] (int i) { return 0.05 * std::sin (2.0 * pi * hz * i / rate); }, 96000);
                const double measured = toneLevel (y, 0, y.size(), hz, rate) / 0.05;
                const double k = StateVariableFilter::dampingFor (resonance * 0.8);
                const double w = std::tan (pi * hz / rate) / std::tan (pi * cutoff / rate);
                const double expected = 1.0 / std::sqrt ((1 - w * w) * (1 - w * w) + (k * w) * (k * w));
                worst = std::max (worst, std::abs (toDb (measured / expected)));
            }
    std::printf ("  worst difference from the reference %.4f dB over 45 points\n", worst);
    CHECK (worst < 0.1);
}

TEST_CASE (p10_low_pass_stays_stable_under_fast_changes)
{
    VoiceRateEffects fx;
    fx.prepare (96000.0);
    EffectSettings s;
    s.lowPassOn = true;
    s.lowPassResonance = 1.0f;
    fx.apply (s, true);
    Random r;
    r.seed (8);
    double worst = 0.0;
    for (int i = 0; i < 400000; ++i)
    {
        if (i % 64 == 0)
        {
            s.lowPassCutoffHz = static_cast<float> (20.0 * std::pow (1000.0, r.unipolar()));
            fx.apply (s, false);
        }
        float a = static_cast<float> (r.bipolar()), b = a;
        fx.process (a, b);
        worst = std::max (worst, static_cast<double> (std::abs (a)));
    }
    std::printf ("  peak with full resonance, random jumps and full-scale noise %.2f\n", worst);
    CHECK (std::isfinite (worst) && worst < 40.0);
}

// ---------------------------------------------------------------- Phase 11: ring modulator

TEST_CASE (p11_ring_output_is_sum_and_difference)
{
    EffectSettings s;
    s.ringOn = true;
    s.ringMix = 1.0f;
    for (double carrier : { 1.0, 55.0, 200.0, 1000.0, 5000.0 })
    {
        s.ringHz = static_cast<float> (carrier);
        const double rate = 96000.0, f = 7000.0;
        const auto y = voiceFx (s, rate, 192000, [&] (int i) { return 0.5 * std::sin (2.0 * pi * f * i / rate); }, 9600);
        const double sum = toneLevel (y, 0, y.size(), f + carrier, rate), diff = toneLevel (y, 0, y.size(), f - carrier, rate);
        CHECK (std::abs (sum - 0.25) < 0.001 && std::abs (diff - 0.25) < 0.001);
        if (carrier >= 55.0)
            CHECK (toneLevel (y, 0, y.size(), f, rate) < 1.0e-5 && toneLevel (y, 0, y.size(), carrier, rate) < 1.0e-5);
    }
}

TEST_CASE (p11_ring_aliasing_through_the_engine)
{
    double worst = -400.0;
    for (int factor : { 2, 4 })
        for (double rate : { 44100.0, 48000.0 })
            for (int note : { 72, 84, 96, 108 })
            {
                auto p = cleanPatch();
                p.layer[0].osc[0].shape = 0.0f;
                p.layer[0].fx.ringOn = true;
                p.layer[0].fx.ringMix = 1.0f;
                p.layer[0].fx.ringHz = 5000.0f;
                Rig rig (p, rate, factor);
                rig.on (note, 127);
                rig.seconds (0.25);
                const auto from = rig.render (static_cast<int> (fftSize));
                std::vector<std::complex<double>> a (fftSize);
                for (std::size_t i = 0; i < fftSize; ++i) a[i] = rig.left[from + i] * spectrumWindow (i);
                fft (a);
                // True lines: |h * f0 +/- 5000|, odd h (a triangle).
                std::vector<char> wanted (fftSize / 2, 0);
                const double f0 = noteHz (note), bin = rate / fftSize;
                for (int h = 1; h * f0 < 100000.0; ++h)
                    for (double hz : { std::abs (h * f0 - 5000.0), h * f0 + 5000.0 })
                        if (hz < rate / 2)
                            for (long b = std::lround (hz / bin) - 8; b <= std::lround (hz / bin) + 8; ++b)
                                if (b >= 0 && b < static_cast<long> (fftSize / 2)) wanted[static_cast<std::size_t> (b)] = 1;
                double strongest = 0.0, other = 0.0;
                for (std::size_t b = 0; b < fftSize / 2 && b * bin < 20000.0; ++b)
                    (wanted[b] ? strongest : other) = std::max (wanted[b] ? strongest : other, b > 8 ? std::abs (a[b]) : 0.0);
                worst = std::max (worst, toDb (other / strongest));
            }
    std::printf ("  ring modulator, 5 kHz: worst alias %.1f dB below the strongest line (16 cases)\n", worst);
    CHECK (worst <= -35.0);
}

// ---------------------------------------------------------------- Phase 12: phaser

TEST_CASE (p12_phaser_sweeps_and_stays_stable)
{
    EffectSettings s;
    s.phaserOn = true;
    s.phaserMix = 1.0f; s.phaserDepth = 1.0f; s.phaserRateHz = 0.5f; s.phaserFeedback = 0.0f;
    Host h (s);
    const auto out = h.run (96000, sineAt (800.0, 48000.0));
    double lo = 9.0, hi = 0.0;
    for (std::size_t at = 0; at + 1200 <= out.first.size(); at += 1200)
    {
        const double v = rms (out.first, at, at + 1200);
        lo = std::min (lo, v); hi = std::max (hi, v);
    }
    std::printf ("  level of an 800 Hz tone moves over %.1f dB\n", toDb (hi / std::max (lo, 1.0e-9)));
    CHECK (toDb (hi / std::max (lo, 1.0e-9)) > 12.0);
    for (float feedback : { -0.9f, 0.9f })
        for (double rate : { 44100.0, 192000.0 })
        {
            s.phaserFeedback = feedback; s.phaserRateHz = 10.0f;
            Host hot (s, rate);
            const auto y = hot.run (static_cast<int> (4 * rate), noiseSource (1.0));
            CHECK (allFinite (y.first) && peak (y.first, 0, y.first.size()) < 12.0);
            const auto after = hot.run (static_cast<int> (rate), [] (long) { return 0.0; });
            CHECK (peak (after.first, after.first.size() / 2, after.first.size()) < 1.0e-5);
        }
}

// ---------------------------------------------------------------- Phase 13: delay

TEST_CASE (p13_echo_times_and_levels)
{
    EffectSettings s;
    s.delayOn = true; s.delayMix = 0.25f; s.delayFeedback = 0.5f; s.delaySeconds = 0.1f;
    for (double rate : { 44100.0, 96000.0 })
    {
        Host h (s, rate);
        const auto y = h.run (static_cast<int> (0.45 * rate), [] (long i) { return i == 0 ? 1.0 : 0.0; });
        const int d = static_cast<int> (std::lround (0.1 * rate));
        CHECK (std::abs (y.first[0] - 0.75f) < 1.0e-5);
        for (int k = 1; k <= 4; ++k)
            CHECK (std::abs (y.first[static_cast<std::size_t> (k * d)] - 0.25 * std::pow (0.5, k - 1)) < 1.0e-4);
        CHECK (peak (y.first, 10, static_cast<std::size_t> (d - 2)) == 0.0);
    }
    for (float ms : { 1.0f, 2000.0f })
    {
        s.delaySeconds = ms * 0.001f;
        Host h (s);
        CHECK (std::abs (h.fx.delaySamples() - ms * 48.0) < 0.01);
    }
    // Longest setting of feedback stays bounded.
    s.delayFeedback = 0.95f; s.delaySeconds = 0.0013f; s.delayMix = 1.0f;
    Host hot (s);
    const auto y = hot.run (480000, noiseSource (1.0));
    CHECK (allFinite (y.first) && peak (y.first, 0, y.first.size()) <= 20.5);
}

TEST_CASE (p13_tempo_sync_and_halving)
{
    EffectSettings s;
    s.delayOn = true; s.delaySync = true; s.delayDivision = 6;     // an eighth by default
    Host h (s, 48000.0, 120.0);
    CHECK (std::abs (h.fx.delaySamples() - 12000.0) < 0.01 && h.fx.halvings() == 0);
    h.tempo = 60.0;
    h.run (48000, [] (long) { return 0.0; });                      // follows a tempo change
    CHECK (std::abs (h.fx.delaySamples() - 24000.0) < 0.01);
    int halvings = 0;
    CHECK (delaySecondsFor (true, 0.1, 0, 20.0, halvings) <= 2.0 && halvings > 0);
    const double quarter = 60.0 / 40.0;
    for (int d = 0; d < numSyncDivisions; ++d)
    {
        const double got = delaySecondsFor (true, 0.1, d, 40.0, halvings);
        CHECK (std::abs (got * std::pow (2.0, halvings) - std::max (0.001, syncQuarters[d] * quarter)) < 1.0e-9);
        CHECK (got <= 2.0 + 1.0e-9);
    }
}

// T08: after a change of delay time the repeats of a steady 1 kHz tone are within
// 5 cents once 1 s plus one delay period has passed.
TEST_CASE (t08_repeat_pitch_after_a_time_change)
{
    double worst = 0.0;
    for (double rate : hostRates)
        for (const auto& change : { std::pair<double, double> { 0.375, 0.05 }, { 0.05, 1.2 }, { 1.5, 0.2 },
                                    { 0.001, 2.0 }, { 2.0, 0.001 }, { 0.25, 0.2513 } })
        {
            EffectSettings s;
            s.delayOn = true; s.delayMix = 1.0f; s.delayFeedback = 0.0f;
            s.delaySeconds = static_cast<float> (change.first);
            Host h (s, rate);
            const auto tone = sineAt (1000.0, rate);
            h.run (static_cast<int> (2.5 * rate), tone);
            s.delaySeconds = static_cast<float> (change.second);
            h.set (s);
            h.run (static_cast<int> ((1.0 + change.second) * rate), tone);
            const auto y = h.run (static_cast<int> (rate), tone);
            for (std::size_t at = 0; at + static_cast<std::size_t> (0.1 * rate) <= y.first.size();
                 at += static_cast<std::size_t> (0.1 * rate))
            {
                const double hz = frequencyOf (y.first, at, at + static_cast<std::size_t> (0.1 * rate), rate);
                worst = std::max (worst, std::abs (cents (hz, 1000.0)));
            }
        }
    std::printf ("  T08: worst repeat pitch error %.3f cents over 36 changes (limit 5)\n", worst);
    CHECK (worst <= 5.0);
}

// ---------------------------------------------------------------- 1.3: delay filters and delay 2 (D069)
// (The pattern filter and tracking oscillator tests went with those effects.)

namespace
{
    // The level of the n-th echo of a tone burst: RMS over the middle of each echo.
    double echoLevel (const std::vector<float>& y, std::size_t start, std::size_t length)
    {
        return rms (y, start + length / 4, start + 3 * length / 4);
    }
}

TEST_CASE (d01_delay_cuts_sit_in_the_feedback_path)
{
    const double rate = 48000.0;
    // A 50 ms burst, a 0.2 s delay at 100% wet and 70% feedback: each echo goes through the
    // cuts once more, so each is weaker than the last by more than the feedback alone.
    const auto run = [rate] (float lowCut, float highCut, double hz, bool second)
    {
        EffectSettings s;
        s.delayOn = true; s.delayMix = 1.0f; s.delayFeedback = 0.7f; s.delaySeconds = 0.2f;
        s.delayLowCutHz = lowCut; s.delayHighCutHz = highCut;
        Host h (s, rate);
        const auto tone = sineAt (hz, rate);
        const auto y = h.run (static_cast<int> (1.0 * rate), [&tone, rate] (long i)
                              { return i < static_cast<long> (0.05 * rate) ? tone (i) : 0.0; });
        const auto d = static_cast<std::size_t> (0.2 * rate), len = static_cast<std::size_t> (0.05 * rate);
        return echoLevel (y.first, second ? 2 * d : d, len);
    };
    const double open1 = run (minLowCutHz, maxHighCutHz, 100.0, false), open2 = run (minLowCutHz, maxHighCutHz, 100.0, true);
    const double low1 = run (1000.0f, maxHighCutHz, 100.0, false), low2 = run (1000.0f, maxHighCutHz, 100.0, true);
    const double hiOpen1 = run (minLowCutHz, maxHighCutHz, 8000.0, false);
    const double high1 = run (minLowCutHz, 1000.0f, 8000.0, false), high2 = run (minLowCutHz, 1000.0f, 8000.0, true);
    std::printf ("  100 Hz echoes: %.1f, %.1f dB open; low cut 1 kHz: %.1f, %.1f dB\n", 20.0 * std::log10 (open1),
                 20.0 * std::log10 (open2), 20.0 * std::log10 (low1), 20.0 * std::log10 (low2));
    std::printf ("  8 kHz echoes: %.1f dB open; high cut 1 kHz: %.1f, %.1f dB\n", 20.0 * std::log10 (hiOpen1),
                 20.0 * std::log10 (high1), 20.0 * std::log10 (high2));
    CHECK (std::abs (20.0 * std::log10 (open2 / open1) - 20.0 * std::log10 (0.7)) < 0.2);   // open: feedback only
    CHECK (low1 < 0.03 * open1);                     // 12 dB/octave, 3.3 octaves below: about -40 dB
    CHECK (low2 < 0.05 * low1);                      // the second echo went through the cut twice
    CHECK (high1 < 0.03 * hiOpen1);
    CHECK (high2 < 0.05 * high1);
    // At the ends of their ranges the cuts are off: echoes exactly as before 1.3 (p13).
    EffectSettings s;
    s.delayOn = true; s.delayMix = 0.25f; s.delayFeedback = 0.5f; s.delaySeconds = 0.1f;
    Host h (s);
    const auto y = h.run (24000, [] (long i) { return i == 0 ? 1.0 : 0.0; });
    CHECK (y.first[4800] == 0.25f && y.first[9600] == 0.125f);
}

TEST_CASE (d02_delay2_sync_at_120_bpm)
{
    const double rate = 48000.0;
    // At 120 BPM a quarter is 0.5 s: every length lands on its exact sample.
    const char* names[] = { "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/2 dotted", "1/4 dotted", "1/8 dotted",
                            "1/16 dotted", "1/32 dotted", "1/2 triplet", "1/4 triplet", "1/8 triplet", "1/16 triplet",
                            "1/32 triplet" };
    int wrong = 0;
    for (int d = 0; d < numDelay2Divisions; ++d)
    {
        EffectSettings s;
        s.delay2On = true; s.delay2Sync = true; s.delay2Division = d; s.delay2Mix = 1.0f; s.delay2Feedback = 0.0f;
        Host h (s, rate, 120.0);
        const double want = delay2Quarters[d] * 0.5 * rate;
        const auto y = h.run (static_cast<int> (want) + 100, [] (long i) { return i == 0 ? 1.0 : 0.0; });
        const auto at = static_cast<std::size_t> (std::lround (want));
        const bool right = std::abs (h.fx.delay2Samples() - want) < 1.0e-6 && h.fx.delay2Halvings() == 0
                           && std::abs (y.first[at] - 1.0f) < 1.0e-4f && peak (y.first, 1, at - 1) < 1.0e-6;
        if (! right)
        {
            ++wrong;
            std::printf ("  %s: %.2f samples, want %.2f\n", names[d], h.fx.delay2Samples(), want);
        }
    }
    std::printf ("  %d lengths, %d wrong at 120 BPM (1 bar = 96000 samples, 1/8 dotted = 18000, 1/8 triplet = 8000)\n",
                 numDelay2Divisions, wrong);
    CHECK (wrong == 0);
    // It follows the tempo, and a length over 4 s is halved until it fits.
    EffectSettings s;
    s.delay2On = true; s.delay2Division = 0;
    Host h (s, rate, 120.0);
    CHECK (std::abs (h.fx.delay2Samples() - 96000.0) < 1.0e-6);
    h.tempo = 60.0;
    h.run (static_cast<int> (0.5 * rate), [] (long) { return 0.0; });
    CHECK (std::abs (h.fx.delay2Samples() - 192000.0) < 1.0e-6 && h.fx.delay2Halvings() == 0);
    int halvings = 0;
    CHECK (std::abs (delay2SecondsFor (true, 0.3, 0, 30.0, halvings) - 4.0) < 1.0e-9 && halvings == 1);
    CHECK (std::abs (delay2SecondsFor (true, 0.3, 0, 20.0, halvings) - 3.0) < 1.0e-9 && halvings == 2);
    // Sync off: the free time, 1 ms to 4 s.
    s.delay2Sync = false;
    for (float seconds : { 0.001f, 0.25f, 4.0f })
    {
        s.delay2Seconds = seconds;
        Host free (s, rate);
        CHECK (std::abs (free.fx.delay2Samples() - std::max (2.0, seconds * rate)) < 0.01);
    }
}

TEST_CASE (d03_delay2_feedback_and_ping_pong)
{
    const double rate = 48000.0;
    EffectSettings s;
    s.delay2On = true; s.delay2Sync = false; s.delay2Seconds = 0.1f; s.delay2Mix = 1.0f; s.delay2Feedback = 0.5f;
    const auto d = static_cast<std::size_t> (0.1 * rate);
    {
        Host h (s, rate);
        const auto y = h.run (static_cast<int> (0.5 * rate), [] (long i) { return i == 0 ? 1.0 : 0.0; });
        for (int k = 1; k <= 3; ++k)
            CHECK (std::abs (y.first[k * d] - std::pow (0.5, k - 1)) < 1.0e-4 && std::abs (y.second[k * d] - std::pow (0.5, k - 1)) < 1.0e-4);
    }
    // Ping-pong: a sound on the left only. Both sides go in on the left; echoes then swap.
    s.delay2PingPong = true;
    Host h (s, rate);
    Stereo y;
    for (long i = 0; i < static_cast<long> (0.5 * rate); ++i)
    {
        float l = i == 0 ? 1.0f : 0.0f, r = 0.0f;
        h.fx.process (l, r, h.quarters, h.tempo);
        y.first.push_back (l);
        y.second.push_back (r);
    }
    std::printf ("  ping-pong echoes, left/right: %.3f/%.3f, %.3f/%.3f, %.3f/%.3f\n", y.first[d], y.second[d],
                 y.first[2 * d], y.second[2 * d], y.first[3 * d], y.second[3 * d]);
    CHECK (std::abs (y.first[d] - 0.5f) < 1.0e-4f && std::abs (y.second[d]) < 1.0e-6f);
    CHECK (std::abs (y.first[2 * d]) < 1.0e-6f && std::abs (y.second[2 * d] - 0.25f) < 1.0e-4f);
    CHECK (std::abs (y.first[3 * d] - 0.125f) < 1.0e-4f && std::abs (y.second[3 * d]) < 1.0e-6f);
}

TEST_CASE (d04_delay2_lfo_moves_the_time_with_the_beat)
{
    const double rate = 48000.0;
    // A steady 1 kHz tone, all echo: the LFO's swing of the time bends the echo's pitch,
    // and the bend repeats once per LFO length (here 1/4 = 0.5 s at 120 BPM).
    const auto bends = [rate] (float depth, std::vector<double>& pitch)
    {
        EffectSettings s;
        s.delay2On = true; s.delay2Sync = false; s.delay2Seconds = 0.05f; s.delay2Mix = 1.0f; s.delay2Feedback = 0.0f;
        s.delay2ModDivision = 5; s.delay2ModDepth = depth;                // 1/4
        Host h (s, rate, 120.0);
        const auto tone = sineAt (1000.0, rate);
        h.run (static_cast<int> (0.5 * rate), tone);
        const auto y = h.run (static_cast<int> (1.0 * rate), tone);
        double lo = 1.0e9, hi = 0.0;
        const auto window = static_cast<std::size_t> (0.025 * rate);
        for (std::size_t at = 0; at + window <= y.first.size(); at += window)
        {
            const double c = cents (frequencyOf (y.first, at, at + window, rate), 1000.0);
            pitch.push_back (c);
            lo = std::min (lo, c);
            hi = std::max (hi, c);
        }
        return hi - lo;
    };
    std::vector<double> still, moving;
    const double none = bends (0.0f, still), full = bends (1.0f, moving);
    // The same bend half a second (one LFO cycle) later.
    double repeat = 0.0;
    for (std::size_t i = 0; i + 20 < moving.size(); ++i)
        repeat = std::max (repeat, std::abs (moving[i] - moving[i + 20]));
    std::printf ("  echo pitch swing: %.2f cents at depth 0, %.1f cents at 100%%; one cycle later within %.2f cents\n",
                 none, full, repeat);
    CHECK (none < 0.5);
    CHECK (full > 50.0);
    CHECK (repeat < 3.0);
}

TEST_CASE (d05_delay2_ducking_dips_the_echoes_while_the_layer_plays)
{
    const double rate = 48000.0;
    const auto run = [rate] (float duck)
    {
        EffectSettings s;
        s.delay2On = true; s.delay2Sync = false; s.delay2Seconds = 0.25f; s.delay2Mix = 0.5f; s.delay2Feedback = 0.6f;
        s.delay2Duck = duck;
        Host h (s, rate);
        const auto tone = sineAt (440.0, rate, 0.5);
        return h.run (static_cast<int> (2.2 * rate), [&tone, rate] (long i) { return i < static_cast<long> (rate) ? tone (i) : 0.0; });
    };
    const auto plain = run (0.0f), ducked = run (1.0f);
    // While playing: the dry half is the same, so compare what is left after removing it.
    const auto wetLevel = [rate] (const Stereo& y, double from, double to, bool playing)
    {
        const auto tone = sineAt (440.0, rate, 0.5);
        double sum = 0.0;
        const auto a = static_cast<std::size_t> (from * rate), b = static_cast<std::size_t> (to * rate);
        for (std::size_t i = a; i < b; ++i)
        {
            const double wet = y.first[i] - (playing ? 0.5 * tone (static_cast<long> (i)) : 0.0);
            sum += wet * wet;
        }
        return std::sqrt (sum / static_cast<double> (b - a));
    };
    const double whilePlain = wetLevel (plain, 0.5, 1.0, true), whileDucked = wetLevel (ducked, 0.5, 1.0, true);
    const double afterPlain = wetLevel (plain, 1.8, 2.2, false), afterDucked = wetLevel (ducked, 1.8, 2.2, false);
    std::printf ("  echoes while playing: %.4f plain, %.4f ducked; 0.8 s after: %.4f plain, %.4f ducked\n",
                 whilePlain, whileDucked, afterPlain, afterDucked);
    CHECK (whileDucked < 0.1 * whilePlain);
    CHECK (afterDucked > 0.7 * afterPlain);
}

TEST_CASE (d06_delay2_is_stable_and_off_passes_untouched)
{
    EffectSettings s;
    s.delay2On = true; s.delay2Sync = false; s.delay2Seconds = 0.0013f; s.delay2Feedback = 0.95f; s.delay2Mix = 1.0f;
    s.delay2ModDepth = 1.0f; s.delay2ModDivision = numSyncDivisions - 1; s.delay2PingPong = true;
    s.delay2LowCutHz = maxLowCutHz; s.delay2HighCutHz = minHighCutHz;
    for (double rate : { 44100.0, 192000.0 })
    {
        Host h (s, rate, 300.0);
        const auto y = h.run (static_cast<int> (3 * rate), noiseSource (1.0));
        CHECK (allFinite (y.first) && allFinite (y.second) && peak (y.first, 0, y.first.size()) < 25.0);
    }
    // Off, with every other setting moved: the effects chain is not even run.
    s.delay2On = false;
    Host off (s);
    CHECK (! off.fx.isActive());
    // On and off again: the tail is dropped, and after the 5 ms fade the dry sound is back.
    s.delay2On = true; s.delay2Seconds = 0.1f; s.delay2Feedback = 0.5f;
    Host h (s);
    h.run (9600, noiseSource (0.5));
    s.delay2On = false;
    h.set (s);
    h.run (480, noiseSource (0.5));
    CHECK (! h.fx.isActive());
}

// ---------------------------------------------------------------- Phase 16: chorus, flanger

TEST_CASE (p16_chorus_and_flanger)
{
    for (bool flanger : { false, true })
    {
        EffectSettings s;
        s.chorusOn = true; s.flanger = flanger; s.chorusMix = 1.0f; s.chorusDepth = 1.0f;
        s.chorusRateHz = 1.0f; s.chorusFeedback = 0.0f;
        Host h (s);
        h.run (4800, sineAt (1000.0, 48000.0));
        const auto y = h.run (96000, sineAt (1000.0, 48000.0));
        double lo = 9.0e9, hi = 0.0;
        for (std::size_t at = 0; at + 2400 <= y.first.size(); at += 2400)
        {
            const double hz = frequencyOf (y.first, at, at + 2400, 48000.0);
            lo = std::min (lo, hz); hi = std::max (hi, hz);
        }
        // A swept delay shifts the pitch up and down: more for the chorus's longer sweep.
        std::printf ("  %s: a 1 kHz tone moves between %.1f and %.1f Hz\n", flanger ? "flanger" : "chorus", lo, hi);
        CHECK (hi > 1005.0 && lo < 995.0);
        CHECK (y.first != y.second);                         // the two sides move apart
        for (float feedback : { -0.9f, 0.9f })
        {
            s.chorusFeedback = feedback; s.chorusRateHz = 5.0f;
            Host hot (s, 192000.0);
            const auto z = hot.run (768000, noiseSource (1.0));
            CHECK (allFinite (z.first) && peak (z.first, 0, z.first.size()) < 12.0);
        }
    }
}

// ---------------------------------------------------------------- Phase 17: saturation

TEST_CASE (p17_level_compensation_and_transparency)
{
    const double rate = 96000.0;
    double worst = 0.0;
    for (auto type : { SaturationType::valve, SaturationType::transformer })
        for (float drive = 0.0f; drive <= 1.0f; drive += 0.05f)
        {
            EffectSettings s;
            s.saturation = type; s.saturationDrive = drive; s.saturationMix = 1.0f;
            const auto y = voiceFx (s, rate, 96000, [&] (int i) { return 0.25 * std::sin (2.0 * pi * 997.0 * i / rate); }, 96000);
            double sum = 0.0;
            for (double v : y) sum += v * v;
            worst = std::max (worst, std::abs (toDb (std::sqrt (sum / y.size()) / (0.25 * std::sqrt (0.5)))));
        }
    std::printf ("  RMS of a 0.25-peak 997 Hz sine stays within %.2f dB over all drive settings\n", worst);
    CHECK (worst < 1.0);
    // Mix 0 is the dry signal.
    EffectSettings s;
    s.saturation = SaturationType::valve; s.saturationDrive = 1.0f; s.saturationMix = 0.0f;
    const auto y = voiceFx (s, rate, 1000, [] (int i) { return 0.3 * std::sin (0.01 * i); });
    bool same = true;
    for (int i = 0; i < 1000; ++i) same = same && y[static_cast<std::size_t> (i)] == static_cast<float> (0.3 * std::sin (0.01 * i));
    CHECK (same);
}

TEST_CASE (p17_saturation_aliasing_d107)
{
    for (auto type : { SaturationType::valve, SaturationType::transformer })
    {
        double worst = -400.0;
        int over = 0, cases = 0;
        for (int factor : { 2, 4 })
            for (double rate : { 44100.0, 48000.0 })
                for (int note : { 72, 84, 96, 108 })
                {
                    auto p = cleanPatch();
                    p.layer[0].osc[0].shape = 0.0f;
                    p.layer[0].fx.saturation = type;
                    p.layer[0].fx.saturationDrive = 1.0f;
                    p.layer[0].fx.saturationMix = 1.0f;
                    Rig rig (p, rate, factor);
                    rig.on (note, 127);
                    rig.seconds (0.25);
                    const auto from = rig.render (static_cast<int> (fftSize));
                    const std::vector<double> y (rig.left.begin() + static_cast<std::ptrdiff_t> (from), rig.left.end());
                    const double db = analyse (y, noteHz (note), rate).belowFundamentalDb;
                    worst = std::max (worst, db);
                    ++cases;
                    over += db <= -35.0 ? 0 : 1;
                }
        std::printf ("  %s at full drive on a triangle: %d of %d over; worst %.1f dB\n",
                     type == SaturationType::valve ? "valve" : "transformer", over, cases, worst);
        CHECK (over == 0);
    }
}

// ---------------------------------------------------------------- Phase 18: reverb

namespace
{
    // Impulse response energy in 10 ms blocks.
    std::vector<double> impulseEnergy (ReverbType type, float decay, double rate, double seconds, std::vector<float>* raw = nullptr)
    {
        Reverb r;
        r.prepare (rate);
        ReverbSettings s;
        s.on = true; s.type = type; s.decaySeconds = decay; s.mix = 1.0f;
        r.apply (s, true);
        std::vector<double> e;
        const int block = static_cast<int> (0.01 * rate);
        double sum = 0.0;
        for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
        {
            float a = i == 0 ? 1.0f : 0.0f, b = a;
            r.process (a, b);
            if (raw != nullptr) raw->push_back (a);
            sum += static_cast<double> (a) * a + static_cast<double> (b) * b;
            if ((i + 1) % block == 0) { e.push_back (sum); sum = 0.0; }
        }
        return e;
    }
}

TEST_CASE (p18_five_types_have_decaying_tails)
{
    const char* names[] = { "room", "hall", "plate", "shimmer", "space" };
    std::vector<std::vector<float>> responses;
    for (int type = 0; type < numReverbTypes; ++type)
    {
        for (float decay : { 1.0f, 4.0f })
        {
            std::vector<float> raw;
            const auto e = impulseEnergy (static_cast<ReverbType> (type), decay, 48000.0, decay * 1.5, &raw);
            if (decay == 1.0f) responses.push_back (raw);
            // Schroeder: energy still to come. The slope from -5 to -25 dB gives the decay time.
            std::vector<double> rest (e.size());
            double sum = 0.0;
            for (std::size_t i = e.size(); i-- > 0;) rest[i] = (sum += e[i]);
            double at5 = -1.0, at25 = -1.0;
            for (std::size_t i = 0; i < rest.size(); ++i)
            {
                const double db = 10.0 * std::log10 (rest[i] / rest[0] + 1.0e-30);
                if (at5 < 0.0 && db <= -5.0) at5 = i * 0.01;
                if (at25 < 0.0 && db <= -25.0) at25 = i * 0.01;
            }
            const double t60 = 3.0 * (at25 - at5);
            std::printf ("  %-8s set %.0f s: measured -60 dB time %.2f s\n", names[type], decay, t60);
            CHECK (at5 >= 0.0 && at25 > at5);
            // Damping shortens the highs and shimmer lengthens them, so the check is loose.
            CHECK (t60 > 0.4 * decay && t60 < 2.0 * decay);
        }
    }
    for (std::size_t a = 0; a < responses.size(); ++a)
        for (std::size_t b = a + 1; b < responses.size(); ++b)
            CHECK (responses[a] != responses[b]);
}

TEST_CASE (p18_reverb_is_stable_at_its_limits)
{
    for (int type = 0; type < numReverbTypes; ++type)
        for (double rate : { 44100.0, 192000.0 })
        {
            Reverb r;
            r.prepare (rate);
            ReverbSettings s;
            s.on = true; s.type = static_cast<ReverbType> (type); s.decaySeconds = 30.0f; s.mix = 1.0f;
            r.apply (s, true);
            Random rnd;
            rnd.seed (6);
            double worst = 0.0, last = 0.0, first = 0.0;
            bool finite = true;
            const int second = static_cast<int> (rate);
            for (int i = 0; i < 45 * second; ++i)
            {
                // 15 s of loud noise, then silence.
                float a = i < 15 * second ? static_cast<float> (0.5 * rnd.bipolar()) : 0.0f, b = a;
                r.process (a, b);
                finite = finite && std::isfinite (a) && std::isfinite (b);
                const double v = std::abs (static_cast<double> (a));
                worst = std::max (worst, v);
                if (i >= 16 * second && i < 17 * second) first = std::max (first, v);
                if (i >= 44 * second) last = std::max (last, v);
            }
            if (! (finite && worst < 20.0 && last < 0.5 * first))
                std::printf ("  type %d at %.0f: peak %.2f, tail %.4f then %.4f\n", type, rate, worst, first, last);
            CHECK (finite && worst < 20.0);
            CHECK (last < 0.5 * first);
        }
}

// Not a pass or fail: what each effect costs on this machine, for BENCHMARKS.md.
TEST_CASE (report_cost_of_the_effects)
{
    const auto cost = [] (const std::function<void (Patch&)>& change)
    {
        auto p = cleanPatch (Waveform::saw);
        p.layer[0].ladder.on = true;
        change (p);
        double best = 1.0e9;
        for (int go = 0; go < 3; ++go)
        {
            Rig rig (p);
            for (int n = 0; n < 8; ++n) rig.on (40 + 3 * n);
            rig.left.reserve (480000); rig.right.reserve (480000);
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < 375; ++i) rig.render (256);
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / 2.0 * 100.0);
        }
        return best;
    };
    const double base = cost ([] (Patch&) {});
    std::printf ("  8 voices at 48 kHz, 2x, %% of one core: nothing on %.1f\n", base);
    const std::pair<const char*, std::function<void (Patch&)>> rows[] = {
        { "valve saturation", [] (Patch& p) { p.layer[0].fx.saturation = SaturationType::valve; } },
        { "effect low-pass", [] (Patch& p) { p.layer[0].fx.lowPassOn = true; } },
        { "ring modulator", [] (Patch& p) { p.layer[0].fx.ringOn = true; } },
        { "phaser", [] (Patch& p) { p.layer[0].fx.phaserOn = true; } },
        { "delay", [] (Patch& p) { p.layer[0].fx.delayOn = true; } },
        { "delay with both cuts", [] (Patch& p) { auto& f = p.layer[0].fx; f.delayOn = true; f.delayLowCutHz = 200.0f; f.delayHighCutHz = 5000.0f; } },
        { "delay 2, LFO and cuts", [] (Patch& p) { auto& f = p.layer[0].fx; f.delay2On = true; f.delay2ModDepth = 0.5f; f.delay2LowCutHz = 200.0f; f.delay2HighCutHz = 5000.0f; f.delay2Duck = 0.5f; } },
        { "chorus", [] (Patch& p) { p.layer[0].fx.chorusOn = true; } },
        { "reverb, hall", [] (Patch& p) { p.reverb.on = true; p.reverb.type = ReverbType::hall; } },
        { "FM on three oscillators", [] (Patch& p) { for (int o = 0; o < 3; ++o) { p.layer[0].osc[o].level = 0.3f; p.layer[0].osc[o].fmFrom = (o + 1) % 3 + 1; p.layer[0].osc[o].fmAmount = 0.5f; } } } };
    for (const auto& [name, change] : rows)
        std::printf ("    + %-24s %+.2f\n", name, cost (change) - base);
}

int main() { return testing_::runAll(); }
