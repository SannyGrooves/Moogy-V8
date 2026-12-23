#include "synth/TestToneEngine.h"

#include <algorithm>
#include <cmath>

namespace synth
{
void TestToneEngine::prepare (double newSampleRate) noexcept
{
    // Unsupported rates stay safe (D025). Unusable values give silence.
    const bool usable = std::isfinite (newSampleRate)
                        && newSampleRate >= 1000.0 && newSampleRate <= 1.0e7;
    sampleRate = usable ? newSampleRate : 0.0;

    if (usable)
    {
        attackStep  = static_cast<float> (peakLevel / (attackSeconds * sampleRate));
        releaseStep = static_cast<float> (peakLevel / (releaseSeconds * sampleRate));
    }

    reset();
}

bool TestToneEngine::isSampleRateSupported() const noexcept
{
    return sampleRate >= 44100.0 && sampleRate <= 192000.0;
}

void TestToneEngine::reset() noexcept
{
    heldCount = 0;
    phase = increment = 0.0;
    gain = target = 0.0f;
}

void TestToneEngine::handleMidi (const std::uint8_t* data, int size) noexcept
{
    if (data == nullptr || size < 3 || data[1] > 127 || data[2] > 127)
        return;

    const int type = data[0] & 0xf0;

    if (type == 0x90)
        noteOn (data[1], data[2]);
    else if (type == 0x80)
        noteOff (data[1]);
    else if (type == 0xb0 && data[1] == 120)
        reset();
    else if (type == 0xb0 && data[1] >= 123)
        allNotesOff();
}

void TestToneEngine::remove (int note) noexcept
{
    auto* const first = held.data();
    auto* const last  = first + heldCount;
    auto* const found = std::find (first, last, static_cast<std::uint8_t> (note));

    if (found != last)
    {
        std::copy (found + 1, last, found);
        --heldCount;
    }
}

void TestToneEngine::updateTarget() noexcept
{
    if (heldCount == 0 || sampleRate <= 0.0)
    {
        target = 0.0f;      // keep the pitch while the release finishes
        return;
    }

    const int note = held[static_cast<std::size_t> (heldCount - 1)];
    const double hz = 440.0 * std::pow (2.0, (note - 69) / 12.0);

    if (hz >= 0.45 * sampleRate)    // too high for this rate: silence
    {
        increment = 0.0;
        phase = 0.0;
        target = 0.0f;
        return;
    }

    increment = hz / sampleRate;
    target = peakLevel * static_cast<float> (velocities[static_cast<std::size_t> (note)]) / 127.0f;
}

void TestToneEngine::noteOn (int note, int velocity) noexcept
{
    if (note < 0 || note > 127)
        return;

    if (velocity <= 0)
    {
        noteOff (note);
        return;
    }

    remove (note);
    held[static_cast<std::size_t> (heldCount++)] = static_cast<std::uint8_t> (note);
    velocities[static_cast<std::size_t> (note)] = static_cast<std::uint8_t> (std::min (velocity, 127));
    updateTarget();
}

void TestToneEngine::noteOff (int note) noexcept
{
    if (note < 0 || note > 127)
        return;

    remove (note);
    updateTarget();
}

void TestToneEngine::allNotesOff() noexcept
{
    heldCount = 0;
    updateTarget();
}

void TestToneEngine::render (float* left, float* right, int numSamples) noexcept
{
    constexpr double twoPi = 6.283185307179586476925286766559;

    for (int i = 0; i < numSamples; ++i)
    {
        if (gain < target)
            gain = std::min (gain + attackStep, target);
        else if (gain > target)
            gain = std::max (gain - releaseStep, target);

        float sample = 0.0f;

        if (gain > 0.0f)
        {
            sample = gain * static_cast<float> (std::sin (twoPi * phase));
            phase += increment;
            phase -= std::floor (phase);
        }
        else
        {
            phase = 0.0;
        }

        if (left != nullptr)  left[i] = sample;
        if (right != nullptr) right[i] = sample;
    }
}
} // namespace synth
