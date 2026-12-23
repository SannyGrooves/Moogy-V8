#pragma once

#include <array>
#include <cstdint>

namespace synth
{
// Phase 0 ONLY: a monophonic sine that proves MIDI reaches audio.
// It is not the synth engine. No allocation, locks or I/O in any method.
// All methods must be called from one thread at a time.
class TestToneEngine
{
public:
    // HOW TO CHANGE the test tone: edit these constants (guesses, not judged by ear).
    static constexpr float  peakLevel      = 0.2f;
    static constexpr double attackSeconds  = 0.005;
    static constexpr double releaseSeconds = 0.020;

    void prepare (double newSampleRate) noexcept;
    void reset() noexcept;          // immediate silence, forgets held notes

    // One raw MIDI message. Responds to all channels.
    // Handles note on/off, CC 120 (all sound off) and CC 123 to 127 (all notes off).
    void handleMidi (const std::uint8_t* data, int size) noexcept;

    void noteOn (int note, int velocity) noexcept;
    void noteOff (int note) noexcept;
    void allNotesOff() noexcept;    // release with the normal ramp

    // Overwrites both buffers. Either pointer may be null. Any length >= 0.
    void render (float* left, float* right, int numSamples) noexcept;

    bool isSampleRateSupported() const noexcept;
    int  heldNoteCount() const noexcept { return heldCount; }

private:
    void remove (int note) noexcept;
    void updateTarget() noexcept;

    std::array<std::uint8_t, 128> held {};      // oldest first; last one sounds
    std::array<std::uint8_t, 128> velocities {};
    int    heldCount   = 0;
    double sampleRate  = 0.0;
    double phase       = 0.0;
    double increment   = 0.0;
    float  gain        = 0.0f;
    float  target      = 0.0f;
    float  attackStep  = 0.0f;
    float  releaseStep = 0.0f;
};
} // namespace synth
