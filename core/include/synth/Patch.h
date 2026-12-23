#pragma once
// The patch model: fixed-size plain data, with no heap storage. This lets it be copied
// between threads without allocation (D014). The only pointers are to built wavetables,
// which are not owned here and never change; whoever publishes a patch keeps them alive.
// HOW TO CHANGE a control: add it here, clamp it in Patch.cpp, then use it in the engine.
#include <cstddef>
#include "synth/Envelope.h"
#include "synth/Filters.h"
#include "synth/Lfo.h"
#include "synth/MultibandLimiter.h"
#include "synth/Oscillator.h"
#include "synth/WaveTable.h"

#include <array>
#include <type_traits>

namespace synth
{
constexpr int numLayers = 3, numOscillators = 3, numEnvelopes = 3, numLfos = 4, numRoutes = 64;
constexpr int maxPool = 32, maxUnison = 8;

enum class ModSource : int
{
    none = 0,
    envelope1, envelope2, envelope3,
    lfo1, lfo2, lfo3, lfo4,
    velocity, key, modWheel, pitchBend, channelPressure, polyPressure,
    // F22, the X/Y pad. HOW TO CHANGE: add new entries here, at the end.
    padX, padY,
    count
};
constexpr int numModSources = static_cast<int> (ModSource::count);

inline bool isTwoSided (ModSource s) noexcept
{
    return (s >= ModSource::lfo1 && s <= ModSource::lfo4) || s == ModSource::key || s == ModSource::pitchBend
           || s == ModSource::padX || s == ModSource::padY;
}

enum class ModDest : int
{
    none = 0,
    osc1Pitch, osc2Pitch, osc3Pitch,
    osc1Shape, osc2Shape, osc3Shape,
    osc1Width, osc2Width, osc3Width,
    osc1Level, osc2Level, osc3Level,
    noiseLevel, mixerDrive,
    svfCutoff, ladderCutoff, svfResonance, ladderResonance,
    ampLevel, pan,
    lfo1Rate, lfo2Rate, lfo3Rate, lfo4Rate,
    // F11 and F12. HOW TO CHANGE: add new entries here, at the end.
    osc1Position, osc2Position, osc3Position,
    osc1Fm, osc2Fm, osc3Fm,
    count
};
constexpr int numModDests = static_cast<int> (ModDest::count);

struct Route
{
    ModSource source = ModSource::none;
    ModDest   dest = ModDest::none;
    ModSource via = ModSource::none;     // optional second controller: scales the depth 0..1
    float     depth = 0.0f;              // -1..+1
};

// F11: what an oscillator reads. `analog` uses the F01 waveform switch.
enum class OscSource : int { analog = 0, drawn = 1, wavetable = 2 };
constexpr int numOscSources = 3;

struct OscillatorSettings
{

    Waveform wave = Waveform::saw;
    int   octave = 0;                    // -2..+2 for 32' 16' 8' 4' 2'
    float semitones = 0.0f;              // -7..+7
    float shape = 0.0f;                  // 0..1, triangle only
    float width = 0.5f;                  // 0.05..0.95, pulse only
    bool  sync = false;                  // oscillators 2 and 3 only
    float level = 0.0f;                  // 0..1
    // F11 and F12
    OscSource source = OscSource::analog;
    const WaveTable* table = nullptr;    // for drawn and wavetable; null plays the analog wave (the plug-in gives a sine)
    float position = 0.0f;               // 0..1 through the wavetable's frames
    int   fmFrom = 0;                    // F12: 0 off, or oscillator 1..3 (not itself)
    float fmAmount = 0.0f;               // 0..1
};

struct FilterSettings
{
    bool  on = true;
    float cutoffHz = 20000.0f;
    float resonance = 0.0f;              // 0..1
    float keyTracking = 0.0f;            // 0..2 (0% to 200%)
    float envelopeAmount = 0.0f;         // envelope 2, -1..+1 = -5..+5 octaves
    float fmAmount = 0.0f;               // F12: 0..1, from the layer's filter FM source
};

struct LfoSettings
{
    LfoWave wave = LfoWave::sine;
    float rateHz = 2.0f;
    bool  sync = false;
    int   division = 5;                  // index into syncQuarters (5 = 1/4)
    // F13
    float variation = 0.0f;              // 0..1: each cycle's speed and size differ at random
    float delaySeconds = 0.0f;           // 0..10: silent and still until this long after note-on
    float fadeInSeconds = 0.0f;          // 0..10
    float fadeOutSeconds = 0.0f;         // 0..10 after key release; 0 means no fade out
};

// F14 and F15, per layer. The order is fixed (D112): saturation, low-pass and ring
// modulator at the voice rate; then phaser, delay, delay 2 and chorus or flanger at the
// host rate. (1.3 replaced the pattern filter and the tracking oscillator, effects 6 and 7,
// with delay 2, D069.)
enum class SaturationType : int { off = 0, valve = 1, transformer = 2 };
constexpr int numSaturationTypes = 3;

// The delay filters (both delays) and the reverb filters: 12 dB/octave, in Hz. At the end
// of their range they are off.
constexpr float minLowCutHz = 20.0f, maxLowCutHz = 2000.0f, minHighCutHz = 1000.0f, maxHighCutHz = 20000.0f;

// Delay 2's lengths, in quarter notes: 1 bar to 1/32, dotted and triplet.
// HOW TO CHANGE: add entries at the END only (saved patches store the index).
constexpr double delay2Quarters[] = {
    4.0, 2.0, 1.0, 0.5, 0.25, 0.125,                        // 1 bar, 1/2 to 1/32
    3.0, 1.5, 0.75, 0.375, 0.1875,                          // dotted 1/2 to 1/32
    4.0 / 3.0, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 1.0 / 12.0  // triplet 1/2 to 1/32
};
constexpr int numDelay2Divisions = static_cast<int> (sizeof (delay2Quarters) / sizeof (delay2Quarters[0]));
constexpr float maxDelay2Seconds = 4.0f;            // a longer synced length is halved until it fits
constexpr float maxDelay2ModMs = 10.0f;             // depth 100%: the time swings this far either way

struct EffectSettings
{
    SaturationType saturation = SaturationType::off;
    float saturationDrive = 0.3f, saturationMix = 1.0f;                      // 0..1

    bool  lowPassOn = false;
    float lowPassCutoffHz = 20000.0f, lowPassResonance = 0.0f;               // 20..20000, 0..1

    bool  ringOn = false;
    float ringHz = 200.0f, ringMix = 0.5f;                                   // 1..5000

    bool  phaserOn = false;
    float phaserRateHz = 0.5f, phaserDepth = 0.5f, phaserFeedback = 0.3f, phaserMix = 0.5f;  // feedback -0.9..0.9

    bool  delayOn = false, delaySync = false;
    float delaySeconds = 0.375f, delayFeedback = 0.3f, delayMix = 0.25f;     // 0.001..2, 0..0.95
    int   delayDivision = 6;             // index into syncQuarters (6 = 1/8)

    float delayLowCutHz = minLowCutHz, delayHighCutHz = maxHighCutHz;       // in the feedback path

    // Delay 2: a modulated delay (effect 6).
    bool  delay2On = false, delay2Sync = true, delay2PingPong = false;
    int   delay2Division = 8;            // index into delay2Quarters (8 = 1/8 dotted)
    float delay2Seconds = 0.3f;          // 0.001..4, when sync is off
    float delay2Feedback = 0.35f, delay2Mix = 0.25f;                        // 0..0.95, 0..1
    float delay2LowCutHz = minLowCutHz, delay2HighCutHz = maxHighCutHz;     // in the feedback path
    int   delay2ModDivision = 3;         // index into syncQuarters (3 = 1 bar): one LFO cycle
    float delay2ModDepth = 0.0f;         // 0..1 of maxDelay2ModMs
    float delay2Duck = 0.0f;             // 0..1: how far the echoes dip while the layer plays

    bool  chorusOn = false, flanger = false;
    float chorusRateHz = 0.8f, chorusDepth = 0.5f, chorusFeedback = 0.0f, chorusMix = 0.5f;  // feedback -0.9..0.9
    // The tube stage, first in the voice-rate chain (synth/Tube.h).
    int   tubeType = 0;                  // 0 off, or voicing 1..20
    float tubeSaturation = 1.0f, tubeWarmth = 0.0f, tubeColour = 0.0f;       // 0..2, 0..1, -1..+1
};

// F17, one per layer (D111).
enum class ArpMode : int { up = 0, down, upDown, asPlayed, random, chord };
constexpr int numArpModes = 6, numArpSteps = 16, maxArpOctaves = 4;
enum class ArpStep : int { play = 0, rest, tie, ratchet2, ratchet3, ratchet4 };
constexpr int numArpStepKinds = 6;
// Step lengths in quarter notes: 1/4, 1/4 triplet, 1/8, 1/8 triplet, 1/16, 1/16 triplet, 1/32.
constexpr double arpQuarters[] = { 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
constexpr int numArpRates = 7;

struct ArpSettings
{
    bool    on = false, hold = false;
    ArpMode mode = ArpMode::up;
    int     rate = 4;                    // index into arpQuarters (4 = 1/16)
    int     octaves = 1;
    float   gate = 0.5f;                 // 0.05..1 of a step
    int     length = numArpSteps;        // 1..16 steps of the lane
    std::array<ArpStep, numArpSteps> step {};
};

enum class VoiceMode : int { poly = 0, mono = 1, legato = 2 };

struct LayerSettings
{
    bool enabled = false;
    std::array<OscillatorSettings, numOscillators> osc {};
    float noiseLevel = 0.0f;
    float drive = 0.0f;
    FilterSettings svf {}, ladder {};
    SvfMode svfMode = SvfMode::lowPass;
    bool parallel = false;
    std::array<EnvelopeSettings, numEnvelopes> env {};
    float velocitySensitivity = 0.5f;
    std::array<LfoSettings, numLfos> lfo {};
    std::array<Route, numRoutes> routes {};
    VoiceMode mode = VoiceMode::poly;
    int   unison = 1;                    // 1..8
    float detuneCents = 10.0f;           // 0..100
    float glideSeconds = 0.0f;           // 0..10
    int   filterFmFrom = 0;              // F12: 0 off, or oscillator 1..3
    // F09
    float levelDb = 0.0f;                // -60 (off) to +6
    float pan = 0.0f;                    // -1..+1
    bool  mute = false, solo = false;
    int   keyLow = 0, keyHigh = 127;     // MIDI notes; low above high plays nothing
    EffectSettings fx {};
    ArpSettings arp {};

    LayerSettings() { osc[0].level = 0.7f; }
};

// F16, the master reverb.
enum class ReverbType : int { room = 0, hall, plate, shimmer, space };
constexpr int numReverbTypes = 5;
constexpr int numImpulses = 120;         // the IR list: picked at random from the IR folder

struct ReverbSettings
{
    bool       on = false;
    ReverbType type = ReverbType::room;
    float      decaySeconds = 2.0f;      // 0.1..30
    float      mix = 0.2f;               // 0..1
    float      lowCutHz = minLowCutHz, highCutHz = maxHighCutHz;   // on the wet sound only
    bool       impulse = false;          // the IR (convolution) engine instead of the type
    int        impulseIndex = 0;         // 0..numImpulses-1 in the IR list
};

// F19.
enum class ClockSource : int { host = 0, automatic, midi, internal };
constexpr int numClockSources = 4;

// F18, one sequencer shared by every layer (D111).
constexpr int numSequencerSteps = 16, numSnapshots = 4;
enum class SequencerMode : int { notes = 0, gateArp = 1 };

struct SequencerStep
{
    int  transpose = 0;                  // -24..+24 semitones
    bool gate = true;
    int  snapshot = 0;                   // 0 none, or snapshot 1..4
};

struct SequencerSettings
{
    bool          on = false;
    SequencerMode mode = SequencerMode::notes;
    int           steps = numSequencerSteps;     // 1..16
    int           rate = 4;                      // index into arpQuarters
    float         gateLength = 0.5f;             // 0.05..1 of a step
    float         slewSeconds = 0.05f;           // 0..2, for the snapshot lane
    bool          keyTranspose = true;
    std::array<SequencerStep, numSequencerSteps> step {};
};

// The sound controls a snapshot holds, for each layer (F18). Only controls that can move
// smoothly are held.
constexpr int numSnapshotValues = 23;
struct Snapshot
{
    bool captured = false;
    std::array<std::array<float, numSnapshotValues>, numLayers> value {};
    void capture (const std::array<struct LayerSettings, numLayers>&) noexcept;
    static void restore (const std::array<float, numSnapshotValues>&, struct LayerSettings&) noexcept;
};

struct Patch
{
    ReverbSettings reverb {};
    ClockSource clockSource = ClockSource::host;
    float internalTempo = 120.0f;        // 20..300
    SequencerSettings sequencer {};
    std::array<Snapshot, numSnapshots> snapshots {};

    std::array<LayerSettings, numLayers> layer {};
    int   voicePool = 16;                // 8, 16 or 32. A session setting, not automatable
    float bendRange = 2.0f;              // 0..24 semitones
    float padX = 0.0f, padY = 0.0f;      // F22: the X/Y pad, -1..+1
    float outputLevelDb = 0.0f;          // -60 (off) to +6, applied before the multiband
    MultibandSettings multiband {};      // output multiband compressor, the last stage

    Patch() { layer[0].enabled = true; }

    // Forces every value into its range. Non-finite numbers become the default.
    void sanitise() noexcept;
};

static_assert (std::is_trivially_copyable<Patch>::value, "Patch must stay plain data");
} // namespace synth
