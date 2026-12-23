// Phase 1: F05 voice modes, MIDI (D110), allocation (D023) and patch handoff (D014).
#include "TestHarness.h"
#include "TestUtil.h"

#include <array>
#include <atomic>
#include <set>
#include <thread>

using namespace testutil;
using namespace synth;

namespace
{
    std::set<int> activeNotes (const SynthEngine& e)
    {
        std::set<int> notes;
        for (int i = 0; i < SynthEngine::totalVoices; ++i)
            if (e.voice (i).state == Voice::State::active)
                notes.insert (e.voice (i).note);
        return notes;
    }

    const Voice* onlyVoice (const SynthEngine& e)
    {
        const Voice* found = nullptr;
        for (int i = 0; i < SynthEngine::totalVoices; ++i)
            if (e.voice (i).state == Voice::State::active)
            {
                if (found != nullptr)
                    return nullptr;
                found = &e.voice (i);
            }
        return found;
    }

    int layerVoices (const SynthEngine& e, int layer)
    {
        int n = 0;
        for (int i = 0; i < SynthEngine::totalVoices; ++i)
            n += e.voice (i).state == Voice::State::active && e.voice (i).layer == layer ? 1 : 0;
        return n;
    }

    Patch decaying (VoiceMode mode)            // reaches sustain 0.5 quickly, so a retrigger is visible
    {
        auto p = cleanPatch();
        p.layer[0].mode = mode;
        p.layer[0].env[0].attack = 0.001f;
        p.layer[0].env[0].decay = 0.05f;
        p.layer[0].env[0].sustain = 0.5f;
        return p;
    }
}

TEST_CASE (voices_are_shared_between_layers_as_defined)
{
    auto p = cleanPatch();
    for (auto& l : p.layer)
    {
        l = p.layer[0];
        l.unison = 8;
    }
    struct Case { int pool, a, b, c; };
    for (const Case c : { Case { 8, 3, 3, 2 }, Case { 16, 6, 5, 5 }, Case { 32, 8, 8, 8 } })
    {
        p.voicePool = c.pool;
        Rig rig (p);
        rig.on (60);
        CHECK (layerVoices (*rig.engine, 0) == c.a);
        CHECK (layerVoices (*rig.engine, 1) == c.b);
        CHECK (layerVoices (*rig.engine, 2) == c.c);
        rig.on (64);
        CHECK (rig.engine->activeVoiceCount() <= c.pool);
        CHECK (rig.engine->activeVoiceCount (0, 64) > 0 && rig.engine->activeVoiceCount (1, 64) > 0 && rig.engine->activeVoiceCount (2, 64) > 0);
    }
}

TEST_CASE (stealing_order_is_releasing_then_pedal_then_held_oldest_first)
{
    auto p = cleanPatch();
    p.voicePool = 8;
    p.layer[0].env[0].release = 10.0f;
    Rig rig (p);
    for (int n = 60; n < 68; ++n)
    {
        rig.on (n);
        rig.render (64);
    }
    rig.off (63);                 // releasing
    rig.render (64);
    rig.off (62);                 // releasing, but later than 63
    rig.pedal (true);
    rig.off (66);                 // pedal-held first
    rig.off (65);                 // pedal-held second
    const int expectedVictims[] = { 63, 62, 66, 65, 60, 61 };
    int next = 80;
    for (int victim : expectedVictims)
    {
        const auto before = activeNotes (*rig.engine);
        CHECK (before.count (victim) == 1);
        rig.on (next);
        const auto after = activeNotes (*rig.engine);
        CHECK (after.count (victim) == 0);
        CHECK (after.count (next) == 1);
        CHECK (rig.engine->activeVoiceCount() == 8);
        rig.render (64);
        ++next;
    }
}

TEST_CASE (a_whole_unison_group_is_stolen)
{
    auto p = cleanPatch();
    p.voicePool = 8;
    p.layer[0].unison = 3;
    Rig rig (p);
    rig.on (60);
    rig.on (62);
    rig.render (100);
    rig.on (64);
    CHECK (rig.engine->activeVoiceCount (0, 60) == 0);
    CHECK (rig.engine->activeVoiceCount (0, 62) == 3 && rig.engine->activeVoiceCount (0, 64) == 3);
    CHECK (rig.engine->fadingVoiceCount() == 3);
    rig.seconds (0.0035);
    CHECK (rig.engine->fadingVoiceCount() == 0);
}

TEST_CASE (poly_repeat_reuses_the_group_without_dropping_level)
{
    auto p = decaying (VoiceMode::poly);
    p.layer[0].unison = 2;
    p.layer[0].env[0].release = 2.0f;
    Rig rig (p);
    rig.on (60);
    rig.seconds (0.1);
    rig.off (60);
    rig.seconds (0.1);
    CHECK (rig.engine->activeVoiceCount() == 2);
    double level = 0.0;
    for (int i = 0; i < SynthEngine::totalVoices; ++i)
        if (rig.engine->voice (i).state == Voice::State::active)
            level = rig.engine->voice (i).envelopeLevel (0);
    rig.on (60);
    CHECK (rig.engine->activeVoiceCount() == 2 && rig.engine->fadingVoiceCount() == 0);
    rig.render (1);
    for (int i = 0; i < SynthEngine::totalVoices; ++i)
        if (rig.engine->voice (i).state == Voice::State::active)
            CHECK (rig.engine->voice (i).envelopeLevel (0) >= level);
}

TEST_CASE (mono_is_last_note_priority_and_does_not_retrigger_on_return)
{
    Rig rig (decaying (VoiceMode::mono));
    auto& e = *rig.engine;
    rig.on (60);
    rig.seconds (0.1);
    rig.on (64);
    rig.seconds (0.002);
    CHECK (onlyVoice (e) != nullptr && onlyVoice (e)->note == 64);
    CHECK (onlyVoice (e)->envelopeLevel (0) > 0.9);               // retriggered
    rig.on (67);
    rig.seconds (0.1);
    rig.off (64);                                                 // not the sounding note
    CHECK (onlyVoice (e)->note == 67);
    rig.off (67);
    CHECK (onlyVoice (e)->note == 60);
    rig.seconds (0.002);
    CHECK (std::abs (onlyVoice (e)->envelopeLevel (0) - 0.5) < 1.0e-6);   // no retrigger
    rig.off (60);
    rig.seconds (1.0);
    CHECK (e.activeVoiceCount() == 0);
}

TEST_CASE (legato_retriggers_only_separate_notes)
{
    Rig rig (decaying (VoiceMode::legato));
    auto& e = *rig.engine;
    rig.on (60);
    rig.seconds (0.1);
    rig.on (64);
    rig.seconds (0.002);
    CHECK (onlyVoice (e)->note == 64 && std::abs (onlyVoice (e)->envelopeLevel (0) - 0.5) < 1.0e-6);
    rig.off (60);
    rig.off (64);
    rig.seconds (0.01);
    rig.on (67);
    rig.seconds (0.002);
    CHECK (onlyVoice (e)->envelopeLevel (0) > 0.9);

    rig.seconds (0.1);
    rig.pedal (true);
    rig.off (67);
    rig.on (69);                                                  // no key down: a separate note
    rig.seconds (0.002);
    CHECK (onlyVoice (e)->envelopeLevel (0) > 0.9);
}

TEST_CASE (glide_takes_a_constant_time_linear_in_semitones)
{
    auto p = cleanPatch();
    p.layer[0].glideSeconds = 1.0f;
    p.layer[0].env[0].release = 0.001f;
    for (int distance : { 12, 48 })
    {
        Rig rig (p);
        rig.on (36);
        rig.seconds (0.01);
        CHECK (onlyVoice (*rig.engine)->currentPitch() == 36.0);  // nothing to glide from
        rig.off (36);
        rig.seconds (0.05);
        rig.on (36 + distance);                                   // poly: from the last played note
        rig.seconds (0.5);
        CHECK (std::abs (onlyVoice (*rig.engine)->currentPitch() - (36 + distance / 2.0)) < 0.01);
        rig.seconds (0.501);
        CHECK (onlyVoice (*rig.engine)->currentPitch() == 36.0 + distance);
    }

    p.layer[0].mode = VoiceMode::mono;
    Rig mono (p);
    mono.on (48);
    mono.seconds (0.01);
    mono.on (60);
    mono.seconds (0.5);                                           // now at 54
    mono.on (66);                                                 // continues from the current pitch
    mono.seconds (0.5);
    CHECK (std::abs (onlyVoice (*mono.engine)->currentPitch() - 60.0) < 0.01);

    p.layer[0].mode = VoiceMode::legato;
    Rig legato (p);
    legato.on (48);
    legato.seconds (0.01);
    legato.off (48);
    legato.seconds (0.05);
    legato.on (60);                                               // separate: no glide
    legato.seconds (0.01);
    CHECK (onlyVoice (*legato.engine)->currentPitch() == 60.0);
    legato.on (72);                                               // overlapped: glides
    legato.seconds (0.5);
    CHECK (std::abs (onlyVoice (*legato.engine)->currentPitch() - 66.0) < 0.01);
}

TEST_CASE (sustain_pedal_and_channel_mode_messages)
{
    auto p = cleanPatch();
    p.layer[0].env[0].release = 0.01f;
    Rig rig (p);
    auto& e = *rig.engine;
    rig.cc (64, 64);
    rig.on (60);
    rig.off (60);
    rig.seconds (0.2);
    CHECK (e.activeVoiceCount() == 1);
    rig.cc (64, 63);
    rig.seconds (0.2);
    CHECK (e.activeVoiceCount() == 0);

    rig.pedal (true);
    rig.on (62);
    rig.cc (123, 0);                       // all notes off respects the pedal
    rig.seconds (0.2);
    CHECK (e.activeVoiceCount() == 1);
    rig.cc (121, 0);                       // reset all controllers lifts the pedal
    rig.seconds (0.2);
    CHECK (e.activeVoiceCount() == 0);

    rig.pedal (true);
    rig.on (64);
    rig.on (65);
    rig.cc (120, 0);                       // all sound off ignores the pedal
    CHECK (e.activeVoiceCount() == 0 && e.fadingVoiceCount() == 2);
    rig.seconds (0.0035);
    CHECK (e.fadingVoiceCount() == 0);
    rig.pedal (false);

    rig.on (70, 100);
    rig.midi (0x90, 70, 0);                // velocity 0 is a note-off
    rig.seconds (0.2);
    CHECK (e.activeVoiceCount() == 0);

    for (int cc = 124; cc <= 127; ++cc)
    {
        rig.on (71);
        rig.cc (cc, 0);
        rig.seconds (0.2);
        CHECK (e.activeVoiceCount() == 0);
    }
}

TEST_CASE (pitch_bend_is_14_bit_over_the_set_range)
{
    for (float range : { 0.0f, 2.0f, 24.0f })
    {
        auto p = cleanPatch();
        p.bendRange = range;
        struct Case { int lsb, msb; double semitones; };
        for (const Case c : { Case { 0, 0, -1.0 }, Case { 0, 64, 0.0 }, Case { 127, 127, 1.0 }, Case { 0, 96, 4096.0 / 8191.0 } })
        {
            Rig rig (p);
            rig.midi (0xE0, c.lsb, c.msb);
            rig.on (60);
            rig.seconds (0.05);
            const auto from = rig.left.size();
            rig.seconds (1.0);
            CHECK (std::abs (cents (frequencyOf (rig.left, from, rig.left.size(), 48000.0), noteHz (60 + c.semitones * range))) < 1.0);
        }
    }
    Rig rig (cleanPatch());                // reset all controllers restores the centre
    rig.midi (0xE0, 127, 127);
    rig.cc (121, 0);
    rig.on (60);
    rig.seconds (0.05);
    const auto from = rig.left.size();
    rig.seconds (1.0);
    CHECK (std::abs (cents (frequencyOf (rig.left, from, rig.left.size(), 48000.0), noteHz (60))) < 1.0);
}

TEST_CASE (poly_pressure_affects_only_its_note)
{
    auto p = cleanPatch();
    p.layer[0].routes[0].source = ModSource::polyPressure;
    p.layer[0].routes[0].dest = ModDest::ampLevel;
    p.layer[0].routes[0].depth = -1.0f;
    Rig rig (p);
    rig.on (60);
    rig.on (64);
    rig.midi (0xA0, 60, 127);
    rig.seconds (0.05);
    for (int i = 0; i < SynthEngine::totalVoices; ++i)
        if (rig.engine->voice (i).state == Voice::State::active)
            CHECK (rig.engine->voice (i).note == 60 ? true : rig.engine->voice (i).loudness() > 0.9);
    Rig alone (p);
    alone.on (60);
    alone.midi (0xA0, 60, 127);
    alone.seconds (0.05);
    CHECK (peak (alone.left, 960, alone.left.size()) < 1.0e-4);
}

TEST_CASE (unison_gain_and_detune)
{
    auto p = cleanPatch();
    p.layer[0].unison = 4;
    Rig rig (p);
    rig.on (60);
    rig.seconds (0.1);
    for (int i = 0; i < SynthEngine::totalVoices; ++i)
        if (rig.engine->voice (i).state == Voice::State::active)
            CHECK (std::abs (rig.engine->voice (i).loudness() - 0.5) < 1.0e-6);

    p.layer[0].unison = 2;
    p.layer[0].detuneCents = 100.0f;
    Rig two (p);
    two.on (81);
    two.seconds (2.0);
    const auto magnitude = [&two] (double hz)
    {
        std::complex<double> sum = 0.0;
        for (std::size_t n = 4800; n < two.left.size(); ++n)
        {
            const double window = 0.5 - 0.5 * std::cos (2.0 * pi * static_cast<double> (n - 4800) / static_cast<double> (two.left.size() - 4800));
            sum += std::polar (window * two.left[n], -2.0 * pi * hz * static_cast<double> (n) / 48000.0);
        }
        return std::abs (sum);
    };
    CHECK (magnitude (noteHz (82)) > 100.0 * magnitude (noteHz (81)));
    CHECK (magnitude (noteHz (80)) > 100.0 * magnitude (noteHz (81)));
}

// Random playing across pools, layers, unison and modes: limits hold and nothing sticks.
TEST_CASE (pool_limits_and_no_stuck_notes_under_random_playing)
{
    Random r;
    r.seed (2026);
    const auto pick = [&r] (int n) { return static_cast<int> (r.next() % static_cast<std::uint64_t> (n)); };
    int runs = 0;
    bool limits = true, silent = true;
    for (int pool : { 8, 16, 32 })
        for (int layerCount : { 1, 3 })
            for (int unison = 1; unison <= 8; ++unison)
                for (int mode = 0; mode < 3; ++mode, ++runs)
                {
                    auto p = cleanPatch();
                    p.voicePool = pool;
                    p.layer[0].env[0].release = 0.005f;
                    p.layer[0].unison = unison;
                    p.layer[0].mode = static_cast<VoiceMode> (mode);
                    p.layer[0].glideSeconds = 0.01f * static_cast<float> (pick (3));
                    for (int l = 1; l < layerCount; ++l)
                    {
                        p.layer[static_cast<std::size_t> (l)] = p.layer[0];
                        p.layer[static_cast<std::size_t> (l)].mode = static_cast<VoiceMode> ((mode + l) % 3);
                    }
                    Rig rig (p);
                    std::array<bool, 128> down {};
                    int currentPool = pool;
                    for (int step = 0; step < 250; ++step)
                    {
                        const int what = pick (100);
                        const int note = 48 + pick (24);
                        if (what < 40) { rig.on (note, 1 + pick (127)); down[static_cast<std::size_t> (note)] = true; }
                        else if (what < 70) { rig.off (note); down[static_cast<std::size_t> (note)] = false; }
                        else if (what < 78) rig.pedal (pick (2) == 0);
                        else if (what < 79) { rig.cc (120, 0); down.fill (false); }
                        else if (what < 80) rig.cc (121, 0);
                        else if (what < 81) { rig.cc (123, 0); down.fill (false); }
                        else if (what < 83) { p.layer[0].mode = static_cast<VoiceMode> (pick (3)); rig.set (p); }
                        else if (what < 85) { currentPool = 8 << pick (3); p.voicePool = currentPool; rig.set (p); }
                        else if (what < 87 && layerCount == 3) { p.layer[2].enabled = ! p.layer[2].enabled; rig.set (p); }
                        rig.render (pick (40));
                        // A published patch (and so a new pool) applies at the next render or MIDI call.
                        rig.render (1);
                        limits = limits && rig.engine->activeVoiceCount() <= currentPool
                                        && rig.engine->fadingVoiceCount() <= SynthEngine::fadeSlots;
                    }
                    for (int n = 0; n < 128; ++n)           // only ordinary note-offs, then pedal up
                        if (down[static_cast<std::size_t> (n)])
                            rig.off (n);
                    rig.pedal (false);
                    rig.seconds (0.1);
                    const auto from = rig.seconds (0.05);
                    silent = silent && rig.engine->activeVoiceCount() == 0 && rig.engine->fadingVoiceCount() == 0
                                    && peak (rig.left, from, rig.left.size()) == 0.0
                                    && peak (rig.right, from, rig.right.size()) == 0.0;
                    CHECK (limits);
                    CHECK (silent);
                    CHECK (rig.engine->statistics().voiceFaults == 0 && rig.engine->statistics().outputFaults == 0);
                    if (! limits || ! silent)
                    {
                        std::printf ("  failed at pool %d layers %d unison %d mode %d\n", pool, layerCount, unison, mode);
                        return;
                    }
                }
    std::printf ("  %d configurations\n", runs);
}

TEST_CASE (fade_slots_overflow_safely_and_are_counted)
{
    auto p = cleanPatch();
    p.voicePool = 32;
    Rig rig (p);
    for (int n = 0; n < 32; ++n)
        rig.on (n + 30);
    rig.render (500);
    for (int n = 0; n < 40; ++n)           // 40 steals with no audio in between
        rig.on (n + 70);
    CHECK (rig.engine->activeVoiceCount() == 32);
    CHECK (rig.engine->fadingVoiceCount() == 32);
    CHECK (rig.engine->statistics().fadeOverflows == 8);
    rig.seconds (0.01);
    CHECK (rig.engine->fadingVoiceCount() == 0);
}

TEST_CASE (mode_pool_and_layer_changes_fade_within_3ms)
{
    auto p = cleanPatch();
    p.layer[1] = p.layer[0];
    for (int change = 0; change < 3; ++change)
    {
        auto next = p;
        Rig rig (p);
        rig.on (60);
        rig.seconds (0.1);
        if (change == 0) next.layer[0].mode = VoiceMode::mono;
        if (change == 1) next.voicePool = 8;
        if (change == 2) next.layer[1].enabled = false;
        rig.set (next);
        rig.render (1);
        CHECK (rig.engine->fadingVoiceCount() == (change == 2 ? 1 : 2));
        rig.seconds (0.0035);
        CHECK (rig.engine->fadingVoiceCount() == 0);
        CHECK (rig.engine->activeVoiceCount() == (change == 2 ? 1 : 0));
    }
}

TEST_CASE (a_faulty_voice_is_reset_and_counted)
{
    Rig rig (cleanPatch());
    rig.on (60);
    rig.on (64);
    rig.seconds (0.05);
    rig.engine->injectVoiceFaultForTest();
    const auto from = rig.seconds (0.05);
    CHECK (rig.engine->statistics().voiceFaults == 1);
    CHECK (rig.engine->activeVoiceCount() == 1);
    for (std::size_t i = from; i < rig.left.size(); ++i)
        CHECK (std::isfinite (rig.left[i]));
    CHECK (peak (rig.left, from, rig.left.size()) > 0.05);
}

TEST_CASE (output_does_not_depend_on_block_sizes_and_repeats_after_reset)
{
    auto p = cleanPatch (Waveform::saw);
    p.layer[0].ladder.on = p.layer[0].svf.on = true;
    p.layer[0].ladder.cutoffHz = 2000.0f;
    p.layer[0].noiseLevel = 0.2f;
    p.layer[0].unison = 3;
    p.layer[0].lfo[0].wave = LfoWave::sampleAndHold;
    p.layer[0].lfo[0].rateHz = 30.0f;
    p.layer[0].routes[0] = { ModSource::lfo1, ModDest::ladderCutoff, ModSource::none, 0.4f };
    for (int factor : { 2, 4 })
    {
        const auto play = [&] (Rig& rig, const std::vector<int>& sizes)
        {
            std::size_t next = 0;
            const auto upTo = [&] (std::size_t position)
            {
                while (rig.left.size() < position)
                    rig.render (std::min (sizes[next++ % sizes.size()], static_cast<int> (position - rig.left.size())));
            };
            rig.on (50);
            upTo (777);
            rig.on (57);
            upTo (5000);
            auto changed = p;
            changed.layer[0].drive = 0.7f;
            rig.set (changed);
            upTo (9001);
            rig.off (50);
            upTo (20000);
        };
        Rig whole (48000.0, factor), pieces (48000.0, factor);
        whole.set (p);
        pieces.set (p);
        play (whole, { 1 << 20 });
        play (pieces, { 0, 1, 16, 64, 128, 511, 3 });
        CHECK (whole.left == pieces.left && whole.right == pieces.right);

        const auto first = whole.left;
        whole.engine->reset();
        whole.set (p);
        whole.engine->reset();
        whole.left.clear();
        whole.right.clear();
        play (whole, { 256 });
        CHECK (whole.left == first);
    }
}

// The same sound at 2x and 4x must line up when each is shifted by its reported latency.
TEST_CASE (reported_latency_matches_the_engine)
{
    Rig two (cleanPatch(), 48000.0, 2), four (cleanPatch(), 48000.0, 4);
    for (auto* rig : { &two, &four })
    {
        rig->on (69, 127);
        rig->seconds (0.5);
    }
    const int shift = four.engine->latencySamples() - two.engine->latencySamples();
    const int lookahead = synth::MultibandLimiter::lookaheadSamples (48000.0);    // 240
    CHECK (two.engine->latencySamples() == 16 + lookahead && four.engine->latencySamples() == 18 + lookahead);
    const auto error = [&] (int offset)
    {
        double sum = 0.0;
        for (std::size_t i = 4800; i < 20000; ++i)
            sum += std::pow (static_cast<double> (two.left[i]) - four.left[static_cast<std::size_t> (static_cast<int> (i) + offset)], 2.0);
        return sum;
    };
    CHECK (error (shift) < 0.2 * error (shift - 1));
    CHECK (error (shift) < 0.2 * error (shift + 1));
}

TEST_CASE (unsupported_and_invalid_sample_rates_stay_safe)
{
    for (double rate : { 8000.0, 22050.0, 384000.0 })
    {
        Rig rig (cleanPatch(), rate);
        CHECK (rig.engine->isPrepared() && ! rig.engine->isSampleRateSupported());
        rig.on (127);
        rig.on (0);
        rig.render (4000);
        for (float v : rig.left)
            CHECK (std::isfinite (v) && std::abs (v) <= 0.9f);
    }
    for (double rate : { 0.0, -1.0, 100.0, 1.0e9, std::nan ("") })
    {
        Rig rig (cleanPatch(), rate);
        CHECK (! rig.engine->isPrepared() && rig.engine->latencySamples() == 0);
        rig.on (60);
        rig.render (256);
        CHECK (peak (rig.left, 0, rig.left.size()) == 0.0);
    }
    for (double rate : hostRates)
        CHECK (Rig (rate).engine->isSampleRateSupported());
}

TEST_CASE (damaged_patch_values_and_midi_are_made_safe)
{
    Patch p;
    const float bad = std::nanf ("");
    p.voicePool = -5;
    p.bendRange = HUGE_VALF;
    p.multiband.releaseMs = bad;
    p.multiband.ratio = -1.0f;
    auto& l = p.layer[0];
    l.osc[0] = { static_cast<Waveform> (99), 40, bad, bad, 9.0f, true, bad };
    l.drive = bad;
    l.svf.cutoffHz = bad;
    l.ladder.resonance = 50.0f;
    l.env[0].attack = bad;
    l.env[0].release = -3.0f;
    l.lfo[0].division = 1000;
    l.lfo[0].rateHz = bad;
    l.routes[0] = { static_cast<ModSource> (-3), static_cast<ModDest> (500), static_cast<ModSource> (77), bad };
    l.mode = static_cast<VoiceMode> (8);
    l.unison = 1000;
    l.glideSeconds = bad;
    auto clean = p;
    clean.sanitise();
    CHECK (clean.voicePool == 8 && clean.bendRange == 2.0f && clean.multiband.releaseMs == 600.0f);
    CHECK (clean.multiband.ratio == 1.0f);
    CHECK (clean.layer[0].unison == 8 && clean.layer[0].osc[0].octave == 2 && ! clean.layer[0].osc[0].sync);
    CHECK (clean.layer[0].routes[0].source == ModSource::none && clean.layer[0].routes[0].depth == 0.0f);

    Rig rig (p);
    Random r;
    r.seed (4);
    for (int i = 0; i < 20000; ++i)
    {
        std::uint8_t d[3] { static_cast<std::uint8_t> (r.next()), static_cast<std::uint8_t> (r.next()), static_cast<std::uint8_t> (r.next()) };
        rig.engine->handleMidi (d, static_cast<int> (r.next() % 4));
        if (i % 20 == 0)
            rig.render (16);
    }
    rig.engine->handleMidi (nullptr, 3);
    rig.engine->noteOn (-1, 100);
    rig.engine->noteOn (300, 100);
    rig.render (1000);
    for (float v : rig.left)
        CHECK (std::isfinite (v));
    CHECK (rig.engine->statistics().voiceFaults == 0 && rig.engine->statistics().outputFaults == 0);
}

TEST_CASE (handoff_between_two_threads_never_tears)
{
    struct Probe { std::uint64_t sequence = 0; std::array<std::uint64_t, 400> copies {}; };
    auto buffer = std::make_unique<TripleBuffer<Probe>>();
    constexpr std::uint64_t total = 200000;
    std::atomic<bool> done { false };
    std::thread writer ([&]
    {
        for (std::uint64_t s = 1; s <= total; ++s)
        {
            Probe& slot = buffer->writeSlot();
            slot.sequence = s;
            slot.copies.fill (s);
            buffer->publish();
        }
        done = true;
    });
    std::uint64_t last = 0, received = 0;
    bool consistent = true, ordered = true;
    for (;;)
    {
        const bool finished = done.load();
        if (buffer->update())
        {
            const Probe& p = buffer->readSlot();
            for (auto c : p.copies)
                consistent = consistent && c == p.sequence;
            ordered = ordered && p.sequence > last;
            last = p.sequence;
            ++received;
        }
        else if (finished)
            break;
    }
    writer.join();
    CHECK (consistent && ordered);
    CHECK (last == total);                  // the newest value always arrives
    CHECK (received > 0);
}

TEST_CASE (publishing_while_rendering_is_safe)
{
    auto rig = std::make_unique<Rig> (cleanPatch());
    std::atomic<bool> stop { false };
    std::thread control ([&]
    {
        Random r;
        r.seed (8);
        auto p = cleanPatch();
        while (! stop)
        {
            p.layer[0].drive = static_cast<float> (r.unipolar());
            p.layer[0].routes[static_cast<std::size_t> (r.next() % 64)]
                = { ModSource::lfo1, static_cast<ModDest> (1 + r.next() % 24), ModSource::none, static_cast<float> (r.bipolar()) };
            p.layer[0].mode = static_cast<VoiceMode> (r.next() % 3);
            rig->engine->publishPatch (p);
            std::this_thread::yield();
        }
    });
    std::array<float, 64> a {}, b {};
    bool finite = true;
    for (int block = 0; block < 3000; ++block)
    {
        if (block % 7 == 0)
            rig->on (40 + block % 30);
        if (block % 11 == 0)
            rig->off (40 + (block - 4) % 30);
        rig->engine->render (a.data(), b.data(), 64);
        for (float v : a)
            finite = finite && std::isfinite (v);
    }
    stop = true;
    control.join();
    CHECK (finite);
    CHECK (rig->engine->statistics().voiceFaults == 0);
}

int main() { return testing_::runAll(); }
