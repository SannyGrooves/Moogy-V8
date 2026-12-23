// What Phases 4 to 21 added to the plug-in around the engine: waves (F11), routes on
// every layer, snapshots (F18), the live picture (Phase 4, V04 and V05) and clock
// sources (F19). Driven without a real host.
#include "PluginRig.h"
#include "TestHarness.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace testutil;
using namespace synth;

namespace
{
    struct TempFolder
    {
        juce::File folder = juce::File::createTempFile ("phases");
        TempFolder()  { folder.createDirectory(); }
        ~TempFolder() { folder.deleteRecursively(); }
    };

    // A mono 16-bit PCM WAV file of `frames` sawtooth-like frames of 2048 samples, plus
    // `extra` samples that make the length wrong.
    juce::MemoryBlock wav (int frames, int extra = 0)
    {
        const int count = frames * waveFrameSize + extra;
        juce::MemoryBlock block;
        juce::MemoryOutputStream out (block, false);
        out.write ("RIFF", 4);
        out.writeInt (36 + count * 2);
        out.write ("WAVEfmt ", 8);
        out.writeInt (16);
        out.writeShort (1);
        out.writeShort (1);
        out.writeInt (48000);
        out.writeInt (96000);
        out.writeShort (2);
        out.writeShort (16);
        out.write ("data", 4);
        out.writeInt (count * 2);
        for (int i = 0; i < count; ++i)
        {
            const int frame = i / waveFrameSize;
            const double phase = (i % waveFrameSize) / static_cast<double> (waveFrameSize);
            out.writeShort (static_cast<short> (std::lround (20000.0 * (2.0 * phase - 1.0) / (1 + frame))));
        }
        out.flush();
        return block;
    }

    std::shared_ptr<const WaveData> noiseWave (int seed, int frames = 1)
    {
        PatchMaker make (static_cast<std::uint64_t> (seed));
        auto w = std::make_shared<WaveData>();
        w->samples.resize (static_cast<std::size_t> (frames * waveFrameSize));
        for (auto& x : w->samples)
            x = static_cast<std::int16_t> (make.pick (20001) - 10000);
        return w;
    }

    float valueOf (SynthProcessor& p, const std::string& id)
    {
        return p.currentValues()[static_cast<std::size_t> (indexOf (id))];
    }

    std::vector<float> noteOf (Host& h)
    {
        h.left.clear();
        h.right.clear();
        h.prepare (48000.0);
        h.on (57);
        h.seconds (0.5);
        return h.left;
    }

    struct Head final : juce::AudioPlayHead
    {
        bool giveTempo = true, playing = false;
        double bpm = 90.0, quarters = 0.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            if (giveTempo)
                info.setBpm (bpm);
            info.setIsPlaying (playing);
            info.setPpqPosition (quarters);
            return info;
        }
    };
}

// ---------------------------------------------------------------- Waves (F11)

TEST_CASE (f11_waves_and_snapshots_survive_a_preset_and_a_project)
{
    TempFolder temp;
    Host a;
    a.plugin->setPresetFolder (temp.folder);
    const auto asSine = noteOf (a);
    CHECK (a.plugin->setWave (0, 0, noiseWave (1, 3), 2, "Draw wave"));
    CHECK (a.plugin->setWave (2, 1, noiseWave (2), 1, "Draw wave"));
    CHECK (valueOf (*a.plugin, "l1_osc1_type") == 2.0f && valueOf (*a.plugin, "l3_osc2_type") == 1.0f);
    a.set ("l1_svf_cutoff", 3000.0f);
    CHECK (a.plugin->captureSnapshot (3));
    const auto asDrawn = noteOf (a);
    CHECK (! sameBits (asDrawn, asSine));
    CHECK (a.plugin->savePreset ("Drawn", false) == SynthProcessor::SaveOutcome::saved);
    CHECK (! a.plugin->presetModified());
    const auto sound = a.plugin->soundData();

    Host b;                                                     // by preset
    b.plugin->setPresetFolder (temp.folder);
    CHECK (b.plugin->loadPreset ("Drawn"));
    CHECK (b.plugin->soundData() == sound);
    CHECK (sameBits (noteOf (b), asDrawn));

    juce::MemoryBlock project;                                  // by project
    a.plugin->getStateInformation (project);
    Host c;
    c.plugin->setStateInformation (project.getData(), static_cast<int> (project.getSize()));
    CHECK (c.plugin->loadMessage().isEmpty());
    CHECK (c.plugin->soundData() == sound);
    CHECK (sameBits (noteOf (c), asDrawn));

    // A wave change alone marks the preset, and undoing it clears the mark.
    CHECK (b.plugin->setWave (1, 2, noiseWave (3), -1, "Draw wave"));
    CHECK (b.plugin->presetModified());
    CHECK (b.plugin->undo());
    CHECK (! b.plugin->presetModified() && b.plugin->soundData() == sound);
    // Init takes the waves and snapshots away, and one undo brings them back.
    b.plugin->initPatch();
    CHECK (b.plugin->soundData() == SoundData());
    CHECK (b.plugin->undo());
    CHECK (b.plugin->soundData() == sound);
}

TEST_CASE (f11_a_drawn_wave_is_one_undo_step_with_its_type)
{
    Host h;
    auto& p = *h.plugin;
    const auto wave = noiseWave (4);
    CHECK (! p.setWave (3, 0, wave, 1, "x") && ! p.setWave (0, 3, wave, 1, "x") && ! p.setWave (-1, 0, wave, 1, "x"));
    CHECK (! p.setWave (0, 0, std::make_shared<WaveData>(), 1, "x"));       // not a whole frame
    CHECK (! p.setWave (0, 0, wave, 3, "x"));
    CHECK (! p.canUndo());
    CHECK (p.setWave (0, 0, wave, 1, "Draw wave"));
    CHECK (p.undoName() == "Draw wave" && valueOf (p, "l1_osc1_type") == 1.0f);
    CHECK (! p.setWave (0, 0, std::make_shared<WaveData> (*wave), 1, "Draw wave"));   // nothing changed
    CHECK (p.undo());
    CHECK (p.wave (0, 0) == nullptr && valueOf (p, "l1_osc1_type") == 0.0f && ! p.canUndo());
    CHECK (p.redo());
    CHECK (p.wave (0, 0) != nullptr && *p.wave (0, 0) == *wave && valueOf (p, "l1_osc1_type") == 1.0f);
}

TEST_CASE (f11_a_replaced_wave_table_is_kept_until_audio_has_finished_with_it)
{
    Host h (48000.0);
    auto& p = *h.plugin;
    CHECK (p.setWave (0, 0, noiseWave (10), 1, "w"));
    h.process (512);
    h.on (45);
    CHECK (p.retiredWaveCount() == 0);                  // the first replaced the shared sine
    CHECK (p.setWave (0, 0, noiseWave (11), -1, "w"));
    CHECK (p.retiredWaveCount() == 1);
    p.releaseRetiredWaves();
    CHECK (p.retiredWaveCount() == 1);                  // audio has not seen the change
    h.process (64);
    p.releaseRetiredWaves();
    CHECK (p.retiredWaveCount() == 1);                  // seen, but the crossfade time not over
    h.seconds (0.2);
    p.releaseRetiredWaves();
    CHECK (p.retiredWaveCount() == 0);
    // Without audio running, prepare is the point after which they can go.
    CHECK (p.setWave (0, 0, noiseWave (12), -1, "w"));
    CHECK (p.retiredWaveCount() == 1);
    h.prepare (48000.0);
    CHECK (p.retiredWaveCount() == 0);
}

// For AddressSanitizer and ThreadSanitizer: waves are replaced and freed while audio plays.
TEST_CASE (f11_waves_can_be_replaced_while_audio_plays)
{
    Host h (48000.0);
    auto& p = *h.plugin;
    p.setWave (0, 0, noiseWave (20), 1, "w");
    std::atomic<bool> done { false };
    std::atomic<long> blocks { 0 };
    long nonFinite = 0;
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buffer (2, 128);
        while (! done.load())
        {
            juce::MidiBuffer midi;
            if (blocks.load() % 20 == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 40 + static_cast<int> (blocks.load() % 30), (juce::uint8) 100), 0);
            p.processBlock (buffer, midi);
            for (int i = 0; i < 128; ++i)
                nonFinite += std::isfinite (buffer.getSample (0, i)) ? 0 : 1;
            blocks.fetch_add (1);
        }
    });
    const auto first = noiseWave (21, 2), second = noiseWave (22);
    for (int i = 0; i < 150; ++i)
    {
        const long seen = blocks.load();
        while (blocks.load() < seen + 2)
            std::this_thread::yield();
        if (i % 7 == 6)       p.initPatch();
        else if (i % 5 == 4)  p.undo();
        else                  p.setWave (0, i % 3, (i % 2 != 0) ? first : second, 2, "w");
        p.releaseRetiredWaves();
    }
    // Let the audio side catch up, then everything old can be freed.
    const long seen = blocks.load();
    while (blocks.load() < seen + 200)
    {
        p.releaseRetiredWaves();
        std::this_thread::yield();
    }
    done = true;
    audio.join();
    h.seconds (0.3);
    p.releaseRetiredWaves();
    std::printf ("  150 wave changes during %ld blocks: %ld non-finite samples, %d tables still waiting\n",
                 blocks.load(), nonFinite, p.retiredWaveCount());
    CHECK (nonFinite == 0);
    CHECK (p.retiredWaveCount() == 0);
}

TEST_CASE (f11_importing_a_wav_file)
{
    TempFolder temp;
    Host h;
    auto& p = *h.plugin;
    const auto write = [&temp] (const char* name, const juce::MemoryBlock& bytes)
    {
        const auto file = temp.folder.getChildFile (name);
        file.replaceWithData (bytes.getData(), bytes.getSize());
        return file;
    };
    const auto one = write ("one.wav", wav (1)), four = write ("four.wav", wav (4));
    CHECK (p.importWavetable (0, 1, one));
    CHECK (valueOf (p, "l1_osc2_type") == 1.0f && p.wave (0, 1)->frames() == 1);
    CHECK (p.importWavetable (1, 0, four));
    CHECK (valueOf (p, "l2_osc1_type") == 2.0f && p.wave (1, 0)->frames() == 4);
    CHECK (p.loadMessage().contains ("4 frames") && p.undoName() == "Import wave");

    const auto before = p.soundData();
    const auto step = p.undoName();
    const auto values = p.currentValues();
    const std::string text = "not audio at all, just text that is long enough";
    temp.folder.getChildFile ("folder.wav").createDirectory();
    juce::MemoryBlock cut = wav (1);
    cut.setSize (cut.getSize() / 2);
    juce::MemoryBlock huge (maximumWavBytes + 1, true);
    const juce::File bad[] = {
        temp.folder.getChildFile ("missing.wav"), temp.folder.getChildFile ("folder.wav"),
        write ("empty.wav", {}), write ("text.wav", juce::MemoryBlock (text.data(), text.size())),
        write ("cut.wav", cut), write ("odd.wav", wav (1, 5)), write ("long.wav", wav (257)),
        write ("huge.wav", huge) };
    for (const auto& file : bad)
    {
        const int messages = p.messageNumber();
        const bool refused = ! p.importWavetable (0, 0, file) && p.messageNumber() > messages
                             && p.loadMessage().contains ("Nothing was changed");
        if (! refused)
            std::printf ("  not refused cleanly: %s (%s)\n", file.getFileName().toRawUTF8(), p.loadMessage().toRawUTF8());
        CHECK (refused);
    }
    CHECK (p.soundData() == before && p.undoName() == step && p.currentValues() == values);
}

// ---------------------------------------------------------------- Routes on every layer

TEST_CASE (f02_routes_can_be_edited_on_every_layer)
{
    Host h;
    auto& p = *h.plugin;
    CHECK (p.lowestFreeRouteSlot (1) == 0);
    CHECK (p.addRoute (0, { ModSource::lfo1, ModDest::pan, ModSource::none }, 1, 25.0f));
    CHECK (p.route (0, 1).isUsed() && ! p.route (0, 0).isUsed() && ! p.route (0, 2).isUsed());
    CHECK (valueOf (p, "l2_route01_depth") == 25.0f && valueOf (p, "l1_route01_depth") == 0.0f);
    CHECK (p.undoName() == "Add layer 2 route 1");
    CHECK (p.lowestFreeRouteSlot (1) == 1 && p.lowestFreeRouteSlot (0) == 0 && p.routeCount() == 1);
    CHECK (p.changeRoute (0, { ModSource::lfo2, ModDest::svfCutoff, ModSource::none }, 1));
    CHECK (p.route (0, 1).source == ModSource::lfo2 && valueOf (p, "l2_route01_depth") == 25.0f);
    CHECK (p.addRoute (63, { ModSource::velocity, ModDest::pan, ModSource::none }, 2, -40.0f));
    CHECK (p.removeRoute (0, 1));
    CHECK (! p.route (0, 1).isUsed() && valueOf (p, "l2_route01_depth") == 0.0f && p.route (63, 2).isUsed());
    CHECK (p.undo());
    CHECK (p.route (0, 1).isUsed() && valueOf (p, "l2_route01_depth") == 25.0f);
    while (p.canUndo())
        p.undo();
    CHECK (p.routeTable() == RouteTable {});
    for (int layer : { -1, 3 })
        CHECK (! p.addRoute (0, { ModSource::lfo1, ModDest::pan, ModSource::none }, layer));
}

// ---------------------------------------------------------------- Snapshots (F18)

TEST_CASE (f18_capture_and_clear_are_undo_steps)
{
    Host h;
    auto& p = *h.plugin;
    CHECK (! p.captureSnapshot (-1) && ! p.captureSnapshot (numSnapshots) && ! p.clearSnapshot (0));
    h.set ("l1_svf_cutoff", 700.0f);
    CHECK (p.captureSnapshot (0) && p.snapshotCaptured (0) && ! p.snapshotCaptured (1));
    const auto first = p.soundData().snapshots[0];
    CHECK (! p.captureSnapshot (0));                    // the same again: no step
    h.set ("l1_svf_cutoff", 7000.0f);
    CHECK (p.captureSnapshot (0));
    CHECK (! (p.soundData().snapshots[0].value == first.value));
    CHECK (p.undo());
    CHECK (p.soundData().snapshots[0].value == first.value);
    CHECK (p.clearSnapshot (0) && ! p.snapshotCaptured (0));
    CHECK (p.undo() && p.snapshotCaptured (0));
    // Capturing changes no control.
    CHECK (std::abs (valueOf (p, "l1_svf_cutoff") - 7000.0f) < 0.1f);
}

// ---------------------------------------------------------------- The live picture

TEST_CASE (v04_nothing_is_published_while_the_screen_is_hidden)
{
    Host h (48000.0);
    auto& p = *h.plugin;
    DisplaySnapshot picture;
    h.on (57);
    long published = 0;
    for (int block = 0; block < 10000; ++block)
    {
        h.process (32);
        published += p.readDisplay (picture) ? 1 : 0;
    }
    std::printf ("  10000 hidden blocks: %ld pictures\n", published);
    CHECK (published == 0);
    p.setDisplayState (true, 0);
    h.process (32);
    CHECK (p.readDisplay (picture) && picture.voice && picture.layer == 0 && picture.counter == 1);
    CHECK (! p.readDisplay (picture));                  // nothing new
    p.setDisplayState (true, 7);                        // limited to a real layer
    h.process (32);
    CHECK (p.readDisplay (picture) && picture.layer == 2);
    p.setDisplayState (false, 0);
    h.process (32);
    CHECK (! p.readDisplay (picture));
}

// V05, meant for ThreadSanitizer too.
TEST_CASE (v05_pictures_stay_whole_across_threads)
{
    Host h (48000.0);
    auto& p = *h.plugin;
    h.set ("l1_arp_on", 1.0f);
    h.set ("global_seq_on", 1.0f);
    p.setDisplayState (true, 0);
    std::atomic<bool> done { false };
    std::thread audio ([&]
    {
        juce::AudioBuffer<float> buffer (2, 8);
        for (int block = 0; block < 100000; ++block)
        {
            juce::MidiBuffer midi;
            if (block % 700 == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 40 + block / 700 % 30, (juce::uint8) 100), 0);
            p.processBlock (buffer, midi);
        }
        done = true;
    });
    DisplaySnapshot picture;
    long seen = 0, bad = 0;
    unsigned last = 0;
    const auto look = [&]
    {
        if (! p.readDisplay (picture))
            return;
        ++seen;
        bool good = picture.counter > last && picture.layer >= 0 && picture.layer < numLayers
                    && std::isfinite (picture.tempo) && std::isfinite (picture.outputPeakDb);
        for (float v : picture.destination) good = good && std::isfinite (v);
        for (float v : picture.source)      good = good && std::isfinite (v) && std::abs (v) <= 1.001f;
        for (float v : picture.route)       good = good && std::isfinite (v);
        bad += good ? 0 : 1;
        last = picture.counter;
    };
    while (! done.load())
    {
        look();
        p.setDisplayState (true, static_cast<int> (seen % 3));
    }
    audio.join();
    look();
    std::printf ("  %u pictures written, %ld read, %ld damaged or out of order\n", last, seen, bad);
    CHECK (last == 100000);
    CHECK (seen > 0 && bad == 0);
}

// ---------------------------------------------------------------- Clock sources (F19)

TEST_CASE (f19_clock_sources_through_the_plug_in)
{
    Head head;
    Host h (48000.0);
    auto& p = *h.plugin;
    p.setPlayHead (&head);
    h.set ("global_tempo", 150.0f);
    h.process (512);
    CHECK (p.clockInUse() == ClockSource::host && p.tempoComesFromHost());
    CHECK (std::abs (p.tempoShown() - 90.0f) < 1.0e-3f);
    head.giveTempo = false;                             // no host tempo: the internal one
    h.process (512);
    CHECK (p.clockInUse() == ClockSource::internal && ! p.tempoComesFromHost());
    CHECK (std::abs (p.tempoShown() - 150.0f) < 1.0e-3f);
    head.giveTempo = true;
    h.set ("global_clock_source", 3.0f);                // internal only
    h.process (512);
    CHECK (p.clockInUse() == ClockSource::internal && std::abs (p.tempoShown() - 150.0f) < 1.0e-3f);

    // MIDI clock at 125 BPM: a tick every 960 samples at 48 kHz.
    h.set ("global_clock_source", 2.0f);
    h.process (512);
    CHECK (! p.midiClockPresent() && p.clockInUse() == ClockSource::internal);
    std::vector<Midi> ticks { { 0, 0xFA, 0, 0 } };
    for (int at = 0; at < 96000; at += 960)
        ticks.push_back ({ at, 0xF8, 0, 0 });
    for (std::size_t next = 0, done = 0; done < 96000; done += 512)
    {
        juce::MidiBuffer midi;
        for (; next < ticks.size() && ticks[next].at < static_cast<int> (done) + 512; ++next)
        {
            const auto status = static_cast<juce::uint8> (ticks[next].status);
            midi.addEvent (&status, 1, ticks[next].at - static_cast<int> (done));
        }
        h.process (512, midi);
    }
    std::printf ("  MIDI clock sent at 125 BPM through the plug-in reads %.3f\n", p.tempoShown());
    CHECK (p.midiClockPresent() && p.clockInUse() == ClockSource::midi);
    CHECK (std::abs (p.tempoShown() - 125.0f) < 0.2f);
    h.seconds (1.0);                                    // the ticks stop
    CHECK (! p.midiClockPresent() && p.clockInUse() == ClockSource::internal);
}

TEST_CASE (the_tail_includes_delay_repeats_and_reverb)
{
    Host h;
    auto& p = *h.plugin;
    const double dry = p.getTailLengthSeconds();
    h.set ("l1_delay_on", 1.0f);
    h.set ("l1_delay_sync", 0.0f);
    h.set ("l1_delay_time", 0.5f);
    h.set ("l1_delay_feedback", 50.0f);                  // ten repeats to -60 dB
    CHECK (std::abs (p.getTailLengthSeconds() - (dry + 0.5 * 11.0)) < 0.01);
    h.set ("global_reverb_on", 1.0f);
    h.set ("global_reverb_decay", 3.0f);
    CHECK (std::abs (p.getTailLengthSeconds() - (dry + 0.5 * 11.0 + 3.0)) < 0.01);
    h.set ("l1_on", 0.0f);
    CHECK (std::abs (p.getTailLengthSeconds() - (3.0 + synth::MultibandLimiter::letGoSeconds)) < 0.01);
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI init;
    return testing_::runAll();
}
