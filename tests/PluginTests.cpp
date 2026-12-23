// Phase 2 plug-in tests: P03, P04, P08 to P13, P15, P17, and the host-facing basics.
// They call the JUCE processor directly. This is NOT a plug-in host or validator test.
#include "PatchFields.h"
#include "PluginRig.h"
#include "TestHarness.h"

#include <cstdio>
#include <thread>

using namespace testutil;
using namespace synth;

// ---------------------------------------------------------------- Host-facing basics

TEST_CASE (processor_declares_a_stereo_instrument_with_141_parameters)
{
    SynthProcessor p;
    CHECK (p.getTotalNumInputChannels() == 0);
    CHECK (p.getTotalNumOutputChannels() == 2);
    CHECK (p.acceptsMidi());
    CHECK (! p.producesMidi());
    CHECK (! p.supportsDoublePrecisionProcessing());
    CHECK (p.getBypassParameter() == nullptr);          // JUCE's wrapper supplies the host bypass
    auto layout = p.getBusesLayout();
    CHECK (p.checkBusesLayoutSupported (layout));
    layout.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
    CHECK (! p.checkBusesLayoutSupported (layout));

    const auto& list = p.getParameters();
    CHECK (list.size() == params::count);
    int wrong = 0;
    for (int i = 0; i < list.size() && i < params::count; ++i)
    {
        const auto& info = params::table()[static_cast<std::size_t> (i)];
        auto* q = dynamic_cast<SynthParameter*> (list[i]);
        const bool ok = q != nullptr && q->getParameterID() == juce::String (info.id)
                        && q->getName (100) == juce::String (info.name) && q->getVersionHint() == info.versionHint
                        && q->isAutomatable() && q->isDiscrete() == info.isStepped() && q->isBoolean() == info.isSwitch()
                        && (! info.isStepped() || q->getNumSteps() == info.numSteps())
                        && q->plainValue() == info.defaultValue
                        && std::abs (q->getValue() - q->getDefaultValue()) < 1.0e-7f;
        wrong += ok ? 0 : 1;
    }
    CHECK (wrong == 0);
}

TEST_CASE (host_text_conversion_uses_the_shown_units)
{
    Host h;
    auto& cutoff = h.param ("l1_svf_cutoff");
    CHECK (cutoff.getText (cutoff.getValue(), 64) == "20.0 kHz");
    CHECK (cutoff.getText (0.0f, 64) == "20 Hz" || cutoff.getText (0.0f, 64) == "20.0 Hz");
    h.set ("l1_svf_cutoff", 1000.0f);
    CHECK (std::abs (params::fromNormalised (cutoff.details(), cutoff.getValueForText ("2.5 kHz")) - 2500.0f) < 0.1f);
    CHECK (cutoff.getValueForText ("nonsense") == cutoff.getValue());
    auto& wave = h.param ("l1_osc1_wave");
    CHECK (wave.getText (0.0f, 64) == "Triangle");
    CHECK (wave.getValueForText ("Pulse") == 1.0f);
    CHECK (wave.getAllValueStrings().size() == 3);
    CHECK (cutoff.getText (cutoff.getValue(), 3).length() <= 3);
}

TEST_CASE (writing_back_a_read_position_changes_nothing)
{
    PatchMaker make (31);
    Host h;
    load (*h.plugin, randomSession (make));
    const auto before = h.plugin->currentValues();
    for (int i = 0; i < params::count; ++i)
        h.position (i, h.plugin->parameter (i).getValue());
    CHECK (h.plugin->currentValues() == before);
}

namespace
{
    struct FakeHead final : juce::AudioPlayHead
    {
        bool hasTempo = false;
        double bpm = 0.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            if (hasTempo) info.setBpm (bpm);
            return info;
        }
    };
}

TEST_CASE (tempo_comes_from_the_host_when_it_gives_one)
{
    Host h (48000.0);
    h.process (64);
    CHECK (h.plugin->tempoShown() == 120.0f);
    CHECK (! h.plugin->tempoComesFromHost());
    FakeHead head;
    h.plugin->setPlayHead (&head);
    h.process (64);
    CHECK (! h.plugin->tempoComesFromHost());
    head.hasTempo = true;
    struct Case { double given; float used; bool fromHost; };
    for (const Case c : { Case { 98.5, 98.5f, true }, { 5.0, 20.0f, true }, { 999.0, 300.0f, true },
                          { std::nan (""), 120.0f, false }, { HUGE_VAL, 120.0f, false }, { 140.0, 140.0f, true } })
    {
        head.bpm = c.given;
        h.process (64);
        CHECK (h.plugin->tempoShown() == c.used);
        CHECK (h.plugin->tempoComesFromHost() == c.fromHost);
        CHECK (h.plugin->engineForTests().currentTempo() == static_cast<double> (c.used));
        h.process (64, {}, true);                           // bypassed blocks follow it too
        CHECK (h.plugin->tempoShown() == c.used);
    }
    h.plugin->setPlayHead (nullptr);
}

TEST_CASE (midi_in_an_empty_block_is_kept_and_other_messages_are_ignored)
{
    Host h (48000.0);
    juce::MidiBuffer m;
    m.addEvent (juce::MidiMessage::noteOn (3, 60, (juce::uint8) 100), 0);
    h.process (0, m);
    h.process (512);
    CHECK (peak (h.left, 0, h.left.size()) > 0.0);

    Host other (48000.0);
    juce::MidiBuffer ignored;
    const std::vector<juce::uint8> longMessage (2000, 0x33);
    ignored.addEvent (juce::MidiMessage::createSysExMessage (longMessage.data(), 2000), 0);
    ignored.addEvent (juce::MidiMessage::programChange (1, 5), 1);
    ignored.addEvent (juce::MidiMessage::midiClock(), 2);
    other.process (512, ignored);
    CHECK (peak (other.left, 0, other.left.size()) == 0.0);
    juce::AudioBuffer<float> audio (2, 32);
    other.plugin->processBlock (audio, ignored);
    CHECK (ignored.isEmpty());
}

TEST_CASE (offline_quality_applies_only_when_prepared_offline)
{
    Host h (48000.0);
    CHECK (h.plugin->oversamplingInUse() == 2);
    h.plugin->setOfflineFourTimes (true);
    h.process (64);
    CHECK (h.plugin->oversamplingInUse() == 2);
    h.prepare (48000.0, false);
    CHECK (h.plugin->oversamplingInUse() == 2);
    h.plugin->setNonRealtime (true);                        // switched without preparing again
    h.process (64);
    CHECK (h.plugin->oversamplingInUse() == 2);
    h.prepare (48000.0, true);
    CHECK (h.plugin->oversamplingInUse() == 4);
    CHECK (h.plugin->engineForTests().processingRate() == 192000.0);
    h.plugin->setOfflineFourTimes (false);
    h.prepare (48000.0, true);
    CHECK (h.plugin->oversamplingInUse() == 2);
}

TEST_CASE (unusual_sample_rates_warn_or_stay_silent)
{
    for (double rate : { 8000.0, 22050.0, 32000.0, 352800.0, 768000.0 })
    {
        Host h (rate);
        CHECK (! h.plugin->rateIsSupported());
        h.on (57);
        h.process (4000);
        CHECK (peak (h.left, 0, h.left.size()) > 0.0);
        for (float x : h.left) { if (! std::isfinite (x)) { CHECK (false); break; } }
    }
    for (double rate : { 1000.0, 7999.0, 800000.0 })
    {
        Host h (rate);
        CHECK (! h.plugin->rateIsSupported());
        h.on (57);
        h.process (4000);
        CHECK (peak (h.left, 0, h.left.size()) == 0.0);
    }
    for (double rate : hostRates)
        CHECK (Host (rate).plugin->rateIsSupported());
}

TEST_CASE (reset_and_release_resources_are_silent_at_once_and_tail_follows_amp_release)
{
    for (int which = 0; which < 2; ++which)
    {
        Host h (48000.0);
        h.on (57);
        h.midi (0xB0, 64, 127);
        h.seconds (0.2);
        if (which == 0) h.plugin->reset();
        else h.plugin->releaseResources();
        const auto from = h.seconds (0.1);
        CHECK (peak (h.left, from, h.left.size()) == 0.0);
        CHECK (h.plugin->engineForTests().activeVoiceCount() == 0);
    }
    Host h (48000.0);
    const double letGo = synth::MultibandLimiter::letGoSeconds;     // 26 ms, the output multiband
    CHECK (std::abs (h.plugin->getTailLengthSeconds() - (4.0 / 3.0 * 0.2 + 0.01 + letGo)) < 1.0e-6);
    h.set ("l1_env1_release", 3.0f);
    CHECK (std::abs (h.plugin->getTailLengthSeconds() - (4.01 + letGo)) < 1.0e-4);
    h.process (64);
    h.on (57);
    h.seconds (0.2);
    juce::MidiBuffer off;
    off.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
    const auto released = h.process (1, off);
    h.seconds (4.2);
    const auto end = released + static_cast<std::size_t> (h.plugin->getTailLengthSeconds() * 48000.0);
    CHECK (peak (h.left, end, h.left.size()) == 0.0);
}

// ---------------------------------------------------------------- P03, P04

TEST_CASE (p03_each_parameter_changes_only_its_engine_field)
{
    int wrong = 0;
    for (int i = 0; i < params::count; ++i)
    {
        Host h (48000.0);
        h.process (64);
        const auto before = flatten (h.plugin->engineForTests().patch());
        const auto& info = params::table()[static_cast<std::size_t> (i)];
        auto& q = h.plugin->parameter (i);
        const float was = q.plainValue();
        float to = 0.37f;
        if (params::fromNormalised (info, to) == was) to = 0.81f;
        h.position (i, to);
        h.process (64);
        const auto after = flatten (h.plugin->engineForTests().patch());
        std::vector<std::string> changed;
        for (const auto& [name, value] : after)
            if (before.at (name) != value)
                changed.push_back (name);
        if (changed.size() != 1 || changed[0] != expectedField (info.id) || q.plainValue() == was)
        {
            ++wrong;
            std::printf ("  %s changed %zu fields%s%s\n", info.id.c_str(), changed.size(),
                         changed.empty() ? "" : ", first ", changed.empty() ? "" : changed[0].c_str());
        }
    }
    std::printf ("  %d parameters, %d wrong\n", params::count, wrong);
    CHECK (wrong == 0);
}

namespace
{
// The same 20 seeded sessions each time. The tube settings are drawn from their own
// generator, so with them put back to Off the sessions are the ones used before the tube.
std::pair<int, int> twentySessionsAgainstTheEngine (bool withTube)      // { differ, audible }
{
    PatchMaker make (404);
    int different = 0, audible = 0;
    for (int trial = 0; trial < 20; ++trial)
    {
        const double rate = hostRates[trial % 6];
        auto data = randomSession (make);
        if (! withTube)
        {
            const auto defaults = synth::defaultValues();
            for (auto i = static_cast<std::size_t> (indexOf ("l1_tube_type")); i < data.values.size(); ++i)
                data.values[i] = defaults[i];
        }
        Host h;
        load (*h.plugin, data);
        h.prepare (rate);

        synth::SynthEngine::Options options;
        options.fixedLatencySamples = 18;
        auto engine = std::make_unique<SynthEngine>();
        engine->prepare (rate, options);
        AudioSession routes;
        routes.routes = data.routes;
        routes.voicePool = data.voicePool;
        routes.snapshots = data.sound.snapshots;
        // As the plug-in does: an empty wave slot is a sine.
        std::vector<std::shared_ptr<const synth::WaveTable>> tables;
        for (std::size_t w = 0; w < routes.tables.size(); ++w)
        {
            tables.push_back (synth::WaveTable::build (data.sound.waves[w] != nullptr ? *data.sound.waves[w]
                                                                                    : synth::sineWave()));
            routes.tables[w] = tables.back().get();
        }
        Patch patch;
        buildPatch (patch, params::table(), h.plugin->currentValues(), routes);
        // This host gives no tempo or transport.
        const auto noTransport = [&engine] { engine->setHostTransport (false, 120.0, false, false, 0.0); };
        noTransport();
        engine->setPatch (patch);

        constexpr int total = 24000;
        std::vector<Midi> events;
        for (int at = 0; at < total; at += 1 + make.pick (1500))
        {
            std::uint8_t d[3];
            make.midi (d);
            events.push_back ({ at, d[0], d[1], d[2] });
        }
        events.insert (events.begin(), { 0, 0x90, 57, 100 });
        std::vector<int> sizes;
        for (int done = 0; done < total;)
        {
            const int n = std::min (total - done, 1 + make.pick (700));
            sizes.push_back (n);
            done += n;
        }
        std::size_t s = 0;
        h.play (events, total, [&] { return sizes[s++]; });

        std::vector<float> left (total), right (total);
        std::size_t next = 0;
        int position = 0;
        const auto renderTo = [&] (int end)
        {
            if (end > position)
            {
                engine->render (left.data() + position, right.data() + position, end - position);
                position = end;
            }
        };
        int done = 0;
        for (int n : sizes)
        {
            noTransport();
            while (next < events.size() && events[next].at < done + n)
            {
                const auto& e = events[next++];
                renderTo (e.at);
                const std::uint8_t d[3] { static_cast<std::uint8_t> (e.status), static_cast<std::uint8_t> (e.a),
                                          static_cast<std::uint8_t> (e.b) };
                engine->handleMidi (d, (e.status & 0xF0) == 0xD0 ? 2 : 3);
            }
            done += n;
            renderTo (done);
        }
        different += sameBits (h.left, left) && sameBits (h.right, right) ? 0 : 1;
        audible += peak (left, 0, left.size()) > 1.0e-3 ? 1 : 0;
    }
    std::printf ("  20 patches, tube %s (%d audible): %d differ\n", withTube ? "as drawn" : "off", audible, different);
    return { different, audible };
}
}

TEST_CASE (p04_the_plug_in_sounds_bit_for_bit_like_the_engine)
{
    const auto off = twentySessionsAgainstTheEngine (false);
    CHECK (off.first == 0);
    CHECK (off.second >= 11);       // 14 before 1.3; the list lost IDs, so the random draws moved (11 since D069)
    // Random tube settings can turn a quiet sound down below the counting level, so the
    // count is checked above only. The two must still match bit for bit.
    const auto on = twentySessionsAgainstTheEngine (true);
    CHECK (on.first == 0);
}

// ---------------------------------------------------------------- P08 to P11

TEST_CASE (p08_the_plug_in_reports_18_samples_plus_the_lookahead_in_every_mode)
{
    for (double rate : hostRates)
        for (bool offline : { false, true })
        {
            Host h;
            h.plugin->setOfflineFourTimes (offline);
            h.prepare (rate, offline);
            const int expected = 18 + synth::MultibandLimiter::lookaheadSamples (rate);   // 5 ms
            CHECK (h.plugin->getLatencySamples() == expected);
            CHECK (h.plugin->engineForTests().latencySamples() == expected);
            CHECK (h.plugin->oversamplingInUse() == (offline ? 4 : 2));
        }
}

TEST_CASE (p09_a_note_starts_at_its_sample_position)
{
    constexpr int total = 4096;
    Host reference (48000.0);
    reference.play ({ { 0, 0x90, 69, 100 } }, total, [] { return 512; });
    CHECK (peak (reference.left, 0, total) > 0.01);
    for (int offset : { 0, 1, 63, 255, 511 })
    {
        Host h (48000.0);
        h.play ({ { offset, 0x90, 69, 100 } }, total, [] { return 512; });
        int differ = 0;
        for (int i = 0; i < total; ++i)
        {
            const auto n = static_cast<std::size_t> (i);
            const auto from = static_cast<std::size_t> (i - offset);
            differ += h.left[n] != (i < offset ? 0.0f : reference.left[from]) ? 1 : 0;
            differ += h.right[n] != (i < offset ? 0.0f : reference.right[from]) ? 1 : 0;
        }
        std::printf ("  offset %3d: %d samples differ from the shifted offset-0 output\n", offset, differ);
        CHECK (differ == 0);
    }
}

TEST_CASE (p10_block_size_does_not_change_the_sound)
{
    PatchMaker make (10);
    constexpr int total = 48000;
    auto data = randomSession (make);
    // A random session, with the few settings fixed that decide whether it can be heard.
    for (const auto& [id, value] : { std::pair<const char*, float> { "global_output_level", 0.0f },
                                     { "l1_osc1_level", 70.0f }, { "l1_env1_sustain", 70.0f },
                                     { "l1_svf_mode", 0.0f }, { "l1_svf_cutoff", 8000.0f },
                                     { "l1_ladder_cutoff", 8000.0f }, { "l1_env1_delay", 0.0f },
                                     { "l1_env1_hold", 0.0f } })
        data.values[static_cast<std::size_t> (indexOf (id))] = value;
    for (const auto& [id, value] : soundingPositions())
        data.values[static_cast<std::size_t> (indexOf (id))] = value;
    std::vector<Midi> events { { 0, 0x90, 45, 100 }, { 301, 0x90, 52, 80 }, { 4096, 0xE0, 0, 96 },
                               { 9999, 0xB0, 1, 90 }, { 12000, 0xB0, 64, 127 }, { 15001, 0x80, 45, 0 },
                               { 20000, 0x90, 76, 127 }, { 26000, 0xD0, 70, 0 }, { 30000, 0xA0, 52, 99 },
                               { 33333, 0xB0, 64, 0 }, { 40000, 0x90, 40, 1 }, { 44000, 0xB0, 120, 0 } };
    const auto run = [&] (int fixed, std::uint64_t seed)
    {
        Host h;
        load (*h.plugin, data);
        h.prepare (48000.0);
        PatchMaker sizes (seed);
        h.play (events, total, [&] { return fixed > 0 ? fixed : sizes.pick (900); });
        return h;
    };
    const Host reference = run (1, 0);
    std::printf ("  reference peak %.4f left, %.4f right\n", peak (reference.left, 0, total), peak (reference.right, 0, total));
    CHECK (peak (reference.left, 0, total) > 1.0e-3);
    int differ = 0;
    for (int size : { 7, 64, 512, 4096 })
    {
        const Host h = run (size, 0);
        differ += sameBits (h.left, reference.left) && sameBits (h.right, reference.right) ? 0 : 1;
    }
    for (std::uint64_t seed = 1; seed <= 5; ++seed)
    {
        const Host h = run (0, seed);
        differ += sameBits (h.left, reference.left) && sameBits (h.right, reference.right) ? 0 : 1;
    }
    std::printf ("  9 block patterns against blocks of 1: %d differ\n", differ);
    CHECK (differ == 0);
}

TEST_CASE (p11_bypass_fades_to_exact_zero_without_a_large_step)
{
    double worstRatio = 0.0, slowestMs = 0.0;
    for (double rate : hostRates)
    {
        double allowedSum = 0.0;
        for (int v = 0; v < 8; ++v)
        {
            Host one (rate);
            one.on (45 + 2 * v);
            one.seconds (0.3);
            const auto from = one.seconds (0.3);
            allowedSum += maxStep (one.left, from, one.left.size());
        }
        for (int shot = 0; shot < 20; ++shot)
        {
            Host h (rate);
            h.midi (0xB0, 64, 127);
            h.midi (0xB0, 1, 100);
            for (int v = 0; v < 8; ++v)
                h.on (45 + 2 * v);
            h.seconds (0.2);
            h.process (static_cast<int> (shot * rate / (110.0 * 20.0)));
            const auto at = h.left.size();
            juce::MidiBuffer during;
            during.addEvent (juce::MidiMessage::noteOn (1, 90, (juce::uint8) 120), 0);
            h.process (512, during, true);
            for (int b = 0; b < 12; ++b)
                h.process (512, {}, true);
            std::size_t lastSound = at;
            for (std::size_t i = at; i < h.left.size(); ++i)
                if (h.left[i] != 0.0f || h.right[i] != 0.0f)
                    lastSound = i + 1;
            const double ms = static_cast<double> (lastSound - at) * 1000.0 / rate;
            slowestMs = std::max (slowestMs, ms);
            CHECK (ms <= 3.0 + (18.0 + synth::MultibandLimiter::lookaheadSamples (rate)) * 1000.0 / rate + 1000.0 / rate);
            CHECK (h.plugin->engineForTests().activeVoiceCount() + h.plugin->engineForTests().fadingVoiceCount() == 0);
            for (const auto* channel : { &h.left, &h.right })
                worstRatio = std::max (worstRatio, maxStep (*channel, at - 1, at + 2000) / allowedSum);

            const auto back = h.seconds (0.2);              // resumed: silent until a new note
            CHECK (peak (h.left, back, h.left.size()) == 0.0);
            CHECK (peak (h.right, back, h.right.size()) == 0.0);
            h.on (60);
            h.off (60);                                     // the old pedal is forgotten
            h.seconds (1.0);
            CHECK (peak (h.left, back, h.left.size()) > 0.0);
            CHECK (h.plugin->engineForTests().activeVoiceCount() == 0);
        }
    }
    std::printf ("  slowest silence %.3f ms; largest step %.3f x the summed steady steps (limit 1.5)\n",
                 slowestMs, worstRatio);
    CHECK (worstRatio <= 1.5);
}

// ---------------------------------------------------------------- P12

namespace
{
    // The starting sound for every jump (set before the tests were first run): oscillator 1
    // saw at 70%, both filters on at 2 kHz with 30% resonance, everything else default.
    void p12Sound (Host& h)
    {
        h.set ("l1_svf_cutoff", 2000.0f);
        h.set ("l1_ladder_cutoff", 2000.0f);
        h.set ("l1_svf_res", 30.0f);
        h.set ("l1_ladder_res", 30.0f);
    }

    struct Jump
    {
        const char* id;
        float from, to;
        std::vector<std::pair<const char*, float>> also;    // extra starting settings
    };

    struct JumpResult { double ratio = 0.0, step = 0.0, bound = 0.0; };

    JumpResult measureJump (const Jump& jump, double rate)
    {
        constexpr int shots = 20;
        const auto settle = static_cast<int> (rate);                       // 1 s
        const auto window = static_cast<std::size_t> (0.25 * rate);
        const double ramp = 0.005 * rate;
        JumpResult worst;
        for (int shot = 0; shot < shots; ++shot)
        {
            Host h (rate);
            p12Sound (h);
            for (const auto& [id, value] : jump.also)
                h.set (id, value);
            h.set (jump.id, jump.from);
            h.prepare (rate);                                              // apply without ramps
            h.on (57);
            h.process (settle);
            h.process (static_cast<int> (shot * rate / (220.0 * shots)));
            const auto at = h.left.size();
            h.set (jump.id, jump.to);
            h.process (settle);
            h.process (static_cast<int> (window));
            const auto end = h.left.size();
            const double before = maxStep (h.left, at - window, at), after = maxStep (h.left, end - window, end);
            const double a = peak (h.left, at - window, at), b = peak (h.left, end - window, end);
            const double bound = std::max (before, after) + 1.2 * (a + b) / ramp;
            // The whole second after the jump, until the "after" window.
            const double step = maxStep (h.left, at, at + static_cast<std::size_t> (settle));
            const double ratio = bound > 0.0 ? step / bound : (step > 0.0 ? 1.0e9 : 0.0);
            if (ratio >= worst.ratio)
                worst = { ratio, step, bound };
        }
        return worst;
    }

    std::vector<Jump> judgedJumps()
    {
        std::vector<Jump> jumps;
        const auto both = [&jumps] (const char* id, float low, float high,
                                    std::vector<std::pair<const char*, float>> also = {})
        {
            jumps.push_back ({ id, low, high, also });
            jumps.push_back ({ id, high, low, also });
        };
        both ("l1_osc1_level", 0.0f, 100.0f);
        both ("l1_osc2_level", 0.0f, 100.0f);
        both ("l1_osc3_level", 0.0f, 100.0f);
        both ("l1_noise_level", 0.0f, 100.0f);
        both ("l1_mix_drive", 0.0f, 100.0f);
        both ("global_output_level", -60.0f, 6.0f);
        both ("l1_env1_sustain", 0.0f, 100.0f);
        for (auto pair : { std::pair<float, float> { 0.0f, 1.0f }, { 0.0f, 2.0f }, { 1.0f, 2.0f } })
            both ("l1_osc1_wave", pair.first, pair.second);
        both ("l1_svf_on", 0.0f, 1.0f);
        both ("l1_ladder_on", 0.0f, 1.0f);
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
                both ("l1_svf_mode", static_cast<float> (a), static_cast<float> (b));
        both ("l1_filter_routing", 0.0f, 1.0f);
        return jumps;
    }
}

TEST_CASE (p12_parameter_jumps_stay_within_the_step_bound)
{
    int over = 0, total = 0;
    double worst = 0.0;
    std::string worstName;
    for (double rate : { 48000.0, 192000.0 })
        for (const auto& jump : judgedJumps())
        {
            const auto r = measureJump (jump, rate);
            ++total;
            if (r.ratio > worst)
            {
                worst = r.ratio;
                worstName = std::string (jump.id) + " " + std::to_string (jump.from) + " to " + std::to_string (jump.to);
            }
            if (r.ratio > 1.0)
            {
                ++over;
                std::printf ("  OVER at %.0f Hz: %s %g -> %g: step %.5f, bound %.5f, ratio %.3f\n",
                             rate, jump.id, jump.from, jump.to, r.step, r.bound, r.ratio);
            }
        }
    std::printf ("  %d jumps (20 timings each, 48 and 192 kHz): %d over the bound; worst %.3f x bound (%s)\n",
                 total, over, worst, worstName.c_str());
    CHECK (over == 0);

    // Reported only.
    const std::vector<Jump> others {
        { "l1_svf_cutoff", 20.0f, 20000.0f, {} }, { "l1_svf_cutoff", 20000.0f, 20.0f, {} },
        { "l1_ladder_cutoff", 20000.0f, 20.0f, {} }, { "l1_svf_res", 0.0f, 100.0f, {} },
        { "l1_ladder_res", 0.0f, 100.0f, {} }, { "l1_osc1_freq", -7.0f, 7.0f, {} },
        { "l1_osc1_octave", 0.0f, 4.0f, {} }, { "l1_osc1_shape", 0.0f, 100.0f, { { "l1_osc1_wave", 0.0f } } },
        { "l1_osc1_width", 5.0f, 95.0f, { { "l1_osc1_wave", 2.0f } } },
        { "l1_osc2_sync", 0.0f, 1.0f, { { "l1_osc2_level", 70.0f }, { "l1_osc2_freq", 7.0f } } } };
    for (const auto& jump : others)
    {
        const auto r = measureJump (jump, 48000.0);
        std::printf ("  reported only: %s %g -> %g: %.3f x bound\n", jump.id, jump.from, jump.to, r.ratio);
    }
}

// ---------------------------------------------------------------- P13

TEST_CASE (p13_random_automation_through_the_plug_in_stays_finite)
{
    const int sizes[] = { 0, 1, 16, 64, 128, 511, 512, 4096, 9000 };
    PatchMaker make (13);
    constexpr int perRate = 1667;
    long blocks = 0, samples = 0, bad = 0, over = 0, loads = 0, bypassed = 0;
    std::vector<int> used (9, 0);
    const double ceiling = 1.0;                 // 0 dBFS: reported only, no limiter since 1.3
    for (double rate : hostRates)
    {
        Host h (rate);
        for (int b = 0; b < perRate; ++b, ++blocks)
        {
            if (b % 97 == 0)  { load (*h.plugin, randomSession (make, 64)); ++loads; }
            if (b % 151 == 150) h.prepare (rate, make.chance (30));
            const int changes = make.chance (3) ? params::count : make.pick (12);
            for (int c = 0; c < changes; ++c)
                h.position (changes == params::count ? c : make.pick (params::count), make.between (0.0f, 1.0f));
            juce::MidiBuffer midi;
            int kind = make.pick (5);
            if (b % 40 == 7)  kind = 5 + make.pick (4);              // long blocks, regularly
            const int n = sizes[kind];
            ++used[static_cast<std::size_t> (kind)];
            for (int e = make.pick (6); e > 0; --e)
            {
                std::uint8_t d[3];
                make.midi (d);
                midi.addEvent (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3, n > 0 ? make.pick (n) : 0);
            }
            const bool bypass = make.chance (2);
            bypassed += bypass ? 1 : 0;
            h.left.clear();
            h.right.clear();
            h.process (n, midi, bypass);
            for (const auto* channel : { &h.left, &h.right })
                for (float x : *channel)
                {
                    bad += std::isfinite (x) ? 0 : 1;
                    over += std::abs (static_cast<double> (x)) > ceiling ? 1 : 0;
                }
            samples += n;
        }
    }
    int unused = 0;
    for (int u : used) unused += u == 0 ? 1 : 0;
    std::printf ("  %ld blocks, %ld samples per channel, %ld session loads, %ld bypassed blocks: "
                 "%ld non-finite, %ld over 0 dBFS (no limiter: reported only)\n", blocks, samples, loads, bypassed, bad, over);
    CHECK (blocks >= 10000);
    CHECK (unused == 0);
    CHECK (bad == 0);
}

// ---------------------------------------------------------------- P15, P17

TEST_CASE (p15_eight_instances_on_eight_threads_do_not_affect_each_other)
{
    const auto run = [] (int which)
    {
        PatchMaker make (1500 + static_cast<std::uint64_t> (which));
        Host h;
        load (*h.plugin, randomSession (make));
        h.prepare (hostRates[which % 6]);
        for (int b = 0; b < 300; ++b)
        {
            for (int c = make.pick (4); c > 0; --c)
                h.position (make.pick (params::count), make.between (0.0f, 1.0f));
            std::uint8_t d[3];
            make.midi (d);
            juce::MidiBuffer midi;
            midi.addEvent (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3, 0);
            if (b % 20 == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 40 + make.pick (40), (juce::uint8) 100), 3);
            h.process (1 + make.pick (256), midi);
        }
        return h;
    };
    std::vector<Host> alone, together (8);
    for (int i = 0; i < 8; ++i)
        alone.push_back (run (i));
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
        threads.emplace_back ([&, i] { together[static_cast<std::size_t> (i)] = run (i); });
    for (auto& t : threads)
        t.join();
    int differ = 0;
    for (std::size_t i = 0; i < 8; ++i)
        differ += sameBits (alone[i].left, together[i].left) && sameBits (alone[i].right, together[i].right) ? 0 : 1;
    std::printf ("  8 instances: %d differ from running alone\n", differ);
    CHECK (differ == 0);
}

TEST_CASE (p17_output_level_through_the_plug_in)
{
    const auto quiet = [] (Host& h)
    {
        h.set ("l1_osc1_level", 20.0f);
        h.prepare (48000.0);
        h.on (60);
        h.seconds (0.5);
    };
    Host reference, moved;
    quiet (reference);
    quiet (moved);
    reference.seconds (1.0);
    moved.set ("global_output_level", -6.0f);
    const auto down = moved.seconds (0.5);
    moved.set ("global_output_level", 0.0f);
    moved.seconds (0.5);
    const double level = toDb (rms (moved.left, down + 4800, down + 24000) / rms (reference.left, down + 4800, down + 24000));
    CHECK (std::abs (level + 6.0) <= 0.01);
    const auto settled = down + 24000 + 480;              // 0 dB again, after the ramp
    int differ = 0;
    for (std::size_t i = settled; i < moved.left.size(); ++i)
        differ += moved.left[i] != reference.left[i] ? 1 : 0;
    std::printf ("  -6 dB measured %.5f dB; back at 0 dB, %d samples differ from never having moved\n", level, differ);
    CHECK (differ == 0);

    moved.set ("global_output_level", -60.0f);
    const auto off = moved.seconds (0.5);
    // After the 5 ms ramp and the multiband's 5 ms lookahead (240 + 240 samples).
    CHECK (peak (moved.left, off + 480, moved.left.size()) == 0.0);
    CHECK (peak (moved.right, off + 480, moved.right.size()) == 0.0);
    CHECK (peak (moved.left, off + 240, off + 360) > 0.0);  // it ramps down, it does not cut
}

//   plugin_tests           everything
//   plugin_tests quick     without P11 and P12, which take minutes under sanitizers
int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1 && std::string (argv[1]) == "quick")
    {
        std::vector<testing_::Case> keep;
        for (const auto& c : testing_::cases())
        {
            const std::string name = c.name;
            if (name.rfind ("p11", 0) != 0 && name.rfind ("p12", 0) != 0)
                keep.push_back (c);
        }
        testing_::cases() = keep;
    }
    return testing_::runAll();
}
