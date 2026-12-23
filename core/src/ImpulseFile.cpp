#include "synth/ImpulseFile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace synth::impulses
{
namespace
{
    std::uint32_t u32 (const unsigned char* p) noexcept
    {
        return static_cast<std::uint32_t> (p[0]) | (static_cast<std::uint32_t> (p[1]) << 8)
               | (static_cast<std::uint32_t> (p[2]) << 16) | (static_cast<std::uint32_t> (p[3]) << 24);
    }
    std::uint16_t u16 (const unsigned char* p) noexcept
    {
        return static_cast<std::uint16_t> (p[0] | (p[1] << 8));
    }

    std::filesystem::path pathOf (const std::string& utf8)
    {
        return std::filesystem::u8path (utf8);
    }

    // splitmix64: the same numbers on every compiler and platform.
    std::uint64_t nextRandom (std::uint64_t& state) noexcept
    {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
}

bool readWav (const std::string& path, Audio& out, std::string& error)
{
    out = {};
    std::ifstream file (pathOf (path), std::ios::binary);
    if (! file)
    {
        error = "cannot open the file";
        return false;
    }
    std::vector<unsigned char> data ((std::istreambuf_iterator<char> (file)), std::istreambuf_iterator<char>());
    if (data.size() < 12 || std::memcmp (data.data(), "RIFF", 4) != 0 || std::memcmp (data.data() + 8, "WAVE", 4) != 0)
    {
        error = "not a WAV file";
        return false;
    }
    int format = 0, channels = 0, bits = 0;
    double rate = 0.0;
    const unsigned char* samples = nullptr;
    std::size_t bytes = 0;
    std::size_t at = 12;
    while (at + 8 <= data.size())
    {
        const unsigned char* chunk = data.data() + at;
        const std::size_t size = u32 (chunk + 4);
        const std::size_t body = at + 8;
        const std::size_t available = std::min (size, data.size() - body);
        if (std::memcmp (chunk, "fmt ", 4) == 0 && available >= 16)
        {
            format = u16 (chunk + 8);
            channels = u16 (chunk + 10);
            rate = static_cast<double> (u32 (chunk + 12));
            bits = u16 (chunk + 22);
            if (format == 0xFFFE && available >= 26)          // WAVE_FORMAT_EXTENSIBLE: the sub-format
                format = u16 (chunk + 32);
        }
        else if (std::memcmp (chunk, "data", 4) == 0)
        {
            samples = data.data() + body;
            bytes = available;
        }
        at = body + size + (size & 1);
    }
    const bool pcm = format == 1 && (bits == 16 || bits == 24 || bits == 32);
    const bool floating = format == 3 && (bits == 32 || bits == 64);
    if (samples == nullptr || channels < 1 || rate < 1000.0 || rate > 1.0e6 || ! (pcm || floating))
    {
        error = "unsupported WAV format (PCM 16/24/32 or float 32/64 only)";
        return false;
    }
    const std::size_t width = static_cast<std::size_t> (bits / 8), frameBytes = width * static_cast<std::size_t> (channels);
    const std::size_t frames = bytes / frameBytes;
    if (frames == 0)
    {
        error = "the file holds no audio";
        return false;
    }
    const auto value = [&] (std::size_t frame, int channel) -> float
    {
        const unsigned char* p = samples + frame * frameBytes + static_cast<std::size_t> (channel) * width;
        if (floating)
        {
            if (bits == 32) { float f; std::memcpy (&f, p, 4); return std::isfinite (f) ? f : 0.0f; }
            double d;
            std::memcpy (&d, p, 8);
            return std::isfinite (d) ? static_cast<float> (d) : 0.0f;
        }
        if (bits == 16)
            return static_cast<float> (static_cast<std::int16_t> (u16 (p))) / 32768.0f;
        if (bits == 24)
        {
            std::int32_t v = static_cast<std::int32_t> (p[0] | (p[1] << 8) | (p[2] << 16));
            if (v & 0x800000) v -= 0x1000000;
            return static_cast<float> (v) / 8388608.0f;
        }
        return static_cast<float> (static_cast<double> (static_cast<std::int32_t> (u32 (p))) / 2147483648.0);
    };
    out.rate = rate;
    out.channels = channels;
    out.left.resize (frames);
    for (std::size_t i = 0; i < frames; ++i)
        out.left[i] = value (i, 0);
    if (channels > 1)
    {
        out.right.resize (frames);
        for (std::size_t i = 0; i < frames; ++i)
            out.right[i] = value (i, 1);
    }
    return true;
}

std::vector<float> resample (const std::vector<float>& in, double fromRate, double toRate,
                             const std::atomic<bool>* abort)
{
    if (in.empty() || fromRate <= 0.0 || toRate <= 0.0 || fromRate == toRate)
        return in;
    const double ratio = toRate / fromRate;
    const auto outLength = static_cast<std::size_t> (std::ceil (static_cast<double> (in.size()) * ratio));
    // The cutoff sits a little below the lower Nyquist; 32 zero crossings either side,
    // Blackman window.
    const double cutoff = 0.95 * std::min (1.0, ratio);          // of the input's Nyquist
    constexpr int crossings = 32;
    const double halfWidth = crossings / cutoff;                  // in input samples
    std::vector<float> out (outLength, 0.0f);
    const auto n = static_cast<long long> (in.size());
    for (std::size_t o = 0; o < outLength; ++o)
    {
        if ((o & 4095u) == 0 && abort != nullptr && abort->load (std::memory_order_relaxed))
            return {};
        const double centre = static_cast<double> (o) / ratio;
        const auto first = static_cast<long long> (std::ceil (centre - halfWidth));
        const auto last = static_cast<long long> (std::floor (centre + halfWidth));
        double sum = 0.0;
        for (long long i = std::max (0LL, first); i <= std::min (n - 1, last); ++i)
        {
            const double t = static_cast<double> (i) - centre;
            const double x = pi * cutoff * t;
            const double sinc = std::abs (x) < 1.0e-12 ? 1.0 : std::sin (x) / x;
            const double w = 0.5 + 0.5 * t / halfWidth;               // 0..1 across the window
            const double blackman = 0.42 - 0.5 * std::cos (2.0 * pi * w) + 0.08 * std::cos (4.0 * pi * w);
            sum += static_cast<double> (in[static_cast<std::size_t> (i)]) * cutoff * sinc * blackman;
        }
        out[o] = static_cast<float> (sum);
    }
    return out;
}

std::unique_ptr<ImpulseResponse> load (const std::string& path, double rate, std::string& error,
                                       const std::atomic<bool>* abort)
{
    const auto stopped = [abort, &error]
    {
        if (abort == nullptr || ! abort->load (std::memory_order_relaxed))
            return false;
        error = "stopped";
        return true;
    };
    Audio audio;
    if (! readWav (path, audio, error))
        return nullptr;
    if (stopped())
        return nullptr;
    // Only what the convolver will use is resampled (a little more, for the filter's edge).
    const auto keep = static_cast<std::size_t> (std::ceil ((maxImpulseSeconds + 0.01) * audio.rate));
    for (auto* channel : { &audio.left, &audio.right })
        if (channel->size() > keep)
            channel->resize (keep);
    std::vector<float> left = resample (audio.left, audio.rate, rate, abort);
    if (stopped())
        return nullptr;
    std::vector<float> right = audio.right.empty() ? std::vector<float>() : resample (audio.right, audio.rate, rate, abort);
    if (stopped())
        return nullptr;
    double energy = 0.0;
    for (const auto* channel : { &left, &right })
    {
        double sum = 0.0;
        for (float v : *channel)
            sum += static_cast<double> (v) * v;
        energy = std::max (energy, sum);
    }
    if (! (energy > 1.0e-12))
    {
        error = "the impulse is silent";
        return nullptr;
    }
    const auto scale = static_cast<float> (impulseEnergy / std::sqrt (energy));
    for (auto* channel : { &left, &right })
        for (auto& v : *channel)
            v *= scale;
    return ImpulseResponse::build (nameOf (path), std::move (left), std::move (right), rate);
}

std::vector<std::string> scan (const std::string& folder)
{
    std::vector<std::string> found;
    std::error_code code;
    const auto root = pathOf (folder);
    if (! std::filesystem::is_directory (root, code))
        return found;
    std::filesystem::recursive_directory_iterator it (root, std::filesystem::directory_options::skip_permission_denied, code), end;
    for (; ! code && it != end; it.increment (code))
    {
        if (! it->is_regular_file (code))
            continue;
        auto extension = it->path().extension().u8string();
        std::transform (extension.begin(), extension.end(), extension.begin(),
                        [] (char c) { return static_cast<char> (c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
        if (extension != ".wav")
            continue;
        auto relative = it->path().lexically_relative (root).generic_u8string();
        found.push_back (std::string (relative.begin(), relative.end()));
    }
    std::sort (found.begin(), found.end());
    return found;
}

std::vector<std::string> pick (const std::vector<std::string>& files, int count)
{
    std::vector<std::string> list (files);
    std::uint64_t state = 0x4D6F6F677956384Bull;                 // a fixed seed
    const std::size_t want = std::min (list.size(), static_cast<std::size_t> (std::max (0, count)));
    for (std::size_t i = 0; i < want; ++i)                         // the first `want` of a Fisher-Yates shuffle
    {
        const std::size_t j = i + static_cast<std::size_t> (nextRandom (state) % (list.size() - i));
        std::swap (list[i], list[j]);
    }
    list.resize (want);
    return list;
}

std::string nameOf (const std::string& relativePath)
{
    const auto slash = relativePath.find_last_of ("/\\");
    std::string name = slash == std::string::npos ? relativePath : relativePath.substr (slash + 1);
    const auto dot = name.find_last_of ('.');
    if (dot != std::string::npos && dot > 0)
        name.resize (dot);
    return name;
}

const char* defaultFolder() noexcept
{
    return "C:\\IR-Convolution-Reverb-Library";      // the owner's choice (D125, 9 December 2026)
}
} // namespace synth::impulses
