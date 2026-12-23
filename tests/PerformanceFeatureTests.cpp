// Phases 4, 5, 9, 19, 20 and 21: the screen's picture, layers, LFO motion, clock,
// arpeggiator and sequencer.
#include "TestHarness.h"
#include "TestUtil.h"

#include <cstdio>
#include <set>
#include <string>

using namespace testutil;
using namespace synth;

namespace
{
    std::set<int> keysDown (const SynthEngine& e, int layer = 0)
    {
        std::set<int> notes;
        for (int i = 0; i < SynthEngine::totalVoices; ++i)
        {
            const Voice& v = e.voice (i);
            if (v.state == Voice::State::active && v.keyDown && v.layer == layer)
                notes.insert (v.note);
        }
        return notes;
    }

    // Renders and records every change of the notes held down, in blocks of 8 samples.
    struct Event { double seconds; std::set<int> notes; };
    std::vector<Event> trace (Rig& rig, double seconds, int layer = 0)
    {
        std::vector<Event> events;
        std::set<int> last = keysDown (*rig.engine, layer);
        const int blocks = static_cast<int> (seconds * rig.sampleRate / 8.0);
        for (int b = 0; b < blocks; ++b)
        {
            rig.render (8);
            const auto now = keysDown (*rig.engine, layer);
            if (now != last)
                events.push_back ({ rig.left.size() / rig.sampleRate, now });
            last = now;
        }
        return events;
    }

    // The notes of each non-empty event, as text such as "60 64 67".
    std::vector<std::string> notesPlayed (const std::vector<Event>& events)
    {
        std::vector<std::string> out;
        for (const auto& e : events)
        {
            if (e.notes.empty())
                continue;
            std::string s;
            for (int n : e.notes)
                s += (s.empty() ? "" : " ") + std::to_string (n);
            out.push_back (s);
        }
        return out;
    }

    bool startsWith (const std::vector<std::string>& got, const std::vector<std::string>& wanted)
    {
        const bool ok = got.size() >= wanted.size() && std::equal (wanted.begin(), wanted.end(), got.begin());
        if (! ok)
        {
            std::printf ("  got:");
            for (const auto& s : got) std::printf (" [%s]", s.c_str());
            std::printf ("\n");
        }
        return ok;
    }

    Patch arpPatch (ArpMode mode)
    {
        auto p = cleanPatch();
        p.layer[0].arp.on = true;
        p.layer[0].arp.mode = mode;
        for (auto& e : p.layer[0].env) e.release = 0.001f;
        return p;
    }

    bool silentAtEnd (Rig& rig)
    {
        rig.seconds (1.0);
        const auto from = rig.render (4800);
        return peak (rig.left, from, rig.left.size()) == 0.0 && rig.engine->activeVoiceCount() == 0;
    }
}

// ---------------------------------------------------------------- Phase 5: layers

TEST_CASE (p5_key_ranges_stack_and_split)
{
    auto p = cleanPatch();
    p.layer[1] = p.layer[0];
    p.layer[2] = p.layer[0];
    p.layer[0].keyHigh = 59;                    // split below middle C
    p.layer[1].keyLow = 60;                     // and above
    p.layer[2].keyLow = 72;                     // stacked on layer 2 from C5
    Rig rig (p);
    rig.on (48); rig.on (65); rig.on (76);
    rig.seconds (0.05);
    CHECK (keysDown (*rig.engine, 0) == std::set<int> ({ 48 }));
    CHECK (keysDown (*rig.engine, 1) == std::set<int> ({ 65, 76 }));
    CHECK (keysDown (*rig.engine, 2) == std::set<int> ({ 76 }));
    // Moving a range while a key is held must not leave it stuck.
    p.layer[1].keyLow = 90;
    rig.set (p);
    rig.seconds (0.02);
    rig.off (48); rig.off (65); rig.off (76);
    CHECK (silentAtEnd (rig));
    // Low above high plays nothing.
    p = cleanPatch();
    p.layer[0].keyLow = 70; p.layer[0].keyHigh = 60;
    Rig none (p);
    none.on (65);
    CHECK (none.engine->activeVoiceCount() == 0 || none.seconds (0.1) == 0);
    CHECK (keysDown (*none.engine).empty());
}

TEST_CASE (p5_level_pan_mute_and_solo)
{
    const auto renderWith = [] (const std::function<void (Patch&)>& change)
    {
        auto p = cleanPatch (Waveform::saw);
        change (p);
        auto rig = std::make_unique<Rig> (p);
        rig->on (57, 127);
        rig->seconds (0.5);
        return rig;
    };
    const auto base = renderWith ([] (Patch&) {});
    const std::size_t from = 4800, to = base->left.size();
    const double reference = rms (base->left, from, to);
    const auto quieter = renderWith ([] (Patch& p) { p.layer[0].levelDb = -6.0206f; });
    CHECK (std::abs (toDb (rms (quieter->left, from, to) / reference) + 6.0206) < 0.01);
    const auto off = renderWith ([] (Patch& p) { p.layer[0].levelDb = -60.0f; });
    CHECK (peak (off->left, 0, to) == 0.0 && peak (off->right, 0, to) == 0.0);
    const auto muted = renderWith ([] (Patch& p) { p.layer[0].mute = true; });
    CHECK (peak (muted->left, 0, to) == 0.0);
    const auto right = renderWith ([] (Patch& p) { p.layer[0].pan = 1.0f; });
    CHECK (peak (right->left, 0, to) == 0.0 && right->right == base->right);
    const auto half = renderWith ([] (Patch& p) { p.layer[0].pan = -0.5f; });
    CHECK (half->left == base->left && std::abs (rms (half->right, from, to) / reference - 0.5) < 1.0e-4);
    // Solo: only soloed layers are heard. Mute wins over solo.
    const auto two = [] (Patch& p) { p.layer[1] = p.layer[0]; p.layer[1].osc[0].octave = 1; };
    const auto soloOne = renderWith ([&] (Patch& p) { two (p); p.layer[0].solo = true; });
    CHECK (std::abs (toDb (rms (soloOne->left, from, to) / reference)) < 0.2);
    const auto mutedSolo = renderWith ([&] (Patch& p) { two (p); p.layer[0].solo = true; p.layer[0].mute = true; });
    CHECK (peak (mutedSolo->left, 0, to) == 0.0);
}

TEST_CASE (p5_voice_allocation_across_three_layers)
{
    auto p = cleanPatch();
    p.layer[1] = p.layer[0];
    p.layer[2] = p.layer[0];
    for (auto& l : p.layer) l.unison = 8;
    p.voicePool = 16;
    Rig rig (p);
    rig.on (60);
    rig.seconds (0.02);
    int total = 0;
    for (int l = 0; l < 3; ++l)
    {
        const int n = rig.engine->activeVoiceCount (l, 60);
        CHECK (n >= 5 && n <= 6);                       // 16 shared evenly
        total += n;
    }
    CHECK (total == 16);
    // A second note steals the first as whole note-layer groups; every layer still sounds.
    rig.on (67);
    rig.seconds (0.02);
    for (int l = 0; l < 3; ++l)
    {
        CHECK (rig.engine->activeVoiceCount (l, 67) >= 5);
        CHECK (rig.engine->activeVoiceCount (l, 60) == 0);
    }
    for (auto& l : p.layer) l.unison = 1;
    Rig plain (p);
    for (int n = 0; n < 5; ++n)
        plain.on (50 + n);
    plain.seconds (0.02);
    CHECK (plain.engine->activeVoiceCount() == 15);      // 5 notes of 3 layers
    for (int n = 5; n < 8; ++n)
        plain.on (50 + n);
    plain.seconds (0.02);
    // D023: the oldest note-layer groups go, one at a time, only as many as are needed.
    CHECK (plain.engine->activeVoiceCount() == 16);
    for (int n = 3; n < 8; ++n)
        for (int l = 0; l < 3; ++l)
            CHECK (plain.engine->activeVoiceCount (l, 50 + n) == 1);     // the newest 5 are whole
    int oldest = 0;
    for (int n = 0; n < 3; ++n)
        for (int l = 0; l < 3; ++l)
            oldest += plain.engine->activeVoiceCount (l, 50 + n);
    CHECK (oldest == 1);
}

// ---------------------------------------------------------------- Phase 9: LFO motion

TEST_CASE (p9_delay_fade_in_fade_out)
{
    auto p = cleanPatch();
    auto& l = p.layer[0];
    l.lfo[0].wave = LfoWave::square;
    l.lfo[0].rateHz = 1.0f;
    l.lfo[0].delaySeconds = 0.2f;
    l.lfo[0].fadeInSeconds = 0.4f;
    l.lfo[0].fadeOutSeconds = 0.5f;
    for (auto& e : l.env) e.release = 2.0f;
    Rig rig (p);
    rig.on (60);
    const auto value = [&] { return std::abs (rig.engine->voice (0).lastSources()[static_cast<int> (ModSource::lfo1)]); };
    rig.seconds (0.19);
    CHECK (value() == 0.0);
    rig.seconds (0.21);                                  // 0.2 s into a 0.4 s fade
    CHECK (std::abs (value() - 0.5) < 0.01);
    rig.seconds (0.3);
    CHECK (std::abs (value() - 1.0) < 1.0e-9);
    rig.off (60);
    rig.seconds (0.25);
    CHECK (std::abs (value() - 0.5) < 0.01);
    rig.seconds (0.3);
    CHECK (value() == 0.0);
}

TEST_CASE (p9_variation)
{
    // Sizes stay between 1 - v/2 and 1, speeds between 2^(-v/2) and 2^(v/2).
    Lfo lfo;
    lfo.reset (5);
    double smallest = 2.0, largest = 0.0, slowest = 9.0, fastest = 0.0;
    for (int cycle = 0; cycle < 2000; ++cycle)
    {
        const double size = lfo.sizeFactor (1.0), speed = lfo.speedFactor (1.0);
        smallest = std::min (smallest, size); largest = std::max (largest, size);
        slowest = std::min (slowest, speed);  fastest = std::max (fastest, speed);
        CHECK (lfo.speedFactor (0.0) == 1.0 && lfo.sizeFactor (0.0) == 1.0);
        lfo.advance (1.0);
    }
    CHECK (smallest >= 0.5 && smallest < 0.51 && largest <= 1.0 && largest > 0.99);
    CHECK (slowest >= std::exp2 (-0.5) && slowest < 0.72 && fastest <= std::exp2 (0.5) && fastest > 1.40);
    // Variation 0 with the other motion controls at 0 leaves the sound bit for bit.
    const auto run = [] (float variation)
    {
        auto p = cleanPatch (Waveform::saw);
        p.layer[0].lfo[0].wave = LfoWave::sampleAndHold;
        p.layer[0].lfo[0].rateHz = 23.0f;
        p.layer[0].lfo[0].variation = variation;
        p.layer[0].routes[0] = { ModSource::lfo1, ModDest::osc1Pitch, ModSource::none, 0.3f };
        Rig rig (p);
        rig.on (60);
        rig.seconds (0.5);
        return rig.left;
    };
    CHECK (run (0.0f) == run (0.0f));
    CHECK (run (0.7f) != run (0.0f));
    CHECK (run (0.7f) == run (0.7f));                    // seeded: it repeats exactly
}

// ---------------------------------------------------------------- Phase 19: clock

TEST_CASE (p19_sources_and_internal_lock)
{
    Clock c;
    c.prepare (48000.0);
    c.setSource (ClockSource::host, 90.0);
    CHECK (c.inUse() == ClockSource::internal && c.tempo() == 90.0);   // no host tempo
    c.setHostTempo (140.0);
    CHECK (c.inUse() == ClockSource::host && c.tempo() == 140.0);
    // 48000 * 60 / (24 * 125) = 960 samples between ticks at 125 BPM.
    const auto ticks = [&c] (int n, int spacing)
    {
        for (int i = 0; i < n; ++i)
        {
            for (int s = 0; s < spacing; ++s) c.advance();
            c.midiTick();
        }
    };
    ticks (48, 960);
    CHECK (c.midiPresent() && c.inUse() == ClockSource::host);          // Host ignores MIDI
    c.setSource (ClockSource::automatic, 90.0);
    CHECK (c.inUse() == ClockSource::midi && std::abs (c.tempo() - 125.0) < 0.01);
    c.setSource (ClockSource::internal, 90.0);
    CHECK (c.inUse() == ClockSource::internal && c.tempo() == 90.0 && ! c.transportRunning());
    c.setHostTransport (true, 150.0, true, true, 8.0);
    c.midiStart();
    ticks (4, 960);
    CHECK (c.tempo() == 90.0 && ! c.transportRunning());               // locked
    c.setSource (ClockSource::midi, 90.0);
    c.midiStart();
    ticks (25, 960);                                                   // 24 intervals: one quarter
    c.advance();
    CHECK (c.transportRunning() && std::abs (c.quarters() - 1.0) < 1.0e-3);
    c.midiStop();
    CHECK (! c.transportRunning());
    for (int s = 0; s < 30000; ++s) c.advance();                       // 0.6 s without a tick
    CHECK (! c.midiPresent() && c.inUse() == ClockSource::internal && c.tempo() == 90.0);
    // Jittered ticks: +/- 20 samples around 960.
    c.setSource (ClockSource::midi, 90.0);
    Random r;
    r.seed (3);
    for (int i = 0; i < 200; ++i)
        ticks (1, 940 + static_cast<int> (r.next() % 41));
    std::printf ("  MIDI clock at 125 BPM with +/-0.4 ms jitter reads %.2f BPM\n", c.tempo());
    CHECK (std::abs (c.tempo() - 125.0) < 1.0);
}

TEST_CASE (p19_engine_reads_midi_clock_and_default_is_host)
{
    auto p = cleanPatch();
    Rig rig (p);
    const std::uint8_t tick = 0xF8;
    for (int i = 0; i < 60; ++i)
    {
        rig.render (800);                                // 150 BPM
        rig.engine->handleMidi (&tick, 1);
    }
    CHECK (rig.engine->currentTempo() == 120.0);         // default source: host, as before F19
    p.clockSource = ClockSource::midi;
    rig.set (p);
    rig.render (800);
    rig.engine->handleMidi (&tick, 1);
    CHECK (std::abs (rig.engine->currentTempo() - 150.0) < 0.1);
}

// ---------------------------------------------------------------- Phase 20: arpeggiator

TEST_CASE (p20_modes_and_octaves)
{
    const auto play = [] (ArpMode mode, int octaves)
    {
        auto p = arpPatch (mode);
        p.layer[0].arp.octaves = octaves;
        Rig rig (p);
        rig.on (64); rig.on (60); rig.on (67);           // pressed out of order
        return notesPlayed (trace (rig, 1.5));
    };
    CHECK (startsWith (play (ArpMode::up, 1), { "60", "64", "67", "60", "64" }));
    CHECK (startsWith (play (ArpMode::down, 1), { "67", "64", "60", "67" }));
    CHECK (startsWith (play (ArpMode::upDown, 1), { "60", "64", "67", "64", "60", "64" }));
    CHECK (startsWith (play (ArpMode::asPlayed, 1), { "64", "60", "67", "64" }));
    CHECK (startsWith (play (ArpMode::up, 2), { "60", "64", "67", "72", "76", "79", "60" }));
    CHECK (startsWith (play (ArpMode::chord, 2), { "60 64 67", "72 76 79", "60 64 67" }));
    const auto random = play (ArpMode::random, 1);
    CHECK (random == play (ArpMode::random, 1));         // seeded
    std::set<std::string> kinds (random.begin(), random.end());
    CHECK (kinds == std::set<std::string> ({ "60", "64", "67" }));
}

TEST_CASE (p20_timing_gate_rests_ties_and_ratchets)
{
    auto p = arpPatch (ArpMode::up);                     // 1/16 at 120 BPM: 125 ms, gate 50%
    Rig rig (p);
    rig.on (60);
    auto events = trace (rig, 1.0);
    std::vector<double> ons, offs;
    for (const auto& e : events)
        (e.notes.empty() ? offs : ons).push_back (e.seconds);
    CHECK (ons.size() >= 7 && offs.size() >= 7);
    double worst = 0.0;
    for (std::size_t i = 1; i < ons.size(); ++i)
        worst = std::max (worst, std::abs ((ons[i] - ons[i - 1]) - 0.125));
    for (std::size_t i = 0; i < offs.size() && i + 1 < ons.size(); ++i)
        worst = std::max (worst, std::abs ((offs[i] - ons[i]) - 0.0625));
    std::printf ("  worst arpeggiator timing error %.2f ms (measured in 8-sample blocks)\n", worst * 1000.0);
    CHECK (worst < 0.0005);

    // Lane: play, rest, tie after a note, ratchet x3.
    p.layer[0].arp.length = 4;
    p.layer[0].arp.step = { ArpStep::play, ArpStep::tie, ArpStep::rest, ArpStep::ratchet3 };
    Rig lane (p);
    lane.on (60);
    events = trace (lane, 0.499);
    int starts = 0;
    std::vector<double> lengths;
    double began = 0.0;
    for (const auto& e : events)
        if (! e.notes.empty()) { ++starts; began = e.seconds; }
        else lengths.push_back (e.seconds - began);
    // The tied note lasts into step 2 and ends at half of it; then 3 short notes.
    CHECK (starts + (events.empty() || events.front().notes.empty() ? 1 : 0) >= 4);
    CHECK (! lengths.empty() && std::abs (lengths.front() - 0.1875) < 0.003);
    int shortNotes = 0;
    for (double len : lengths)
        shortNotes += std::abs (len - 0.125 / 3.0 * 0.5) < 0.003 ? 1 : 0;
    CHECK (shortNotes == 3);
}

TEST_CASE (p20_hold_pedal_and_no_stuck_notes)
{
    auto p = arpPatch (ArpMode::up);
    p.layer[0].arp.hold = true;
    Rig rig (p);
    rig.on (60); rig.on (64);
    rig.seconds (0.1);
    rig.off (60); rig.off (64);
    CHECK (notesPlayed (trace (rig, 0.6)).size() >= 3);   // hold keeps it going
    rig.on (72);                                          // a new chord replaces the old one
    const auto after = notesPlayed (trace (rig, 0.6));
    CHECK (! after.empty() && after.back() == "72");
    rig.off (72);
    p.layer[0].arp.hold = false;                          // hold off: nothing is down
    rig.set (p);
    CHECK (silentAtEnd (rig));

    // Pedal holds the keys; releasing it ends them.
    rig.pedal (true);
    rig.on (60); rig.off (60);
    CHECK (notesPlayed (trace (rig, 0.5)).size() >= 3);
    rig.pedal (false);
    CHECK (silentAtEnd (rig));

    // Switching the arpeggiator off, all notes off, all sound off, layer off: no stuck notes.
    for (int how = 0; how < 4; ++how)
    {
        auto q = arpPatch (ArpMode::chord);
        Rig r (q);
        r.on (60); r.on (63);
        r.seconds (0.03);
        if (how == 0) { q.layer[0].arp.on = false; r.set (q); }
        if (how == 1) r.cc (123, 0);
        if (how == 2) r.cc (120, 0);
        if (how == 3) { q.layer[0].enabled = false; r.set (q); }
        r.seconds (0.01);
        r.off (60); r.off (63);
        CHECK (silentAtEnd (r));
    }
}

TEST_CASE (p20_transport_stop_and_jumps)
{
    auto p = arpPatch (ArpMode::up);
    p.layer[0].arp.gate = 1.0f;
    Rig rig (p);
    double position = 0.0;
    bool stuck = false;
    Random r;
    r.seed (9);
    const auto block = [&] (bool playing)
    {
        rig.engine->setHostTransport (true, 120.0, playing, true, position);
        rig.render (256);
        if (playing) position += 256.0 / 48000.0 * 2.0;
        if (keysDown (*rig.engine).size() > 1) stuck = true;
    };
    rig.on (60); rig.on (67);
    for (int i = 0; i < 600; ++i)
    {
        if (r.next() % 40 == 0) position = static_cast<double> (r.next() % 64);     // jump
        block ((r.next() % 30) != 0);                                              // stops
    }
    rig.off (60); rig.off (67);
    for (int i = 0; i < 100; ++i) block (true);
    CHECK (! stuck);
    CHECK (keysDown (*rig.engine).empty());
    for (int i = 0; i < 100; ++i) block (false);
    CHECK (rig.engine->activeVoiceCount() == 0);
}

// ---------------------------------------------------------------- Phase 21: sequencer

namespace
{
    Patch sequencerPatch()
    {
        auto p = cleanPatch();
        for (auto& e : p.layer[0].env) e.release = 0.001f;
        p.sequencer.on = true;
        p.sequencer.steps = 4;
        const int pattern[] = { 0, 3, 7, 12 };
        for (int i = 0; i < 4; ++i)
            p.sequencer.step[static_cast<std::size_t> (i)].transpose = pattern[i];
        return p;
    }
}

TEST_CASE (p21_steps_transpose_and_gates)
{
    auto p = sequencerPatch();
    Rig rig (p);
    rig.on (50);
    CHECK (startsWith (notesPlayed (trace (rig, 0.74)), { "50", "53", "57", "62", "50", "53" }));
    rig.on (55);                                          // the newest key transposes
    const auto moved = notesPlayed (trace (rig, 0.5));
    CHECK (! moved.empty() && (moved.back() == "55" || moved.back() == "58" || moved.back() == "62" || moved.back() == "67"));
    rig.off (50); rig.off (55);
    CHECK (silentAtEnd (rig));

    p.sequencer.keyTranspose = false;
    p.sequencer.step[1].gate = false;
    Rig fixed (p);
    fixed.on (50);
    CHECK (startsWith (notesPlayed (trace (fixed, 0.9)), { "60", "67", "72", "60", "67" }));
    fixed.off (50);
    CHECK (silentAtEnd (fixed));
}

TEST_CASE (p21_gates_the_arpeggiator)
{
    auto p = sequencerPatch();
    p.sequencer.mode = SequencerMode::gateArp;
    p.sequencer.keyTranspose = false;
    p.sequencer.step[1].gate = false;
    p.sequencer.step[3].gate = false;
    p.layer[0].arp.on = true;
    Rig rig (p);
    rig.on (60);
    const auto events = trace (rig, 0.99);
    int starts = 0;
    for (const auto& e : events) starts += e.notes.empty() ? 0 : 1;
    CHECK (starts == 3 || starts == 4);                   // every second sixteenth only
    rig.off (60);
    CHECK (silentAtEnd (rig));
}

TEST_CASE (p21_snapshot_lane_slews_and_returns)
{
    auto p = sequencerPatch();
    p.layer[0].ladder.on = true;
    p.layer[0].ladder.cutoffHz = 8000.0f;
    auto low = p.layer;
    low[0].ladder.cutoffHz = 500.0f;
    p.snapshots[0].capture (low);
    p.sequencer.rate = 0;                                 // quarter notes: 0.5 s each
    p.sequencer.slewSeconds = 0.2f;
    p.sequencer.step[1].snapshot = 1;
    p.sequencer.gateLength = 1.0f;                        // so a voice is there to be read
    Rig rig (p);
    rig.on (60);
    const auto cutoffNow = [&]
    {
        DisplaySnapshot s;
        rig.engine->describe (0, s);
        return static_cast<double> (s.destination[static_cast<int> (ModDest::ladderCutoff)]);
    };
    rig.seconds (0.45);
    CHECK (std::abs (cutoffNow() - 8000.0) < 1.0 && rig.engine->activeSnapshot() == 0);
    rig.seconds (0.15);                                   // 0.1 s into a 0.2 s slew: half way in octaves
    CHECK (rig.engine->activeSnapshot() == 1);
    CHECK (std::abs (std::log2 (cutoffNow()) - 0.5 * (std::log2 (8000.0) + std::log2 (500.0))) < 0.1);
    rig.seconds (0.25);
    CHECK (std::abs (cutoffNow() - 500.0) < 1.0);
    rig.seconds (0.5);                                    // step 3: back to the patch
    CHECK (std::abs (cutoffNow() - 8000.0) < 1.0 && rig.engine->activeSnapshot() == 0);
    rig.off (60);
    CHECK (silentAtEnd (rig));
    CHECK (rig.engine->patch().layer[0].ladder.cutoffHz == 8000.0f);
}

// ---------------------------------------------------------------- Phase 4: display

TEST_CASE (v01_still_sources_match_the_written_formulas)
{
    Random r;
    r.seed (101);
    double worst = 0.0;
    for (int i = 0; i < 200; ++i)
    {
        auto p = cleanPatch (Waveform::saw);
        auto& l = p.layer[0];
        l.osc[0].width = 0.5f;
        l.ladder.on = true;
        l.ladder.cutoffHz = 200.0f + static_cast<float> (r.unipolar()) * 5000.0f;
        l.ladder.keyTracking = static_cast<float> (r.unipolar()) * 2.0f;
        l.drive = static_cast<float> (r.unipolar());
        const float depth = static_cast<float> (r.bipolar());
        const float depth2 = static_cast<float> (r.bipolar());
        l.routes[0] = { ModSource::modWheel, ModDest::ladderCutoff, ModSource::none, depth };
        l.routes[1] = { ModSource::velocity, ModDest::mixerDrive, ModSource::none, depth2 };
        l.routes[2] = { ModSource::key, ModDest::osc1Pitch, ModSource::velocity, depth };
        l.routes[3] = { ModSource::pitchBend, ModDest::pan, ModSource::none, depth2 };
        const int note = 36 + static_cast<int> (r.next() % 60), velocity = 1 + static_cast<int> (r.next() % 127);
        const int wheel = static_cast<int> (r.next() % 128), bend = static_cast<int> (r.next() % 16384);
        Rig rig (p);
        rig.cc (1, wheel);
        rig.midi (0xE0, bend & 127, bend >> 7);
        rig.seconds (0.05);
        rig.on (note, velocity);
        rig.seconds (0.05);
        DisplaySnapshot s;
        rig.engine->describe (0, s);
        CHECK (s.voice);
        const double w = wheel / 127.0, v = velocity / 127.0, k = std::max (-1.0, std::min (1.0, (note - 60) / 60.0));
        const double b = bend - 8192 < 0 ? (bend - 8192) / 8192.0 : (bend - 8192) / 8191.0;
        const double octaves = std::log2 (static_cast<double> (l.ladder.cutoffHz))
                             + l.ladder.keyTracking * (note - 60) / 12.0 + 5.0 * depth * w;
        const double hz = std::max (20.0, std::min (20000.0, std::exp2 (octaves)));
        const auto got = [&s] (ModDest d) { return static_cast<double> (s.destination[static_cast<int> (d)]); };
        // Errors as a share of each destination's full range (cutoff in octaves).
        worst = std::max (worst, std::abs (std::log2 (got (ModDest::ladderCutoff) / hz)) / std::log2 (1000.0));
        worst = std::max (worst, std::abs (got (ModDest::mixerDrive) - std::max (0.0, std::min (1.0, l.drive + depth2 * v))));
        worst = std::max (worst, std::abs (got (ModDest::osc1Pitch) - 24.0 * depth * k * v) / 48.0);
        worst = std::max (worst, std::abs (got (ModDest::pan) - std::max (-1.0, std::min (1.0, depth2 * b))) / 2.0);
        CHECK (std::abs (s.route[0] - depth * w) < 1.0e-6);
    }
    std::printf ("  worst difference %.6f%% of range\n", worst * 100.0);
    CHECK (worst < 1.0e-5);
}

TEST_CASE (v01_moving_sources_equal_the_voice_state_and_v02_voice_choice)
{
    auto p = cleanPatch();
    p.layer[0].lfo[1].rateHz = 7.0f;
    for (auto& e : p.layer[0].env) { e.attack = 0.2f; e.release = 0.5f; }
    Rig rig (p);
    DisplaySnapshot s;
    rig.engine->describe (0, s);
    CHECK (! s.voice);
    rig.on (60);
    for (int i = 0; i < 100; ++i)
    {
        rig.render (97);
        rig.engine->describe (0, s);
        for (int e = 0; e < 3; ++e)
            CHECK (s.source[static_cast<std::size_t> (e)] == static_cast<float> (rig.engine->voice (0).envelopeLevel (e)));
        CHECK (s.source[4] == static_cast<float> (rig.engine->voice (0).lastSources()[static_cast<int> (ModSource::lfo2)]));
    }
    // The newest held note; then the older held one; then the newest sounding.
    const auto shownKey = [&]
    {
        auto q = p;
        q.layer[0].routes[0] = { ModSource::key, ModDest::pan, ModSource::none, 1.0f };
        rig.set (q);
        rig.render (960);
        rig.engine->describe (0, s);
        return static_cast<int> (std::lround (s.route[0] * 60.0f)) + 60;
    };
    rig.on (72);
    CHECK (shownKey() == 72);
    rig.off (72);
    CHECK (shownKey() == 60);
    rig.off (60);
    CHECK (shownKey() == 72);
}

TEST_CASE (v07_output_meter_reading)
{
    // The limiter (and its meter) went in 1.3: the output peak and the multiband's band
    // reductions are the output readings now.
    auto p = cleanPatch (Waveform::pulse);
    p.layer[0].unison = 8;
    p.layer[0].detuneCents = 0.0f;
    p.outputLevelDb = 6.0f;
    p.multiband.on = true;               // cleanPatch switches it off; this test reads its meter
    Rig rig (p);
    rig.engine->setDisplayHold (true);
    for (int n = 0; n < 8; ++n) rig.on (48 + n, 127);
    rig.seconds (0.5);
    DisplaySnapshot s;
    rig.engine->describe (0, s);
    float most = 0.0f;
    for (float r : s.multibandReductionDb) most = std::max (most, r);
    CHECK (most > 1.0f);
    CHECK (s.outputPeakDb > -6.0f);
    // After the signal stops the held peak falls by 20 dB a second.
    rig.cc (120, 0);
    rig.seconds (0.05);
    rig.engine->describe (0, s);
    const double start = s.outputPeakDb;
    rig.seconds (0.1);
    rig.engine->describe (0, s);
    const double fell = start - s.outputPeakDb;
    std::printf ("  band reduction up to %.2f dB; held peak %.3f dBFS, fell %.4f dB in 0.1 s\n", most, start, fell);
    CHECK (std::abs (fell - 2.0) < 0.05);
    rig.engine->setDisplayHold (false);
}

TEST_CASE (v03_describing_does_not_change_the_sound)
{
    const auto run = [] (bool display)
    {
        auto p = cleanPatch (Waveform::saw);
        p.layer[0].routes[0] = { ModSource::lfo1, ModDest::osc1Pitch, ModSource::none, 0.2f };
        p.outputLevelDb = 6.0f;
        Rig rig (p);
        rig.on (60);
        for (int i = 0; i < 100; ++i)
        {
            if (display)
            {
                rig.engine->setDisplayHold (i % 3 != 0);
                DisplaySnapshot s;
                rig.engine->describe (i % 3, s);
            }
            rig.render (333);
        }
        return rig.left;
    };
    CHECK (run (false) == run (true));
}

int main() { return testing_::runAll(); }
