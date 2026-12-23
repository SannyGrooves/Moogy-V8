// Phase 1: F04 envelopes and LFOs, and the modulation engine (D020 to D022).
#include "TestHarness.h"
#include "TestUtil.h"

#include <functional>

using namespace testutil;
using namespace synth;

namespace
{
    bool onTime (double measuredSeconds, double expectedSeconds)     // D028
    {
        return std::abs (measuredSeconds - expectedSeconds) <= std::max (0.001, 0.02 * expectedSeconds);
    }

    // Renders a note with a patch built from the clean patch.
    std::vector<float> renderWith (const std::function<void (LayerSettings&)>& change, int note = 60,
                                   int velocity = 127, int wheel = 0, double seconds = 0.25, bool right = false)
    {
        auto patch = cleanPatch (Waveform::saw);
        change (patch.layer[0]);
        Rig rig (patch);
        if (wheel > 0)
        {
            rig.cc (1, wheel);
            rig.seconds (0.02);
            rig.left.clear();
            rig.right.clear();
        }
        rig.on (note, velocity);
        rig.seconds (seconds);
        return right ? rig.right : rig.left;
    }

    double difference (const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0)
    {
        double worst = 0.0;
        for (std::size_t i = from; i < std::min (a.size(), b.size()); ++i)
            worst = std::max (worst, std::abs (static_cast<double> (a[i]) - b[i]));
        return worst;
    }

    Route route (ModSource s, ModDest d, float depth, ModSource via = ModSource::none)
    {
        Route r;
        r.source = s;
        r.dest = d;
        r.depth = depth;
        r.via = via;
        return r;
    }
}

TEST_CASE (envelope_times_all_stages)
{
    double worstRelative = 0.0;
    for (double fs : { 88200.0, 96000.0, 384000.0 })
        for (double t : { 0.001, 0.01, 0.1, 1.0, 20.0 })
        {
            EnvelopeSettings s;
            s.delay = s.hold = s.attack = s.decay = s.release = static_cast<float> (t);
            s.sustain = 0.25f;
            EnvelopeRates rates;
            rates.set (s, fs);
            Envelope e;
            e.noteOn();
            const double sustain = 0.25;
            long n = 0;
            const auto run = [&] (const std::function<bool()>& done)
            {
                const long from = n;
                while (! done() && n < from + static_cast<long> (fs * 100))
                {
                    e.tick (rates, sustain);
                    ++n;
                }
                return static_cast<double> (n - from) / fs;
            };
            const auto check = [&] (double measured)
            {
                CHECK (onTime (measured, t));
                worstRelative = std::max (worstRelative, std::abs (measured - t) / t);
            };
            check (run ([&] { return e.stage() != Envelope::Stage::delay; }) - 1.0 / fs);
            check (run ([&] { return e.value() >= 0.99; }));
            run ([&] { return e.stage() == Envelope::Stage::hold; });
            check (run ([&] { return e.stage() != Envelope::Stage::hold; }) - 1.0 / fs);
            check (run ([&] { return std::abs (e.value() - sustain) <= 0.001 * (1.0 - sustain); }) + 1.0 / fs);
            run ([&] { return e.stage() == Envelope::Stage::sustain; });
            CHECK (e.value() == sustain);
            e.noteOff();
            check (run ([&] { return e.value() <= 0.001 * sustain; }));
            const double rest = run ([&] { return e.isIdle(); });
            CHECK (e.value() == 0.0);
            CHECK (rest < 0.5 * t + 0.001);       // snaps at -80 dB, about 1.33 x the set time
        }
    std::printf ("  worst envelope timing error: %.2f%% of the set time (limit: larger of 2%% or 1 ms)\n", 100.0 * worstRelative);
}

TEST_CASE (envelope_retrigger_and_early_release_start_from_the_current_level)
{
    EnvelopeSettings s;
    s.attack = 0.1f;
    s.release = 0.1f;
    EnvelopeRates r;
    r.set (s, 96000.0);
    Envelope e;
    e.noteOn();
    for (int i = 0; i < 3000; ++i)
        e.tick (r, 0.7);
    const double mid = e.value();
    CHECK (mid > 0.1 && mid < 0.9);
    e.noteOff();
    CHECK (std::abs (e.tick (r, 0.7) - mid) < 0.001);
    for (int i = 0; i < 1000; ++i)
        e.tick (r, 0.7);
    const double falling = e.value();
    e.noteOn();
    CHECK (std::abs (e.tick (r, 0.7) - falling) < 0.001);
}

TEST_CASE (lfo_shapes)
{
    Lfo l;
    l.reset (1);
    const auto at = [&l] (LfoWave w, double phase)
    {
        l.restart();
        l.advance (phase);
        return l.value (w);
    };
    CHECK (std::abs (at (LfoWave::sine, 0.25) - 1.0) < 1.0e-9);
    CHECK (std::abs (at (LfoWave::triangle, 0.0)) < 1.0e-9);
    CHECK (std::abs (at (LfoWave::triangle, 0.25) - 1.0) < 1.0e-9);
    CHECK (std::abs (at (LfoWave::triangle, 0.75) + 1.0) < 1.0e-9);
    CHECK (at (LfoWave::saw, 0.1) > at (LfoWave::saw, 0.9));       // saw falls
    CHECK (at (LfoWave::ramp, 0.1) < at (LfoWave::ramp, 0.9));     // ramp rises
    CHECK (at (LfoWave::square, 0.25) == 1.0 && at (LfoWave::square, 0.75) == -1.0);
    l.restart();
    const double first = l.value (LfoWave::sampleAndHold);
    l.advance (0.5);
    CHECK (l.value (LfoWave::sampleAndHold) == first);
    l.advance (0.6);
    CHECK (l.value (LfoWave::sampleAndHold) != first);
}

TEST_CASE (lfo_sync_lengths_and_tempo_limits)
{
    CHECK (numSyncDivisions == 20);
    CHECK (std::abs (syncedLfoHz (0, 120.0) - 120.0 / 60.0 / 32.0) < 1.0e-12);   // 8 bars
    CHECK (std::abs (syncedLfoHz (3, 120.0) - 0.5) < 1.0e-12);                   // 1 bar
    CHECK (std::abs (syncedLfoHz (5, 120.0) - 2.0) < 1.0e-12);                   // 1/4
    CHECK (std::abs (syncedLfoHz (9, 120.0) - 32.0) < 1.0e-12);                  // 1/64
    CHECK (std::abs (syncedLfoHz (11, 120.0) - 2.0 / 1.5) < 1.0e-12);            // dotted 1/4
    CHECK (std::abs (syncedLfoHz (16, 120.0) - 3.0) < 1.0e-12);                  // triplet 1/4
    CHECK (syncedLfoHz (5, 5000.0) == 5.0);
    CHECK (std::abs (syncedLfoHz (5, 1.0) - 20.0 / 60.0) < 1.0e-12);
}

// A synced square LFO on amp level must switch every half beat, at the tempo given.
TEST_CASE (synced_lfo_follows_tempo_in_the_engine)
{
    for (double tempo : { 60.0, 120.0, 200.0 })
    {
        auto patch = cleanPatch (Waveform::saw);
        auto& l = patch.layer[0];
        l.lfo[0].wave = LfoWave::square;
        l.lfo[0].sync = true;
        l.lfo[0].division = 5;
        l.routes[0] = route (ModSource::lfo1, ModDest::ampLevel, 1.0f);
        Rig rig (patch);
        rig.engine->setTempo (tempo);
        rig.engine->setTempo (std::nan (""));       // ignored
        rig.on (69);
        rig.seconds (4.0);
        std::vector<std::size_t> starts;
        const std::size_t block = 480;
        bool wasLoud = false;
        for (std::size_t i = 0; i + block < rig.left.size(); i += block / 4)
        {
            const bool loud = rms (rig.left, i, i + block) > 0.05;
            if (loud && ! wasLoud)
                starts.push_back (i);
            wasLoud = loud;
        }
        CHECK (starts.size() >= 3);
        if (starts.size() >= 3)
        {
            const double period = static_cast<double> (starts.back() - starts[1]) / static_cast<double> (starts.size() - 2) / 48000.0;
            CHECK (std::abs (period - 60.0 / tempo) < 0.01);
        }
    }
}

// Velocity is 1.0 at 127 and does not move, so a velocity route must equal a static setting.
TEST_CASE (full_depth_ranges_match_static_settings)
{
    const auto base = [] (LayerSettings& l)
    {
        l.osc[0].wave = Waveform::pulse;
        l.osc[0].level = 0.4f;
    };
    struct Item { const char* name; ModDest dest; float depth; std::function<void (LayerSettings&)> before, after; };
    const auto none = [] (LayerSettings&) {};
    const std::vector<Item> items {
        { "level", ModDest::osc1Level, 0.2f, none, [] (LayerSettings& l) { l.osc[0].level = 0.6f; } },
        { "width", ModDest::osc1Width, 0.4f, none, [] (LayerSettings& l) { l.osc[0].width = 0.5f + 0.45f * 0.4f; } },
        { "shape", ModDest::osc1Shape, 0.6f, [] (LayerSettings& l) { l.osc[0].wave = Waveform::triangle; },
          [] (LayerSettings& l) { l.osc[0].wave = Waveform::triangle; l.osc[0].shape = 0.6f; } },
        { "noise", ModDest::noiseLevel, 0.3f, none, [] (LayerSettings& l) { l.noiseLevel = 0.3f; } },
        { "drive", ModDest::mixerDrive, 0.5f, none, [] (LayerSettings& l) { l.drive = 0.5f; } },
        { "svf cutoff", ModDest::svfCutoff, 0.2f, [] (LayerSettings& l) { l.svf.on = true; l.svf.cutoffHz = 400.0f; },
          [] (LayerSettings& l) { l.svf.on = true; l.svf.cutoffHz = 800.0f; } },
        { "ladder cutoff", ModDest::ladderCutoff, -0.4f, [] (LayerSettings& l) { l.ladder.on = true; l.ladder.cutoffHz = 3200.0f; },
          [] (LayerSettings& l) { l.ladder.on = true; l.ladder.cutoffHz = 800.0f; } },
        { "svf resonance", ModDest::svfResonance, 0.5f, [] (LayerSettings& l) { l.svf.on = true; l.svf.cutoffHz = 900.0f; },
          [] (LayerSettings& l) { l.svf.on = true; l.svf.cutoffHz = 900.0f; l.svf.resonance = 0.5f; } },
        { "ladder resonance", ModDest::ladderResonance, 0.7f, [] (LayerSettings& l) { l.ladder.on = true; l.ladder.cutoffHz = 900.0f; },
          [] (LayerSettings& l) { l.ladder.on = true; l.ladder.cutoffHz = 900.0f; l.ladder.resonance = 0.7f; } },
    };
    for (const auto& item : items)
    {
        const auto routed = renderWith ([&] (LayerSettings& l) { base (l); item.before (l); l.routes[0] = route (ModSource::velocity, item.dest, item.depth); });
        const auto fixed = renderWith ([&] (LayerSettings& l) { base (l); item.after (l); });
        const double d = difference (routed, fixed);
        if (d > 1.0e-4)
            std::printf ("  %s differs by %g\n", item.name, d);
        CHECK (d <= 1.0e-4);
        CHECK (peak (fixed, 0, fixed.size()) > 0.001);
        CHECK (difference (renderWith ([&] (LayerSettings& l) { base (l); item.before (l); }), fixed) > 0.001);  // the test can tell
    }
}

TEST_CASE (envelope2_amount_and_key_tracking)
{
    const auto withEnvelope = renderWith ([] (LayerSettings& l)
    {
        l.svf.on = true;
        l.svf.cutoffHz = 400.0f;
        l.svf.envelopeAmount = 0.2f;
    }, 60, 127, 0, 0.5);
    const auto fixed = renderWith ([] (LayerSettings& l) { l.svf.on = true; l.svf.cutoffHz = 800.0f; }, 60, 127, 0, 0.5);
    CHECK (difference (withEnvelope, fixed, 4800) <= 1.0e-4);

    const auto tracked = renderWith ([] (LayerSettings& l) { l.ladder.on = true; l.ladder.cutoffHz = 400.0f; l.ladder.keyTracking = 1.0f; }, 72);
    const auto doubled = renderWith ([] (LayerSettings& l) { l.ladder.on = true; l.ladder.cutoffHz = 800.0f; }, 72);
    CHECK (difference (tracked, doubled) <= 1.0e-4);
}

TEST_CASE (pitch_range_second_controller_and_summing)
{
    const auto pitchOf = [] (const std::function<void (LayerSettings&)>& change, int wheel = 0, int velocity = 127, int note = 48)
    {
        const auto y = renderWith (change, note, velocity, wheel, 1.0);
        return frequencyOf (y, 2400, y.size(), 48000.0);
    };
    const double a = pitchOf ([] (LayerSettings& l) { l.routes[0] = route (ModSource::velocity, ModDest::osc1Pitch, 1.0f); });
    CHECK (std::abs (cents (a, noteHz (72))) < 1.0);

    // One-sided second controller: wheel 127 = full depth, 0 = nothing.
    const auto viaWheel = [] (LayerSettings& l) { l.routes[3] = route (ModSource::velocity, ModDest::osc1Pitch, 0.5f, ModSource::modWheel); };
    CHECK (std::abs (cents (pitchOf (viaWheel, 127), noteHz (60))) < 1.0);
    CHECK (std::abs (cents (pitchOf (viaWheel, 0), noteHz (48))) < 1.0);

    // Two-sided second controller: key is (note - 60) / 60, mapped as (v + 1) / 2.
    const double b = pitchOf ([] (LayerSettings& l) { l.routes[0] = route (ModSource::velocity, ModDest::osc1Pitch, 1.0f, ModSource::key); }, 0, 127, 48);
    CHECK (std::abs (cents (b, noteHz (48 + 24.0 * (1.0 + (-12.0 / 60.0)) / 2.0))) < 1.0);

    const double c = pitchOf ([] (LayerSettings& l)
    {
        l.routes[0] = route (ModSource::velocity, ModDest::osc1Pitch, 1.0f);
        l.routes[63] = route (ModSource::velocity, ModDest::osc1Pitch, -0.5f);
    });
    CHECK (std::abs (cents (c, noteHz (60))) < 1.0);
}

TEST_CASE (pan_law_amp_modulation_and_velocity_sensitivity)
{
    const auto centre = renderWith ([] (LayerSettings&) {});
    const auto hardRightL = renderWith ([] (LayerSettings& l) { l.routes[0] = route (ModSource::velocity, ModDest::pan, 1.0f); });
    const auto hardRightR = renderWith ([] (LayerSettings& l) { l.routes[0] = route (ModSource::velocity, ModDest::pan, 1.0f); }, 60, 127, 0, 0.25, true);
    CHECK (peak (hardRightL, 0, hardRightL.size()) < 1.0e-6);
    CHECK (difference (hardRightR, centre) < 1.0e-6);          // the near side keeps gain 1

    const auto muted = renderWith ([] (LayerSettings& l) { l.routes[0] = route (ModSource::velocity, ModDest::ampLevel, -1.0f); });
    CHECK (peak (muted, 0, muted.size()) < 1.0e-6);
    const auto doubled = renderWith ([] (LayerSettings& l) { l.routes[0] = route (ModSource::velocity, ModDest::ampLevel, 1.0f); });
    CHECK (std::abs (rms (doubled, 4800, 12000) / rms (centre, 4800, 12000) - 2.0) < 0.001);

    // level = 1 - s (1 - velocity / 127)
    for (float s : { 0.0f, 0.5f, 1.0f })
    {
        const auto soft = renderWith ([s] (LayerSettings& l) { l.velocitySensitivity = s; }, 60, 32);
        const auto loud = renderWith ([s] (LayerSettings& l) { l.velocitySensitivity = s; }, 60, 127);
        CHECK (std::abs (rms (soft, 4800, 12000) / rms (loud, 4800, 12000) - (1.0 - s * (1.0 - 32.0 / 127.0))) < 0.001);
    }
}

TEST_CASE (every_source_reaches_the_audio)
{
    for (int s = 1; s < numModSources; ++s)
    {
        const auto source = static_cast<ModSource> (s);
        auto patch = cleanPatch (Waveform::saw);
        patch.layer[0].routes[0] = route (source, ModDest::osc1Pitch, 0.5f);
        patch.layer[0].env[2].sustain = 0.5f;
        auto plain = cleanPatch (Waveform::saw);
        patch.padX = plain.padX = 0.8f;                      // does nothing without a route
        patch.padY = plain.padY = -0.7f;
        std::vector<float> out[2];
        for (int k = 0; k < 2; ++k)
        {
            Rig rig (k == 0 ? patch : plain);
            rig.on (72, 90);
            rig.cc (1, 100);
            rig.midi (0xE0, 0, 100);
            rig.midi (0xD0, 100, 0);
            rig.midi (0xA0, 72, 100);
            rig.seconds (0.3);
            out[k] = rig.left;
        }
        CHECK (difference (out[0], out[1]) > 0.01);
    }
}

TEST_CASE (every_destination_reaches_the_audio)
{
    for (int d = 1; d < numModDests; ++d)
    {
        const auto dest = static_cast<ModDest> (d);
        const auto setUp = [dest, d] (LayerSettings& l)
        {
            for (auto& o : l.osc)
                o.level = 0.3f;
            l.osc[0].wave = Waveform::triangle;
            l.osc[1].wave = Waveform::triangle;
            l.osc[2].wave = Waveform::triangle;
            if (dest >= ModDest::osc1Width && dest <= ModDest::osc3Width)
                l.osc[static_cast<std::size_t> (d - static_cast<int> (ModDest::osc1Width))].wave = Waveform::pulse;
            l.svf.on = l.ladder.on = true;
            l.svf.cutoffHz = 900.0f;
            l.ladder.cutoffHz = 1500.0f;
            // F11, F12: position needs a wave with differing frames; FM needs a source.
            static const auto twoFrames = []
            {
                WaveData w = sineWave();
                for (int i = 0; i < waveFrameSize; ++i)
                    w.samples.push_back (static_cast<std::int16_t> (i < waveFrameSize / 2 ? 30000 : -30000));
                return WaveTable::build (w);
            }();
            if (dest >= ModDest::osc1Position && dest <= ModDest::osc3Position)
            {
                auto& o = l.osc[static_cast<std::size_t> (d - static_cast<int> (ModDest::osc1Position))];
                o.source = OscSource::wavetable;
                o.table = twoFrames.get();
            }
            if (dest >= ModDest::osc1Fm && dest <= ModDest::osc3Fm)
            {
                const int o = d - static_cast<int> (ModDest::osc1Fm);
                l.osc[static_cast<std::size_t> (o)].fmFrom = o == 0 ? 2 : 1;
            }
            if (dest >= ModDest::lfo1Rate && dest <= ModDest::lfo4Rate)      // make the LFO audible
                l.routes[1] = route (static_cast<ModSource> (static_cast<int> (ModSource::lfo1) + d - static_cast<int> (ModDest::lfo1Rate)),
                                     ModDest::ampLevel, 0.8f);
        };
        const auto routed = renderWith ([&] (LayerSettings& l) { setUp (l); l.routes[0] = route (ModSource::velocity, dest, 0.5f); }, 60, 127, 0, 0.4);
        const auto plain = renderWith (setUp, 60, 127, 0, 0.4);
        const bool audible = difference (routed, plain) > 0.0005;
        if (! audible)
            std::printf ("  destination %d had no effect\n", d);
        CHECK (audible);
    }
}

TEST_CASE (lfo_feedback_uses_the_previous_sample_and_stays_finite)
{
    auto patch = cleanPatch (Waveform::saw);
    auto& l = patch.layer[0];
    for (int i = 0; i < numLfos; ++i)
    {
        l.lfo[static_cast<std::size_t> (i)].rateHz = 1000.0f;
        l.routes[static_cast<std::size_t> (i)] = route (static_cast<ModSource> (static_cast<int> (ModSource::lfo1) + (i + 1) % numLfos),
                                                        static_cast<ModDest> (static_cast<int> (ModDest::lfo1Rate) + i), 1.0f);
        l.routes[static_cast<std::size_t> (i + 4)] = route (static_cast<ModSource> (static_cast<int> (ModSource::lfo1) + i), ModDest::osc1Pitch, 1.0f);
    }
    Rig rig (patch);
    rig.on (60);
    rig.seconds (2.0);
    for (float v : rig.left)
        CHECK (std::isfinite (v));
}

TEST_CASE (route_changes_do_not_click)
{
    auto patch = cleanPatch (Waveform::triangle);
    Rig rig (patch);
    rig.on (45, 127);
    rig.seconds (0.3);
    const double steady = maxStep (rig.left, 4800, rig.left.size());
    const double level = peak (rig.left, 4800, rig.left.size());
    auto louder = patch;
    louder.layer[0].routes[0] = route (ModSource::velocity, ModDest::ampLevel, 1.0f);
    auto moved = patch;
    moved.layer[0].routes[0] = route (ModSource::velocity, ModDest::pan, 0.5f);     // same slot, new target
    for (const auto* next : { &louder, &moved, &patch })
    {
        const auto at = rig.left.size();
        rig.set (*next);
        rig.seconds (0.1);
        // At most the doubled signal's own step plus the slope of the 5 ms (240 sample) ramp.
        // An unsmoothed change would step by about the whole signal peak.
        const double bound = 2.0 * steady + 1.2 * level / 240.0;
        CHECK (maxStep (rig.left, at, rig.left.size()) <= bound);
        CHECK (bound < 0.05 * level);
    }
}

// Automation sends a new patch every block. A route change must still complete.
TEST_CASE (route_change_completes_while_patches_keep_arriving)
{
    auto patch = cleanPatch (Waveform::saw);
    patch.layer[0].routes[0] = route (ModSource::velocity, ModDest::osc2Pitch, 0.5f);
    Rig rig (patch);
    rig.on (48, 127);
    rig.seconds (0.1);
    auto next = patch;
    next.layer[0].routes[0] = route (ModSource::velocity, ModDest::osc1Pitch, 0.5f);    // +12 semitones
    for (int block = 0; block < 750; ++block)                                           // 1 s of 64-sample blocks
    {
        next.layer[0].noiseLevel = block % 2 == 0 ? 0.0f : 1.0e-7f;                     // something always changes
        rig.set (next);
        rig.render (64);
    }
    const auto from = rig.left.size() - 24000;
    CHECK (std::abs (cents (frequencyOf (rig.left, from, rig.left.size(), 48000.0), noteHz (60))) < 2.0);
}

// Routes to LFO rates are processed separately from the others (they use the previous
// sample's sources), so their depth changes during a note need a check of their own.
TEST_CASE (lfo_rate_depth_changes_take_effect_during_a_note)
{
    auto patch = cleanPatch (Waveform::saw);
    patch.layer[0].lfo[0].wave = LfoWave::square;
    patch.layer[0].lfo[0].rateHz = 4.0f;
    patch.layer[0].routes[0] = route (ModSource::lfo1, ModDest::ampLevel, -1.0f);      // gates the note
    Rig rig (patch);
    rig.on (84, 127);

    // Counts how often the note comes back from silence, in 5 ms windows over 2 s.
    const auto gatesInTwoSeconds = [&rig]
    {
        rig.seconds (0.1);                                      // let the 5 ms ramp finish
        const auto from = rig.seconds (2.0);
        int gates = 0;
        bool wasLoud = peak (rig.left, from, from + 240) > 0.02;
        for (auto at = from; at + 240 <= rig.left.size(); at += 240)
        {
            const bool loud = peak (rig.left, at, at + 240) > 0.02;
            gates += (loud && ! wasLoud) ? 1 : 0;
            wasLoud = loud;
        }
        return gates;
    };

    const int before = gatesInTwoSeconds();
    auto faster = patch;
    faster.layer[0].routes[1] = route (ModSource::velocity, ModDest::lfo1Rate, 0.2f);   // +1 octave
    rig.set (faster);
    const int during = gatesInTwoSeconds();
    rig.set (patch);                                                                    // depth removed
    const int after = gatesInTwoSeconds();
    std::printf ("  gates in 2 s: %d before, %d with the route, %d after removing it\n", before, during, after);
    CHECK (before >= 7 && before <= 9);
    CHECK (during >= 15 && during <= 17);
    CHECK (after >= 7 && after <= 9);
}

TEST_CASE (control_changes_use_a_5ms_ramp)
{
    auto patch = cleanPatch (Waveform::saw);
    Rig rig (patch);
    rig.on (69, 127);
    rig.seconds (0.2);
    const double before = peak (rig.left, rig.left.size() - 960, rig.left.size());
    patch.layer[0].osc[0].level = 0.0f;
    // The output multiband's 5 ms lookahead delays what comes out (240 samples at 48 kHz).
    const auto at = rig.left.size() + static_cast<std::size_t> (synth::MultibandLimiter::lookaheadSamples (48000.0));
    rig.set (patch);
    rig.seconds (0.1);
    CHECK (peak (rig.left, at, at + 96) > 0.5 * before);                          // not instant
    CHECK (peak (rig.left, at + 288, at + 480) < 0.7 * before);
    CHECK (peak (rig.left, at + 480, rig.left.size()) < 1.0e-6);
}

int main() { return testing_::runAll(); }
