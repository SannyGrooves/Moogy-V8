// Q09 (docs/PHASE_3_PLAN.md): the sound switch used when a preset is loaded.
#include "PatchFields.h"
#include "RandomPatch.h"
#include "TestHarness.h"

#include <cstring>
#include <set>

using namespace testutil;
using namespace synth;

namespace
{
    constexpr double rate48 = 48000.0;
    constexpr int heldNotes = 8;
    int note (int v) { return 45 + 2 * v; }

    // One sounding layer, 8 free-running poly voices that stay audible while held. The
    // output stage settings are equal in every patch, as they are not part of a preset.
    Patch heldPatch (PatchMaker& make)
    {
        Patch p = make.make (false);
        p.voicePool = 16;
        p.bendRange = 2.0f;
        p.outputLevelDb = 0.0f;
        for (int l = 1; l < numLayers; ++l)
            p.layer[static_cast<std::size_t> (l)].enabled = false;
        auto& l = p.layer[0];
        l.mode = VoiceMode::poly;
        l.unison = 1;
        l.osc[0].level = std::max (l.osc[0].level, 0.4f);
        l.env[0].delay = l.env[0].hold = 0.0f;
        l.env[0].sustain = std::max (l.env[0].sustain, 0.4f);
        return p;
    }

    void play8 (Rig& rig)
    {
        for (int v = 0; v < heldNotes; ++v)
            rig.on (note (v), 100);
    }

    bool sameBits (const std::vector<float>& a, const std::vector<float>& b)
    {
        return a.size() == b.size() && std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0;
    }

    int sounding (const Rig& rig) { return rig.engine->activeVoiceCount() + rig.engine->fadingVoiceCount(); }

    std::set<int> keyDownNotes (const Rig& rig)
    {
        std::set<int> notes;
        for (int i = 0; i < SynthEngine::totalVoices; ++i)
        {
            const auto& v = rig.engine->voice (i);
            if (v.state == Voice::State::active && v.keyDown)
                notes.insert (v.note);
        }
        return notes;
    }

    int fadeSamplesAt (double rate) { return static_cast<int> (std::ceil (SynthEngine::fadeSeconds * rate)) + 1; }
}

namespace
{
    struct PairResults
    {
        double worst = 0.0, latestVoiceMs = 0.0, ringPeak = 0.0, worstAgainstFadeSlope = 0.0;
        long latestSound = 0;
        int pairs = 0, overLimit = 0, withVoicesLeft = 0, audibleAfter = 0, wrongSettings = 0, silentNewNote = 0;
    };

    // 100 seeded pairs with 8 held notes. Run once; several cases judge the results.
    const PairResults& pairResults()
    {
        static const PairResults results = []
        {
            PairResults r;
            PatchMaker make (901);
            for (int trial = 0; trial < 100; ++trial)
            {
                const Patch before = heldPatch (make);
                Patch after = heldPatch (make);
                after.layer[0].env[0].attack = 0.002f;
                const int extra = make.pick (437);              // where in the waveform it falls
                const int hold = static_cast<int> (0.3 * rate48) + extra;

                // The D032 measure: the summed steady largest steps of the old voices, each alone.
                double allowed = 0.0;
                for (int v = 0; v < heldNotes; ++v)
                {
                    Rig one (before);
                    one.on (note (v), 100);
                    one.render (hold);
                    allowed += maxStep (one.left, static_cast<std::size_t> (0.1 * rate48), one.left.size());
                }

                Rig rig (before);
                play8 (rig);
                rig.render (hold);
                const auto at = rig.left.size();
                rig.engine->switchPatch (after);
                CHECK (rig.engine->isSwitching());

                int voicesGoneAfter = -1;
                for (int s = 1; s <= fadeSamplesAt (rate48) + 200 && voicesGoneAfter < 0; ++s)
                {
                    rig.render (1);
                    if (sounding (rig) == 0 && ! rig.engine->isSwitching())
                        voicesGoneAfter = s;
                }
                r.withVoicesLeft += voicesGoneAfter < 0 || voicesGoneAfter > fadeSamplesAt (rate48) ? 1 : 0;
                r.latestVoiceMs = std::max (r.latestVoiceMs, voicesGoneAfter * 1000.0 / rate48);
                rig.render (4800);

                const auto windowEnd = at + static_cast<std::size_t> (SynthEngine::fadeSeconds * rate48)
                                       + static_cast<std::size_t> (rig.engine->latencySamples()) + 1;
                double pairWorst = 0.0;
                for (const auto* channel : { &rig.left, &rig.right })
                {
                    const double step = maxStep (*channel, at, windowEnd);
                    pairWorst = std::max (pairWorst, step / allowed);
                    // For information only: the old sound's own largest step plus the steepest
                    // slope of the 3 ms fade curve (1.65 x level over the fade's length).
                    const double own = maxStep (*channel, 4800, at);
                    const double level = peak (*channel, 4800, at);
                    r.worstAgainstFadeSlope = std::max (r.worstAgainstFadeSlope,
                                                        step / (own + 1.65 * level / (SynthEngine::fadeSeconds * rate48)));
                    for (std::size_t i = windowEnd; i < channel->size(); ++i)
                        if ((*channel)[i] != 0.0f)
                        {
                            r.ringPeak = std::max (r.ringPeak, std::abs (static_cast<double> ((*channel)[i])));
                            r.latestSound = std::max (r.latestSound, static_cast<long> (i - windowEnd) + 1);
                        }
                }
                r.worst = std::max (r.worst, pairWorst);
                if (pairWorst > 1.5)
                {
                    ++r.overLimit;
                    std::printf ("  pair %d: %.2f x; summed steady step %.2g, old level %.3f\n", trial, pairWorst,
                                 allowed, peak (rig.left, 4800, at));
                }
                r.audibleAfter += peak (rig.left, rig.left.size() - 2400, rig.left.size()) > 0.0 ? 1 : 0;

                Patch expected = after;
                expected.sanitise();
                r.wrongSettings += flatten (rig.engine->patch()) != flatten (expected) ? 1 : 0;
                const auto again = rig.left.size();
                rig.on (57, 127);
                rig.render (9600);
                CHECK (rig.engine->activeVoiceCount() <= 1);
                r.silentNewNote += peak (rig.left, again, rig.left.size()) == 0.0 ? 1 : 0;
                ++r.pairs;
            }
            return r;
        }();
        return results;
    }
}

TEST_CASE (q09_old_voices_end_in_time_and_the_new_sound_applies)
{
    const auto& r = pairResults();
    std::printf ("  %d pairs: voices gone after at most %.3f ms; new note silent in %d\n",
                 r.pairs, r.latestVoiceMs, r.silentNewNote);
    CHECK (r.withVoicesLeft == 0);
    CHECK (r.audibleAfter == 0);
    CHECK (r.wrongSettings == 0);
}

// The two limits below are exactly as written in docs/PHASE_3_PLAN.md. See the Phase 3
// report for what they measured. They are in their own CTest entry (q09_limits).
TEST_CASE (q09_limit_largest_step_1_5_times_the_summed_steady_steps)
{
    const auto& r = pairResults();
    std::printf ("  largest %.3f x (limit 1.5); %d of %d pairs over\n", r.worst, r.overLimit, r.pairs);
    std::printf ("  information: largest %.3f x (old sound's own step + slope of the fade)\n", r.worstAgainstFadeSlope);
    CHECK (r.worst <= 1.5);
}

TEST_CASE (q09_limit_exact_silence_after_3_ms_plus_latency)
{
    const auto& r = pairResults();
    std::printf ("  non-zero for up to %ld more samples, peak %.3g (%.1f dBFS)\n",
                 r.latestSound, r.ringPeak, toDb (r.ringPeak));
    CHECK (r.latestSound == 0);
}

// During the fade the old settings stay in force: the output is the same as for CC 120.
TEST_CASE (q09_fading_notes_keep_the_old_settings)
{
    PatchMaker make (902);
    int different = 0, oldAndNewEqual = 0;
    for (int trial = 0; trial < 100; ++trial)
    {
        const Patch before = heldPatch (make), after = heldPatch (make);
        Rig a (before), b (before);
        play8 (a);
        play8 (b);
        const int hold = 4000 + make.pick (4000);
        a.render (hold);
        b.render (hold);
        a.engine->switchPatch (after);
        b.engine->allSoundOff();
        a.render (4800);
        b.render (4800);
        different += sameBits (a.left, b.left) && sameBits (a.right, b.right) ? 0 : 1;

        // The comparison can tell settings apart: applying the new patch at once differs.
        Rig c (before);
        play8 (c);
        c.render (hold);
        c.engine->setPatch (after);
        c.engine->allSoundOff();
        c.render (4800);
        oldAndNewEqual += sameBits (b.left, c.left) ? 1 : 0;
    }
    std::printf ("  100 pairs: %d differ from CC 120; control with new settings during the fade equal in %d\n",
                 different, oldAndNewEqual);
    CHECK (different == 0);
    CHECK (oldAndNewEqual <= 5);
}

// MIDI during the fade waits, then runs in order. No note is lost or left hanging.
TEST_CASE (q09_midi_during_the_fade_is_kept_in_order)
{
    PatchMaker make (903);
    int wrongNotes = 0, stuck = 0, early = 0, runs = 0, messages = 0;
    for (int trial = 0; trial < 100; ++trial)
    {
        const Patch before = heldPatch (make);
        Patch after = heldPatch (make);
        after.layer[0].env[0].release = 0.01f;
        Rig rig (before);
        play8 (rig);
        rig.render (4800);
        rig.engine->switchPatch (after);

        std::set<int> held;
        const int fade = static_cast<int> (SynthEngine::fadeSeconds * rate48) - 4;
        for (int s = 0; s < fade; ++s)
        {
            if (make.chance (8))
            {
                const int n = 40 + make.pick (8);
                if (make.chance (55)) { rig.on (n, 1 + make.pick (127)); held.insert (n); }
                else                  { rig.off (n); held.erase (n); }
                ++messages;
                // Nothing may sound with the new settings yet: only the old voices exist.
                early += rig.engine->activeVoiceCount() != 0 ? 1 : 0;
            }
            rig.render (1);
        }
        rig.render (64);
        CHECK (! rig.engine->isSwitching());
        wrongNotes += keyDownNotes (rig) != held ? 1 : 0;
        for (int n : held)
            rig.off (n);
        rig.seconds (0.2);
        stuck += sounding (rig) != 0 ? 1 : 0;
        ++runs;
    }
    std::printf ("  %d runs, %d messages: wrong notes in %d, stuck in %d, early starts %d\n",
                 runs, messages, wrongNotes, stuck, early);
    CHECK (wrongNotes == 0);
    CHECK (stuck == 0);
    CHECK (early == 0);
    CHECK (messages > 300);
}

TEST_CASE (q09_a_full_queue_finishes_the_switch_at_once)
{
    PatchMaker make (904);
    const Patch before = heldPatch (make), after = heldPatch (make);
    Rig rig (before);
    play8 (rig);
    rig.render (4800);
    rig.engine->switchPatch (after);
    for (int i = 0; i < SynthEngine::switchQueueSize; ++i)
        rig.midi (0xB0, 1, i % 128);                // mod wheel
    CHECK (rig.engine->isSwitching());              // exactly full: still waiting
    rig.on (60, 100);                               // one more than fits
    CHECK (! rig.engine->isSwitching());
    CHECK (keyDownNotes (rig) == std::set<int> { 60 });
    CHECK (rig.engine->fadingVoiceCount() == 0);
    rig.off (60);
    rig.seconds (25.0);
    CHECK (sounding (rig) == 0);

    // A note-off that arrives as the overflowing message is not lost either.
    Rig other (before);
    play8 (other);
    other.render (480);
    other.engine->switchPatch (after);
    other.on (62, 100);
    for (int i = 1; i < SynthEngine::switchQueueSize; ++i)
        other.midi (0xB0, 1, 10);
    other.off (62);
    CHECK (! other.engine->isSwitching());
    CHECK (keyDownNotes (other).empty());
}

TEST_CASE (q09_with_nothing_sounding_the_switch_is_immediate)
{
    PatchMaker make (905);
    const Patch before = heldPatch (make), after = heldPatch (make);
    Rig rig, expected;
    rig.engine->setPatch (before);
    rig.engine->switchPatch (after);
    CHECK (! rig.engine->isSwitching());
    expected.engine->setPatch (after);
    rig.on (50);
    expected.on (50);
    rig.seconds (0.3);
    expected.seconds (0.3);
    CHECK (sameBits (rig.left, expected.left));     // exactly a fresh start with the new sound
}

TEST_CASE (q09_held_key_memory_is_cleared_and_controllers_are_kept)
{
    auto before = cleanPatch (Waveform::saw);
    auto after = before;
    after.layer[0].mode = VoiceMode::mono;
    before.layer[0].mode = VoiceMode::mono;
    after.layer[0].osc[0].octave = 1;
    Rig rig (before);
    rig.on (48);
    rig.on (55);
    rig.render (2400);
    rig.engine->switchPatch (after);
    rig.render (480);
    rig.on (60);
    rig.off (60);                                   // mono: must not return to an old held key
    rig.seconds (1.0);
    CHECK (sounding (rig) == 0);

    // Pedal, wheel and bend positions survive.
    auto plain = cleanPatch (Waveform::saw);
    Rig kept (plain), reference (plain);
    kept.on (40);
    kept.pedal (true);
    kept.midi (0xE0, 0, 96);
    kept.render (4800);
    kept.engine->switchPatch (plain);
    kept.render (4800);
    kept.on (57);
    kept.off (57);                                  // held by the pedal
    kept.seconds (0.5);
    CHECK (kept.engine->activeVoiceCount() == 1);
    const auto from = kept.left.size() - 12000;
    const double bent = frequencyOf (kept.left, from, kept.left.size(), rate48);
    CHECK (std::abs (cents (bent, noteHz (58.0))) < 2.0);    // 96 * 128 is half the upward range of 2
}

TEST_CASE (q09_reset_bypass_and_newer_patches_during_a_switch)
{
    PatchMaker make (906);
    Patch before = heldPatch (make), first = heldPatch (make), second = heldPatch (make);
    first.layer[0].svf.cutoffHz = 1000.0f;
    second.layer[0].svf.cutoffHz = 3000.0f;

    {   // reset
        Rig rig (before);
        play8 (rig);
        rig.render (480);
        rig.engine->switchPatch (first);
        rig.on (70);
        rig.engine->reset();
        CHECK (! rig.engine->isSwitching());
        CHECK (rig.engine->patch().layer[0].svf.cutoffHz == 1000.0f);
        const auto at = rig.render (4800);
        CHECK (peak (rig.left, at, rig.left.size()) == 0.0);
        CHECK (sounding (rig) == 0);                // the queued note is gone
    }
    {   // bypass: silence, new sound afterwards, queued MIDI gone
        Rig rig (before);
        play8 (rig);
        rig.render (480);
        rig.engine->switchPatch (first);
        rig.on (70);
        rig.engine->setBypassed (true);
        rig.render (4800);
        CHECK (! rig.engine->isSwitching());
        CHECK (rig.engine->isBypassSilent());
        rig.engine->setBypassed (false);
        const auto at = rig.render (4800);
        CHECK (rig.engine->patch().layer[0].svf.cutoffHz == 1000.0f);
        CHECK (peak (rig.left, at, rig.left.size()) == 0.0);
        CHECK (sounding (rig) == 0);
    }
    {   // a second switch, then an ordinary patch: the newest wins and the fade carries on
        Rig rig (before);
        play8 (rig);
        rig.render (480);
        rig.engine->switchPatch (first);
        rig.render (48);
        rig.engine->switchPatch (second);
        Patch third = second;
        third.layer[0].svf.cutoffHz = 5000.0f;
        rig.engine->setPatch (third);
        CHECK (rig.engine->isSwitching());
        CHECK (rig.engine->patch().layer[0].svf.cutoffHz == before.layer[0].svf.cutoffHz);
        rig.render (fadeSamplesAt (rate48) - 48);
        CHECK (! rig.engine->isSwitching());
        CHECK (rig.engine->patch().layer[0].svf.cutoffHz == 5000.0f);
    }
}

// A switch asked for while bypass is fading must not cut into that fade.
TEST_CASE (q09_a_switch_during_the_bypass_fade_changes_nothing_audible)
{
    PatchMaker make (908);
    int different = 0;
    for (int trial = 0; trial < 30; ++trial)
    {
        const Patch before = heldPatch (make), after = heldPatch (make);
        Rig a (before), b (before);
        play8 (a);
        play8 (b);
        a.render (2000);
        b.render (2000);
        a.engine->setBypassed (true);
        b.engine->setBypassed (true);
        const int into = make.pick (143);
        a.render (into);
        b.render (into);
        a.engine->switchPatch (after);
        a.render (2000);
        b.render (2000);
        different += sameBits (a.left, b.left) && sameBits (a.right, b.right) ? 0 : 1;
        CHECK (! a.engine->isSwitching());
        Patch expected = after;
        expected.sanitise();
        CHECK (flatten (a.engine->patch()) == flatten (expected));
    }
    std::printf ("  30 runs: %d differ from bypass without a switch\n", different);
    CHECK (different == 0);
}

// Every supported rate and both oversampling factors finish in time.
TEST_CASE (q09_the_fade_ends_within_3_ms_at_every_rate)
{
    PatchMaker make (907);
    double latestMs = 0.0;
    for (double rate : hostRates)
        for (int factor : { 2, 4 })
        {
            const Patch before = heldPatch (make), after = heldPatch (make);
            Rig rig (before, rate, factor);
            play8 (rig);
            rig.render (2000);
            rig.engine->switchPatch (after);
            int samples = 0;
            while (rig.engine->isSwitching() && samples < 100000)
            {
                rig.render (1);
                ++samples;
            }
            latestMs = std::max (latestMs, samples * 1000.0 / rate);
            CHECK (samples <= static_cast<int> (std::ceil (0.003 * rate)) + 1);
        }
    std::printf ("  latest end %.3f ms (one sample over 3 ms is rounding)\n", latestMs);
}

// With "limits", only the two plan limits run; without it, everything else.
int main (int argc, char** argv)
{
    const bool limits = argc > 1 && std::string (argv[1]) == "limits";
    std::vector<testing_::Case> keep;
    for (const auto& c : testing_::cases())
        if ((std::string (c.name).rfind ("q09_limit_", 0) == 0) == limits)
            keep.push_back (c);
    testing_::cases() = keep;
    return testing_::runAll();
}
