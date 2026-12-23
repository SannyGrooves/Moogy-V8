#include "synth/WaveTable.h"

#include <complex>
#include <cstring>

namespace synth
{
namespace
{
    using Complex = std::complex<double>;

    // Radix-2 transform in place. The size is a power of two. Not scaled.
    void transform (std::vector<Complex>& x, bool inverse)
    {
        const std::size_t n = x.size();
        for (std::size_t i = 1, j = 0; i < n; ++i)
        {
            std::size_t bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap (x[i], x[j]);
        }
        for (std::size_t length = 2; length <= n; length <<= 1)
        {
            const double angle = (inverse ? 2.0 : -2.0) * pi / static_cast<double> (length);
            std::vector<Complex> roots (length / 2);
            for (std::size_t k = 0; k < roots.size(); ++k)
                roots[k] = { std::cos (angle * static_cast<double> (k)), std::sin (angle * static_cast<double> (k)) };
            for (std::size_t start = 0; start < n; start += length)
                for (std::size_t k = 0; k < length / 2; ++k)
                {
                    const Complex a = x[start + k], b = x[start + k + length / 2] * roots[k];
                    x[start + k] = a + b;
                    x[start + k + length / 2] = a - b;
                }
        }
    }

    std::int16_t toSample (double v) noexcept
    {
        if (! std::isfinite (v))
            return 0;
        return static_cast<std::int16_t> (std::lround (clampd (v, -1.0, 1.0) * 32767.0));
    }

    std::uint32_t le32 (const unsigned char* p) noexcept
    {
        return static_cast<std::uint32_t> (p[0]) | static_cast<std::uint32_t> (p[1]) << 8
             | static_cast<std::uint32_t> (p[2]) << 16 | static_cast<std::uint32_t> (p[3]) << 24;
    }
    std::uint32_t le16 (const unsigned char* p) noexcept
    {
        return static_cast<std::uint32_t> (p[0]) | static_cast<std::uint32_t> (p[1]) << 8;
    }
}

WaveData waveFromCycle (const float* cycle, int length)
{
    WaveData w;
    if (cycle == nullptr || length < 1)
        return w;
    w.samples.resize (waveFrameSize);
    for (int i = 0; i < waveFrameSize; ++i)
    {
        const double at = static_cast<double> (i) * length / waveFrameSize;
        const int a = static_cast<int> (at);
        const double x = std::isfinite (cycle[a % length]) ? cycle[a % length] : 0.0;
        const double y = std::isfinite (cycle[(a + 1) % length]) ? cycle[(a + 1) % length] : 0.0;
        w.samples[static_cast<std::size_t> (i)] = toSample (x + (at - a) * (y - x));
    }
    return w;
}

WaveData sineWave()
{
    WaveData w;
    w.samples.resize (waveFrameSize);
    for (int i = 0; i < waveFrameSize; ++i)
        w.samples[static_cast<std::size_t> (i)] = toSample (std::sin (2.0 * pi * i / waveFrameSize));
    return w;
}

std::string readWavetableWav (const void* bytes, std::size_t size, WaveData& out)
{
    const auto* d = static_cast<const unsigned char*> (bytes);
    if (d == nullptr || size < 12)
        return "the file is too short to be a WAV file";
    if (size > maximumWavBytes)
        return "the file is larger than 16 MB";
    if (std::memcmp (d, "RIFF", 4) != 0 || std::memcmp (d + 8, "WAVE", 4) != 0)
        return "it is not a WAV file";

    int format = 0, channels = 0, bits = 0, blockAlign = 0;
    bool haveFormat = false;
    const unsigned char* audio = nullptr;
    std::size_t audioBytes = 0;
    for (std::size_t at = 12; at + 8 <= size;)
    {
        const std::size_t length = le32 (d + at + 4);
        const unsigned char* body = d + at + 8;
        if (length > size - at - 8)
            return "the file is cut off";
        if (std::memcmp (d + at, "fmt ", 4) == 0)
        {
            if (length < 16)
                return "its format description is too short";
            format = static_cast<int> (le16 (body));
            channels = static_cast<int> (le16 (body + 2));
            blockAlign = static_cast<int> (le16 (body + 12));
            bits = static_cast<int> (le16 (body + 14));
            if (format == 0xFFFE && length >= 40)             // extensible: the real format follows
                format = static_cast<int> (le16 (body + 24));
            haveFormat = true;
        }
        else if (std::memcmp (d + at, "data", 4) == 0 && audio == nullptr)
        {
            audio = body;
            audioBytes = length;
        }
        at += 8 + length + (length & 1u);
    }
    if (! haveFormat || audio == nullptr)
        return "it has no format or no audio";
    const bool integer = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    const bool floating = format == 3 && bits == 32;
    if (! integer && ! floating)
        return "only 8, 16, 24 and 32 bit PCM and 32-bit float can be read";
    if (channels < 1 || channels > 8 || blockAlign != channels * (bits / 8))
        return "its channel layout is not supported";
    const std::size_t count = audioBytes / static_cast<std::size_t> (blockAlign);
    if (count < waveFrameSize || count % waveFrameSize != 0)
        return "its length must be a whole number of 2048-sample frames (this file has "
               + std::to_string (count) + " samples)";
    if (count / waveFrameSize > maxWaveFrames)
        return "it has more than 256 frames";

    WaveData result;
    result.samples.resize (count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const unsigned char* s = audio + i * static_cast<std::size_t> (blockAlign);
        double v = 0.0;
        if (floating)
        {
            const std::uint32_t raw = le32 (s);
            float f;
            std::memcpy (&f, &raw, 4);
            if (! std::isfinite (f))
                return "it holds values that are not numbers";
            v = f;
        }
        else if (bits == 8)
            v = (static_cast<int> (s[0]) - 128) / 128.0;
        else if (bits == 16)
            v = static_cast<std::int16_t> (le16 (s)) / 32767.0;
        else if (bits == 24)
        {
            auto raw = static_cast<std::int32_t> (le16 (s) | static_cast<std::uint32_t> (s[2]) << 16);
            if ((raw & 0x800000) != 0)
                raw -= 0x1000000;
            v = raw / 8388607.0;
        }
        else
            v = static_cast<std::int32_t> (le32 (s)) / 2147483647.0;
        result.samples[i] = toSample (v);
    }
    out = std::move (result);
    return {};
}

std::shared_ptr<const WaveTable> WaveTable::build (const WaveData& wave)
{
    if (! wave.isValid())
        return nullptr;
    auto table = std::make_shared<WaveTable>();
    table->numFrames = wave.frames();
    std::size_t total = 0;
    for (int level = 0; level < waveMipLevels; ++level)
    {
        table->offset[static_cast<std::size_t> (level)] = total;
        total += static_cast<std::size_t> (sizeOfLevel (level)) * static_cast<std::size_t> (table->numFrames);
    }
    table->data.resize (total);

    std::vector<Complex> spectrum (waveFrameSize), work;
    for (int frame = 0; frame < table->numFrames; ++frame)
    {
        for (int i = 0; i < waveFrameSize; ++i)
            spectrum[static_cast<std::size_t> (i)]
                = wave.samples[static_cast<std::size_t> (frame * waveFrameSize + i)] / 32767.0;
        transform (spectrum, false);
        for (int level = 0; level < waveMipLevels; ++level)
        {
            const int n = sizeOfLevel (level);
            const int top = harmonicsOfLevel (level) < n / 2 - 1 ? harmonicsOfLevel (level) : n / 2 - 1;
            work.assign (static_cast<std::size_t> (n), Complex());
            for (int h = 1; h <= top; ++h)                    // no DC offset
            {
                work[static_cast<std::size_t> (h)] = spectrum[static_cast<std::size_t> (h)];
                work[static_cast<std::size_t> (n - h)] = spectrum[static_cast<std::size_t> (waveFrameSize - h)];
            }
            transform (work, true);
            float* to = table->data.data() + table->offset[static_cast<std::size_t> (level)]
                        + static_cast<std::size_t> (frame * n);
            for (int i = 0; i < n; ++i)
                to[i] = static_cast<float> (work[static_cast<std::size_t> (i)].real() / waveFrameSize);
        }
    }
    return table;
}
} // namespace synth
