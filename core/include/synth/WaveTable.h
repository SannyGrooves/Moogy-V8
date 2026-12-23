#pragma once
// F11 drawn and wavetable waves. A WaveData is what is drawn, imported and saved: 1 to 256
// frames of 2048 16-bit samples. A WaveTable is the same sound prepared for playing: a
// set of band-limited copies (mipmaps) of every frame. Building one allocates and takes
// time, so it is never done on the audio thread. A built table is never changed (D014).
#include "synth/Math.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace synth
{
constexpr int waveFrameSize = 2048, maxWaveFrames = 256;
constexpr int waveMipLevels = 11;                       // 1023, 512, 256 ... 1 harmonics

struct WaveData
{
    std::vector<std::int16_t> samples;                  // frames * waveFrameSize
    int frames() const noexcept { return static_cast<int> (samples.size()) / waveFrameSize; }
    bool isValid() const noexcept
    {
        return ! samples.empty() && samples.size() % waveFrameSize == 0 && frames() <= maxWaveFrames;
    }
    bool operator== (const WaveData& o) const noexcept { return samples == o.samples; }
};

// One frame of any length, made into 2048 samples (linear, wrapping). Values are limited
// to -1..+1 and non-finite values become 0.
WaveData waveFromCycle (const float* cycle, int length);
WaveData sineWave();

// Reads a .wav file already in memory: PCM 8, 16, 24 or 32 bit, or 32-bit float; the
// first channel is used. The length must be a whole number of 2048-sample frames, 1 to
// 256. Returns an empty string, or why the file cannot be used (`out` is then unchanged).
constexpr std::size_t maximumWavBytes = 16u * 1024u * 1024u;
std::string readWavetableWav (const void* data, std::size_t size, WaveData& out);

class WaveTable
{
public:
    static std::shared_ptr<const WaveTable> build (const WaveData&);   // null if not valid

    int frames() const noexcept { return numFrames; }

    // Length of one frame at a level: never under 256, so linear reading stays accurate.
    static constexpr int sizeOfLevel (int level) noexcept
    {
        return (waveFrameSize >> level) > 256 ? (waveFrameSize >> level) : 256;
    }
    static constexpr int harmonicsOfLevel (int level) noexcept { return level == 0 ? 1023 : 1024 >> level; }

    // The level to use for a phase increment (cycles per sample), with a fraction used to
    // fade into the next one, so a sweeping pitch does not click. The lower level of the
    // pair never has a harmonic above half the sample rate.
    static void chooseLevels (double increment, int& level, double& fade) noexcept
    {
        const double inc = std::abs (increment);
        level = 0;
        fade = 0.0;
        // 0.5 / inc harmonics fit. Level n has about 1024 >> n.
        if (inc * 1024.0 <= 0.5)
            return;
        const double octaves = std::log2 (inc * 2048.0);       // > 0 here
        const int whole = static_cast<int> (octaves);
        level = whole + 1;
        fade = octaves - whole;
        if (level >= waveMipLevels - 1)
        {
            level = waveMipLevels - 1;
            fade = 0.0;
        }
    }

    // phase 0..1, frame 0..frames()-1.
    double read (double phase, double frame, int level, double fade) const noexcept
    {
        const int first = static_cast<int> (frame);
        const int second = first + 1 < numFrames ? first + 1 : first;
        const double mix = frame - first;
        double a = readLevel (phase, first, level);
        if (mix > 0.0)
            a += mix * (readLevel (phase, second, level) - a);
        if (fade > 0.0)
        {
            double b = readLevel (phase, first, level + 1);
            if (mix > 0.0)
                b += mix * (readLevel (phase, second, level + 1) - b);
            a += fade * (b - a);
        }
        return a;
    }

private:
    double readLevel (double phase, int frame, int level) const noexcept
    {
        const int n = sizeOfLevel (level);                    // a power of two
        const double at = phase * n;
        const int i = static_cast<int> (at);
        const double f = at - i;
        const float* d = data.data() + offset[static_cast<std::size_t> (level)]
                         + static_cast<std::size_t> (frame) * static_cast<std::size_t> (n);
        const double x = d[i & (n - 1)], y = d[(i + 1) & (n - 1)];
        return x + f * (y - x);
    }

    std::vector<float> data;
    std::array<std::size_t, waveMipLevels> offset {};
    int numFrames = 0;
};
} // namespace synth
