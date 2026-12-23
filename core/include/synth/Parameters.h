#pragma once
// The parameter list. First the Phase 2 list, unchanged (137 for layer 1 and 4 global,
// docs/PHASE_2_PLAN.md section 1); then what Phases 4 to 21 added: 87 more for layer 1 (97 before 1.3),
// all 224 again for layers 2 and 3, and 61 global ones; then the two X/Y pad controls; then the
// four tube controls of layer 1, 2 and 3; then the 26 output multiband controls; then 14
// delay controls of layer 1, 2 and 3 and 4 reverb controls (1.3, D069).
//
// RELEASE RULES (D016): an ID is permanent, a choice list is frozen, and a mapping decides
// how saved automation plays. Never change them once a build has been shared. New
// parameters get new IDs and a higher versionHint.
// HOW TO CHANGE the list: edit Parameters.cpp, then tests/golden/parameters.txt on purpose.
#include "synth/Patch.h"

#include <cstring>
#include <string>
#include <vector>

namespace synth::params
{
// The two limiter parameters (global_limiter_ceiling, global_limiter_release) were removed
// in 1.3 with the limiter. Their IDs are never reused (D016); files that have them still load.
constexpr int numOriginalLayerParameters = 137, numOriginalGlobalParameters = 2;
constexpr int numOriginalParameters = numOriginalLayerParameters + numOriginalGlobalParameters;
// 1.3 also removed the pattern filter (6) and tracking oscillator (4) controls of each
// layer: 97 added layer parameters became 87 (D069).
constexpr int numAddedLayerParameters = 87, numAddedGlobalParameters = 61;
constexpr int numPadParameters = 2;                       // Phase 24, at the very end
constexpr int numTubeParameters = 4;                      // each layer, after the pad's two
constexpr int numMultibandParameters = 10 + numMultibandBands; // global, after the tube's
constexpr int numDelayAdditionParameters = 14;            // each layer, after the multiband's
constexpr int numReverbAdditionParameters = 4;            // global, at the very end
constexpr int numLayerParameters = numOriginalLayerParameters + numAddedLayerParameters;   // each layer
constexpr int count = numOriginalParameters + numAddedLayerParameters + 2 * numLayerParameters
                      + numAddedGlobalParameters + numPadParameters + numLayers * numTubeParameters
                      + numMultibandParameters + numLayers * numDelayAdditionParameters + numReverbAdditionParameters;
static_assert (count == 821, "the parameter list changed: check the golden file");

enum class Mapping { linear, log, cubic, steps };

// `lean` is a two-sided percentage shown as LO and HI (the tube's colour).
// `ratio` is a compressor ratio, shown as 4.0:1.
enum class Unit { none, percent, semitones, hertz, seconds, cents, decibels, ceilingDb, milliseconds, voices, bpm, note, lean, ratio };

// Which engine field a parameter drives. `index` in Info picks the oscillator, filter
// (0 state-variable, 1 ladder), envelope, LFO, route, arpeggiator step or sequencer step.
enum class Field
{
    oscWave, oscOctave, oscFreq, oscShape, oscWidth, oscSync, oscLevel,
    noiseLevel, mixerDrive,
    filterOn, svfMode, filterCutoff, filterResonance, filterKeyTracking, filterEnvelope, filterRouting,
    envDelay, envHold, envAttack, envDecay, envSustain, envRelease,
    velocitySensitivity,
    lfoWave, lfoRate, lfoSync, lfoDivision,
    voiceMode, unison, detune, glide,
    routeDepth,
    bendRange, outputLevel,
    // Added with Phases 4 to 21
    layerOn, layerLevel, layerPan, layerMute, layerSolo, keyLow, keyHigh,
    oscType, oscPosition, oscFmFrom, oscFm, filterFmFrom, filterFm,
    lfoVariation, lfoDelay, lfoFadeIn, lfoFadeOut,
    saturationType, saturationDrive, saturationMix,
    lowPassOn, lowPassCutoff, lowPassResonance,
    ringOn, ringFrequency, ringMix,
    phaserOn, phaserRate, phaserDepth, phaserFeedback, phaserMix,
    delayOn, delaySync, delayTime, delayFeedback, delayMix, delayDivision,
    chorusOn, chorusMode, chorusRate, chorusDepth, chorusFeedback, chorusMix,
    arpOn, arpMode, arpRate, arpOctaves, arpGate, arpHold, arpLength, arpStep,
    reverbOn, reverbType, reverbDecay, reverbMix, clockSource, internalTempo,
    sequencerOn, sequencerMode, sequencerSteps, sequencerRate, sequencerGate, sequencerSlew,
    sequencerKeyTranspose, stepTranspose, stepGate, stepSnapshot,
    // Added with Phase 24
    padX, padY,
    // Added with the tube stage
    tubeType, tubeSaturation, tubeWarmth, tubeColour,
    // Added with the output multiband compressor
    multibandOn, multibandMode, multibandThreshold, multibandRatio, multibandKnee, multibandAttack,
    multibandRelease, multibandMix, multibandBass, multibandBandGain, multibandWarmth,
    // Added with 1.3's delay and reverb update (D069)
    delayLowCut, delayHighCut,
    delay2On, delay2Sync, delay2Division, delay2Time, delay2Feedback, delay2Mix, delay2LowCut, delay2HighCut,
    delay2PingPong, delay2ModRate, delay2ModDepth, delay2Duck,
    reverbLowCut, reverbHighCut, reverbEngine, reverbImpulse
};

struct Choice
{
    const char* label;        // shown to the user
    const char* stored;       // fixed text written into the session
};

struct Info
{
    std::string id, name;
    Field field {};
    int index = 0;
    Mapping mapping = Mapping::linear;
    float minimum = 0.0f, maximum = 1.0f, defaultValue = 0.0f;   // plain values, as displayed
    Unit unit = Unit::none;
    std::vector<Choice> choices;           // empty unless the parameter is a list or a switch
    int versionHint = 1;
    int layer = -1;                        // 0..2, or -1 for a global parameter

    bool isChoice() const noexcept     { return ! choices.empty(); }
    bool isSwitch() const noexcept     { return choices.size() == 2 && std::strcmp (choices[0].stored, "off") == 0
                                                && std::strcmp (choices[1].stored, "on") == 0; }
    bool isStepped() const noexcept    { return mapping == Mapping::steps; }
    // Number of positions of a stepped parameter. Whole numbers and choices step by 1.
    int numSteps() const noexcept      { return static_cast<int> (maximum - minimum) + 1; }
};

// Built once, on first use. Call it from a normal thread before audio starts.
const std::vector<Info>& table();
int indexOf (const std::string& id);       // -1 if unknown

// Host position (0..1) to plain value and back. No allocation.
float fromNormalised (const Info&, float position) noexcept;
float toNormalised (const Info&, float value) noexcept;
// Limits to the range, rounds stepped values and replaces non-finite values by the default.
float limit (const Info&, float value) noexcept;

// A preset stores the whole sound (D039, choice C). The output level, the clock source, the internal tempo and the output multiband compressor
// belong to the project.
inline bool isMultiband (Field f) noexcept
{
    return f >= Field::multibandOn && f <= Field::multibandWarmth;
}
constexpr int numProjectOnlyParameters = 3 + numMultibandParameters;
constexpr int numPresetParameters = count - numProjectOnlyParameters;
inline bool isInPreset (const Info& info) noexcept
{
    return info.field != Field::outputLevel
           && info.field != Field::clockSource && info.field != Field::internalTempo && ! isMultiband (info.field);
}

// Writes one plain value into the patch. No allocation: safe on the audio thread.
void apply (Patch&, const Info&, float value) noexcept;
// Reads the same field back as a plain value. For tests and tools.
float read (const Patch&, const Info&) noexcept;
} // namespace synth::params
