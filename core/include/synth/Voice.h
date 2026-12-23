#pragma once
// One layer-voice: 3 oscillators, noise, drive, 2 filters, 3 envelopes and 4 LFOs.
#include <cstddef>
#include "synth/Envelope.h"
#include "synth/Filters.h"
#include "synth/LayerState.h"
#include "synth/Lfo.h"
#include "synth/Mixer.h"
#include "synth/Oscillator.h"
#include "synth/Telemetry.h"

#include <array>
#include <cstdint>

namespace synth
{
constexpr double voiceHeadroom = 0.25;          // every voice is scaled by -12 dB

// Controller values shared by every voice for the current processing sample.
struct GlobalSources
{
    double modWheel = 0.0, pitchBend = 0.0, channelPressure = 0.0, bendRange = 2.0, tempo = defaultTempo;
    double padX = 0.0, padY = 0.0;
    double noiseGain = 1.0;             // D034, set when the engine is prepared
};

// What one voice hands from the first half of a sample to the second.
struct VoiceFrame
{
    FilterPair::Routing routing;
    double mix = 0.0;                                           // filter input
    double velocityGain = 1.0, ampMod = 1.0, envelope1 = 0.0, panning = 0.0;
};

class Voice
{
public:
    enum class State { free, active, fading };

    // Allocation bookkeeping, owned by the engine.
    State state = State::free;
    int layer = 0, note = 0;
    std::uint64_t group = 0, startedAt = 0, releasedAt = 0, pedalledAt = 0;
    bool keyDown = false, pedalHeld = false, releasing = false;

    // Starts a voice that was free.
    void start (std::uint64_t seed, int noteNumber, double velocity01, double startPitch,
                int unisonIndex, int unisonCount, double polyPressure01, const LayerState&) noexcept;
    // Envelopes and LFOs start again from their current level (same voice, new note-on).
    void retrigger (double velocity01, int rampSamples) noexcept;
    void release() noexcept;
    void startFade (int fadeSamples) noexcept;
    void clear() noexcept;

    void glideTo (double targetPitch, long samples) noexcept;
    void setPolyPressure (double v, int rampSamples) noexcept { polyPressure.setTarget (v, rampSamples); }

    // One processing sample takes these three steps, in order. The engine runs each step for
    // all voices before the next, so the filters run in one short loop that the processor can
    // overlap. finishSample adds to left and right and returns false when the voice has ended.
    // `faulted` is set if a non-finite value was caught; the voice is then cleared.
    void beginSample (const LayerState&, const GlobalSources&, double sampleRate, int rampSamples, VoiceFrame&) noexcept;
    double filterSample (const VoiceFrame& f) noexcept      { return filters.process (f.mix, f.routing); }
    bool finishSample (const VoiceFrame&, double filtered, float& left, float& right, bool& faulted) noexcept;

    double loudness() const noexcept        { return lastLoudness; }
    double currentPitch() const noexcept    { return pitch; }
    double envelopeLevel (int i) const noexcept { return env[static_cast<std::size_t> (i)].value(); }
    int unisonIndex() const noexcept        { return indexInUnison; }
    // The sources of the last processing sample, by ModSource.
    const std::array<double, numModSources>& lastSources() const noexcept { return previous; }
    // Phase 4: fills the voice part of a display snapshot from the last sample's values.
    void describe (const LayerState&, const GlobalSources&, DisplaySnapshot&) const noexcept;

    void injectFaultForTest() noexcept      { faultRequested = true; }

private:
    struct FilterCache
    {
        double octaves = -1000.0, resonance = -1.0, g = 0.0, k = 0.0;
    };

    std::array<Oscillator, numOscillators> osc {};
    NoiseSource noise;
    MixerDrive driveStage;
    FilterPair filters;
    FilterCache svfCache, ladderCache;
    std::array<Envelope, numEnvelopes> env {};
    std::array<Lfo, numLfos> lfo {};
    std::array<double, numModSources> previous {};
    std::array<double, numOscillators> cachedPitch {}, cachedIncrement {};
    std::array<double, numLfos> cachedLfoOctaves {}, cachedLfoHz {};
    std::array<double, numOscillators> lastOscillator {};      // F12: modulators, one sample late
    std::array<long, numLfos> lfoAge {}, lfoReleased {};       // F13
    std::array<double, numLfos> lfoHzNow {};
    int indexInUnison = 0;
    Ramp velocity, polyPressure;
    double pitch = 60.0, pitchTarget = 60.0, pitchStep = 0.0;
    long glideLeft = 0;
    double unisonPosition = 0.0, unisonGain = 1.0, lastLoudness = 0.0;
    double fadeGain = 1.0, fadeCurve = 1.0, fadeRatio = 1.0;
    bool faultRequested = false;
};
} // namespace synth
