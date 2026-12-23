// 1.3 (D069): the IR reverb. The convolver against direct convolution, its zero latency,
// the hand-over of impulses with no allocation on the audio thread, reading and resampling
// WAV files, the IR list, the reverb's IR engine and its cuts, and what it costs.
#include "Spectrum.h"
#include "TestHarness.h"
#include "synth/Convolution.h"
#include "synth/ImpulseFile.h"
#include "synth/Reverb.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <new>
#include <set>

using namespace testutil;
using namespace synth;

// Every allocation in this program is counted, so a test can say none happened.
namespace { std::atomic<long> allocations { 0 }; }
void* operator new (std::size_t n)
{
    ++allocations;
    if (void* p = std::malloc (n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

namespace
{
    namespace fs = std::filesystem;

    std::vector<float> noise (std::size_t n, std::uint32_t seed, double amp = 1.0)
    {
        Random r;
        r.seed (seed);
        std::vector<float> x (n);
        for (auto& v : x) v = static_cast<float> (amp * r.bipolar());
        return x;
    }

    // A decaying noise impulse, like a room's.
    std::vector<float> roomLike (std::size_t n, std::uint32_t seed, double rate, double seconds)
    {
        auto x = noise (n, seed, 0.3);
        for (std::size_t i = 0; i < n; ++i)
            x[i] *= static_cast<float> (std::exp (-6.9 * static_cast<double> (i) / (seconds * rate)));
        return x;
    }

    struct Rendered { std::vector<float> left, right; };
    Rendered convolve (Convolver& c, const std::vector<float>& in, std::size_t n)
    {
        Rendered out;
        out.left.resize (n);
        out.right.resize (n);
        for (std::size_t i = 0; i < n; ++i)
            c.process (i < in.size() ? in[i] : 0.0f, out.left[i], out.right[i]);
        return out;
    }

    // One output sample of the direct convolution, in double.
    double direct (const std::vector<float>& x, const std::vector<float>& h, std::size_t n)
    {
        double sum = 0.0;
        for (std::size_t k = 0; k < h.size() && k <= n; ++k)
            if (n - k < x.size()) sum += static_cast<double> (h[k]) * x[n - k];
        return sum;
    }

    // Writes a WAV file: 16-bit PCM, 24-bit PCM or 32-bit float.
    void writeWav (const fs::path& path, const std::vector<std::vector<float>>& channels, int rate, int bits, bool isFloat)
    {
        const auto frames = static_cast<std::uint32_t> (channels[0].size());
        const auto count = static_cast<std::uint16_t> (channels.size());
        const std::uint16_t bytes = static_cast<std::uint16_t> (bits / 8), align = static_cast<std::uint16_t> (bytes * count);
        const std::uint32_t data = frames * align;
        std::ofstream f (path, std::ios::binary);
        const auto u32 = [&f] (std::uint32_t v) { f.write (reinterpret_cast<const char*> (&v), 4); };
        const auto u16 = [&f] (std::uint16_t v) { f.write (reinterpret_cast<const char*> (&v), 2); };
        f.write ("RIFF", 4); u32 (36 + data); f.write ("WAVE", 4);
        f.write ("fmt ", 4); u32 (16); u16 (isFloat ? 3 : 1); u16 (count); u32 (static_cast<std::uint32_t> (rate));
        u32 (static_cast<std::uint32_t> (rate) * align); u16 (align); u16 (static_cast<std::uint16_t> (bits));
        f.write ("data", 4); u32 (data);
        for (std::uint32_t i = 0; i < frames; ++i)
            for (const auto& c : channels)
            {
                const double v = std::max (-1.0, std::min (1.0, static_cast<double> (c[i])));
                if (isFloat)
                {
                    const float s = static_cast<float> (v);
                    f.write (reinterpret_cast<const char*> (&s), 4);
                }
                else if (bits == 16)
                {
                    const auto s = static_cast<std::int16_t> (std::lround (v * 32767.0));
                    f.write (reinterpret_cast<const char*> (&s), 2);
                }
                else
                {
                    const auto s = static_cast<std::int32_t> (std::lround (v * 8388607.0));
                    f.write (reinterpret_cast<const char*> (&s), 3);
                }
            }
    }

    struct TempDir
    {
        fs::path path;
        TempDir()
        {
            path = fs::temp_directory_path() / ("moogy_ir_test_" + std::to_string (std::rand()) + std::to_string (
                       std::chrono::steady_clock::now().time_since_epoch().count()));
            fs::create_directories (path);
        }
        ~TempDir() { std::error_code e; fs::remove_all (path, e); }
        std::string u8 (const fs::path& p) const
        {
            const auto s = p.u8string();
            return std::string (s.begin(), s.end());
        }
    };

    bool allFiniteOf (const std::vector<float>& x)
    {
        for (float v : x)
            if (! std::isfinite (v)) return false;
        return true;
    }

    double energy (const std::vector<float>& x)
    {
        double sum = 0.0;
        for (float v : x) sum += static_cast<double> (v) * v;
        return std::sqrt (sum);
    }
}

// ---------------------------------------------------------------- the convolver

TEST_CASE (c01_an_impulse_in_gives_the_impulse_out_with_no_latency)
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        // Lengths that end in each part, and the longest.
        for (std::size_t taps : { std::size_t (40), std::size_t (64), std::size_t (2047), std::size_t (2048),
                                  std::size_t (3000), static_cast<std::size_t> (1.3 * rate),
                                  ConvolutionLayout::maxTaps (rate) })
        {
            const auto l = noise (taps, 3), r = noise (taps, 4);
            Convolver c;
            c.prepare (rate);
            c.offer (ImpulseResponse::build ("test", l, r, rate));
            c.adopt();
            CHECK (c.lengthInUse() == taps);
            const auto y = convolve (c, { 1.0f }, taps + 4096);
            double worst = 0.0;
            for (std::size_t i = 0; i < y.left.size(); ++i)
            {
                const double wl = i < taps ? l[i] : 0.0, wr = i < taps ? r[i] : 0.0;
                worst = std::max (worst, std::max (std::abs (y.left[i] - wl), std::abs (y.right[i] - wr)));
            }
            if (worst > 1.0e-4)
                std::printf ("  %.0f Hz, %zu taps: worst error %.2e\n", rate, taps, worst);
            CHECK (worst <= 1.0e-4);
        }
    }
}

TEST_CASE (c02_matches_direct_convolution)
{
    const double rate = 48000.0;
    const auto taps = static_cast<std::size_t> (1.5 * rate);
    const auto l = roomLike (taps, 5, rate, 1.5), r = roomLike (taps, 6, rate, 1.5);
    const auto x = noise (static_cast<std::size_t> (3.0 * rate), 7, 0.5);
    Convolver c;
    c.prepare (rate);
    c.offer (ImpulseResponse::build ("room", l, r, rate));
    c.adopt();
    const auto y = convolve (c, x, x.size() + taps);
    // 3000 output samples spread over the whole output, every part's taps involved.
    double worst = 0.0, level = 0.0;
    Random pickAt;
    pickAt.seed (8);
    for (int k = 0; k < 3000; ++k)
    {
        const auto n = static_cast<std::size_t> ((0.5 + 0.5 * pickAt.bipolar()) * static_cast<double> (y.left.size() - 1));
        const double wl = direct (x, l, n), wr = direct (x, r, n);
        level = std::max (level, std::max (std::abs (wl), std::abs (wr)));
        worst = std::max (worst, std::max (std::abs (y.left[n] - wl), std::abs (y.right[n] - wr)));
    }
    std::printf ("  1.5 s impulse, 3 s of noise: worst difference %.1f dB below the peak (%.3f)\n",
                 20.0 * std::log10 (worst / level), level);
    CHECK (worst < 1.0e-5 * std::max (1.0, level) * 100.0);          // float rounding, about -80 dB
    CHECK (allFiniteOf (y.left) && allFiniteOf (y.right));
}

TEST_CASE (c03_long_impulses_are_cut_at_six_seconds_with_a_fade)
{
    const double rate = 44100.0;
    const auto taps = static_cast<std::size_t> (8.0 * rate);
    std::vector<float> l (taps, 0.5f);
    const auto ir = ImpulseResponse::build ("long", l, {}, rate);
    CHECK (ir->taps == ConvolutionLayout::maxTaps (rate));
    Convolver c;
    c.prepare (rate);
    c.offer (ImpulseResponse::build ("long", l, {}, rate));
    c.adopt();
    const auto y = convolve (c, { 1.0f }, ir->taps + 100);
    const auto end = ir->taps;
    CHECK (std::abs (y.left[end - static_cast<std::size_t> (0.1 * rate)] - 0.5f) < 1.0e-4f);   // before the fade
    CHECK (std::abs (y.left[end - static_cast<std::size_t> (0.025 * rate)] - 0.25f) < 1.0e-3f); // half way down
    CHECK (std::abs (y.left[end - 1]) < 1.0e-4f && std::abs (y.left[end + 10]) < 1.0e-6f);
    double sideDifference = 0.0;                                   // a mono impulse is used on both sides
    for (std::size_t i = 0; i < y.left.size(); ++i)
        sideDifference = std::max (sideDifference, static_cast<double> (std::abs (y.left[i] - y.right[i])));
    CHECK (sideDifference < 1.0e-5);
}

TEST_CASE (c04_hand_over_never_allocates_or_frees_on_the_audio_thread)
{
    const double rate = 48000.0;
    Convolver c;
    c.prepare (rate);
    auto first = ImpulseResponse::build ("a", noise (100000, 1, 0.1), {}, rate);
    auto second = ImpulseResponse::build ("b", noise (50000, 2, 0.1), {}, rate);
    const auto* firstAt = first.get();
    const auto* secondAt = second.get();
    c.offer (std::move (first));

    // The audio thread's part: adopt, process, adopt again. Nothing allocated or freed.
    const long before = allocations.load();
    float l = 0.0f, r = 0.0f;
    CHECK (c.hasIncoming());
    c.adopt();
    CHECK (c.impulse() == firstAt && ! c.hasIncoming());
    for (int i = 0; i < 200000; ++i)
        c.process (i % 97 == 0 ? 1.0f : 0.0f, l, r);
    const long during = allocations.load() - before;
    CHECK (during == 0);

    // The loading thread offers another; the first comes back to be deleted there.
    c.offer (std::move (second));
    const long before2 = allocations.load();
    c.adopt();
    c.clear();
    for (int i = 0; i < 5000; ++i) c.process (0.0f, l, r);
    CHECK (allocations.load() - before2 == 0);
    CHECK (c.impulse() == secondAt);
    auto back = c.takeRetired();
    CHECK (back.get() == firstAt);
    CHECK (! c.takeRetired());

    // While a retired one has not been collected, a new one waits (the slot is full).
    c.offer (ImpulseResponse::build ("c", noise (1000, 3), {}, rate));
    c.adopt();
    CHECK (c.impulse() != secondAt);
    c.offer (ImpulseResponse::build ("d", noise (1000, 4), {}, rate));
    CHECK (! c.hasIncoming());
    c.adopt();
    CHECK (c.impulse()->name == "c");
    c.takeRetired();
    CHECK (c.hasIncoming());

    // One made for another rate is never used; it goes straight back.
    Convolver other;
    other.prepare (44100.0);
    other.offer (ImpulseResponse::build ("wrong", noise (1000, 5), {}, rate));
    other.adopt();
    CHECK (other.impulse() == nullptr && other.takeRetired() != nullptr);
    std::printf ("  allocations while adopting and processing: %ld\n", during);
}

// ---------------------------------------------------------------- impulse files

TEST_CASE (c05_wav_files_are_read_resampled_and_scaled)
{
    TempDir dir;
    // 96 kHz float stereo, as in the owner's folder; 44.1 kHz 16-bit mono; 4 channels 24-bit.
    const auto l = roomLike (96000, 9, 96000.0, 1.0), r = roomLike (96000, 10, 96000.0, 1.0);
    writeWav (dir.path / "Hall A.wav", { l, r }, 96000, 32, true);
    writeWav (dir.path / "mono 16.wav", { roomLike (22050, 11, 44100.0, 0.5) }, 44100, 16, false);
    writeWav (dir.path / "quad.wav", { l, r, noise (96000, 12, 0.5), noise (96000, 13, 0.5) }, 48000, 24, false);

    impulses::Audio a;
    std::string error;
    CHECK (impulses::readWav (dir.u8 (dir.path / "Hall A.wav"), a, error));
    CHECK (a.rate == 96000.0 && a.channels == 2 && a.left == l && a.right == r);
    CHECK (impulses::readWav (dir.u8 (dir.path / "mono 16.wav"), a, error));
    CHECK (a.rate == 44100.0 && a.channels == 1 && a.right.empty() && a.left.size() == 22050);
    CHECK (impulses::readWav (dir.u8 (dir.path / "quad.wav"), a, error));
    CHECK (a.channels == 4 && a.left.size() == 96000 && std::abs (a.left[5] - l[5]) < 1.0e-6f
           && std::abs (a.right[5] - r[5]) < 1.0e-6f);

    // Loaded at 48 kHz: half the taps, the louder side at the set energy, named by the file.
    const auto ir = impulses::load (dir.u8 (dir.path / "Hall A.wav"), 48000.0, error);
    CHECK (ir != nullptr);
    CHECK (ir->name == "Hall A" && ir->rate == 48000.0);
    CHECK (ir->taps >= 47990 && ir->taps <= 48010);
    Convolver c;
    c.prepare (48000.0);
    c.offer (impulses::load (dir.u8 (dir.path / "Hall A.wav"), 48000.0, error));
    c.adopt();
    const auto y = convolve (c, { 1.0f }, ir->taps);
    const double e = std::max (energy (y.left), energy (y.right));
    std::printf ("  96 kHz stereo file at 48 kHz: %zu taps, energy %.4f (want %.2f)\n", ir->taps, e, impulses::impulseEnergy);
    CHECK (std::abs (e - impulses::impulseEnergy) < 1.0e-3);
    const auto mono = impulses::load (dir.u8 (dir.path / "mono 16.wav"), 96000.0, error);
    CHECK (mono != nullptr && mono->taps >= 47990 && mono->taps <= 48010);

    // Unusable files say why and give nothing.
    std::ofstream (dir.path / "broken.wav") << "RIFF not really";
    CHECK (impulses::load (dir.u8 (dir.path / "broken.wav"), 48000.0, error) == nullptr && ! error.empty());
    CHECK (impulses::load (dir.u8 (dir.path / "missing.wav"), 48000.0, error) == nullptr && ! error.empty());
}

TEST_CASE (c06_resampling_keeps_pitch_and_level)
{
    for (const auto& [from, to] : { std::pair<double, double> { 96000.0, 48000.0 }, { 96000.0, 44100.0 },
                                    { 44100.0, 96000.0 }, { 48000.0, 192000.0 } })
    {
        std::vector<float> x (static_cast<std::size_t> (from));
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<float> (0.5 * std::sin (2.0 * pi * 1000.0 * static_cast<double> (i) / from));
        const auto y = impulses::resample (x, from, to);
        CHECK (std::abs (static_cast<double> (y.size()) - to) <= 2.0);
        const std::size_t a = y.size() / 4, b = 3 * y.size() / 4;
        const double hz = frequencyOf (y, a, b, to);
        const double level = rms (y, a, b) * std::sqrt (2.0);
        if (std::abs (cents (hz, 1000.0)) > 0.1 || std::abs (level - 0.5) > 0.005)
            std::printf ("  %.0f to %.0f Hz: %.3f Hz, level %.4f\n", from, to, hz, level);
        CHECK (std::abs (cents (hz, 1000.0)) <= 0.1);
        CHECK (std::abs (level - 0.5) <= 0.005);
    }
    // Down to a lower rate: what is above the new Nyquist is removed, not folded back.
    std::vector<float> high (96000);
    for (std::size_t i = 0; i < high.size(); ++i)
        high[i] = static_cast<float> (0.5 * std::sin (2.0 * pi * 30000.0 * static_cast<double> (i) / 96000.0));
    const auto folded = impulses::resample (high, 96000.0, 48000.0);
    CHECK (rms (folded, 2000, folded.size() - 2000) < 0.005);
}

TEST_CASE (c07_the_list_of_120_is_fixed_for_a_folder)
{
    TempDir dir;
    fs::create_directories (dir.path / "Halls" / "Big");
    fs::create_directories (dir.path / "Rooms");
    const std::vector<float> tiny { 1.0f, 0.5f, 0.25f };
    writeWav (dir.path / "Halls" / "Big" / "One.wav", { tiny }, 48000, 16, false);
    writeWav (dir.path / "Halls" / "Two.WAV", { tiny }, 48000, 16, false);
    writeWav (dir.path / "Rooms" / "Three.wav", { tiny }, 48000, 16, false);
    std::ofstream (dir.path / "Rooms" / "notes.txt") << "not an impulse";
    const auto files = impulses::scan (dir.u8 (dir.path));
    CHECK ((files == std::vector<std::string> { "Halls/Big/One.wav", "Halls/Two.WAV", "Rooms/Three.wav" }));
    CHECK (impulses::scan (dir.u8 (dir.path / "nothing here")).empty());
    CHECK (impulses::nameOf ("Halls/Big/One.wav") == "One");
    CHECK (impulses::pick (files, 120).size() == 3);

    std::vector<std::string> many;
    for (int i = 0; i < 1616; ++i) many.push_back ("ir" + std::to_string (i) + ".wav");
    const auto list = impulses::pick (many, numImpulses);
    CHECK (static_cast<int> (list.size()) == numImpulses);
    CHECK (std::set<std::string> (list.begin(), list.end()).size() == list.size());
    CHECK (list == impulses::pick (many, numImpulses));               // the same every time
    CHECK (list != std::vector<std::string> (many.begin(), many.begin() + numImpulses));   // and mixed up
}

// ---------------------------------------------------------------- the reverb's IR engine

TEST_CASE (c08_ir_engine_in_the_reverb)
{
    const double rate = 48000.0;
    const auto l = roomLike (static_cast<std::size_t> (0.5 * rate), 20, rate, 0.5);
    const auto r = roomLike (static_cast<std::size_t> (0.5 * rate), 21, rate, 0.5);
    ReverbSettings s;
    s.on = true; s.impulse = true; s.mix = 1.0f;
    Reverb verb;
    verb.prepare (rate);
    verb.offerImpulse (ImpulseResponse::build ("room", l, r, rate));
    verb.apply (s, true);
    CHECK (verb.impulseInUse() != nullptr && verb.impulseInUse()->name == "room");
    // 100% wet: a click in gives the impulse out, from the first sample.
    std::vector<float> outL, outR;
    for (int i = 0; i < static_cast<int> (0.7 * rate); ++i)
    {
        float a = i == 0 ? 1.0f : 0.0f, b = a;
        verb.process (a, b);
        outL.push_back (a);
        outR.push_back (b);
    }
    double worst = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i)
        worst = std::max (worst, std::max (std::abs (static_cast<double> (outL[i]) - l[i]), std::abs (static_cast<double> (outR[i]) - r[i])));
    CHECK (worst < 1.0e-4);
    // The tail ends in exact zero once the impulse's length plus 0.1 s has passed.
    for (int i = 0; i < static_cast<int> (0.5 * rate); ++i)
    {
        float a = 0.0f, b = 0.0f;
        verb.process (a, b);
        outL.push_back (a);
    }
    CHECK (! verb.hasTail());
    CHECK (peak (outL, outL.size() - 1000, outL.size()) == 0.0);

    // The cuts on the wet sound: a 100 Hz tone through a short impulse, with a 1 kHz low cut.
    const auto toneThrough = [&] (float lowCut, float highCut, double hz)
    {
        ReverbSettings t = s;
        t.lowCutHz = lowCut; t.highCutHz = highCut;
        Reverb v;
        v.prepare (rate);
        v.offerImpulse (ImpulseResponse::build ("click", { 1.0f }, {}, rate));
        v.apply (t, true);
        std::vector<float> y;
        for (int i = 0; i < static_cast<int> (rate); ++i)
        {
            float a = static_cast<float> (0.25 * std::sin (2.0 * pi * hz * i / rate)), b = a;
            v.process (a, b);
            y.push_back (a);
        }
        return rms (y, y.size() / 2, y.size());
    };
    const double open100 = toneThrough (minLowCutHz, maxHighCutHz, 100.0), cut100 = toneThrough (1000.0f, maxHighCutHz, 100.0);
    const double open8k = toneThrough (minLowCutHz, maxHighCutHz, 8000.0), cut8k = toneThrough (minLowCutHz, 1000.0f, 8000.0);
    std::printf ("  wet low cut 1 kHz on 100 Hz: %.1f dB; high cut 1 kHz on 8 kHz: %.1f dB\n",
                 20.0 * std::log10 (cut100 / open100), 20.0 * std::log10 (cut8k / open8k));
    CHECK (cut100 < 0.03 * open100 && cut8k < 0.03 * open8k);
    CHECK (std::abs (open100 - 0.25 / std::sqrt (2.0)) < 1.0e-3);   // open, the click impulse passes the tone as it is

    // With no impulse loaded yet the IR engine is silent wet, and nothing breaks.
    Reverb none;
    none.prepare (rate);
    none.apply (s, true);
    float a = 1.0f, b = 1.0f;
    for (int i = 0; i < 100; ++i) none.process (a, b);
    CHECK (a == 0.0f && b == 0.0f);
}

TEST_CASE (c09_changing_the_impulse_while_playing_fades_and_does_not_click)
{
    const double rate = 48000.0;
    ReverbSettings s;
    s.on = true; s.impulse = true; s.mix = 0.5f;
    Reverb verb;
    verb.prepare (rate);
    verb.offerImpulse (ImpulseResponse::build ("a", roomLike (48000, 30, rate, 1.0), {}, rate));
    verb.apply (s, true);
    std::vector<float> y;
    const auto play = [&] (int n)
    {
        for (int i = 0; i < n; ++i)
        {
            float a = static_cast<float> (0.25 * std::sin (2.0 * pi * 220.0 * static_cast<double> (y.size()) / rate)), b = a;
            verb.process (a, b);
            y.push_back (a);
        }
    };
    play (48000);
    const double normal = maxStep (y, 24000, y.size());
    verb.offerImpulse (ImpulseResponse::build ("b", roomLike (48000, 31, rate, 2.0), {}, rate));
    play (48000);
    CHECK (verb.impulseInUse()->name == "b");
    auto old = verb.takeRetiredImpulse();
    CHECK (old != nullptr && old->name == "a");
    const double during = maxStep (y, 48000, y.size());
    std::printf ("  largest step while the impulse changed: %.2f times the steady one\n", during / normal);
    CHECK (during <= 3.0 * normal);
}

// ---------------------------------------------------------------- cost

TEST_CASE (report_cost_of_the_ir_reverb)
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (double seconds : { 2.0, 6.0 })
        {
            const auto taps = static_cast<std::size_t> (seconds * rate);
            Convolver c;
            c.prepare (rate);
            c.offer (ImpulseResponse::build ("cost", roomLike (taps, 40, rate, seconds), roomLike (taps, 41, rate, seconds), rate));
            c.adopt();
            const auto x = noise (static_cast<std::size_t> (rate), 42, 0.5);
            float l = 0.0f, r = 0.0f;
            double best = 1.0e9, worstBlock = 0.0;
            for (int go = 0; go < 3; ++go)
            {
                const auto start = std::chrono::steady_clock::now();
                auto blockStart = start;
                for (std::size_t i = 0; i < x.size(); ++i)
                {
                    c.process (x[i], l, r);
                    if ((i & 255) == 255)
                    {
                        const auto now = std::chrono::steady_clock::now();
                        worstBlock = std::max (worstBlock, std::chrono::duration<double> (now - blockStart).count() / (256.0 / rate));
                        blockStart = now;
                    }
                }
                best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count());
            }
            std::printf ("  %3.0f kHz, %.0f s impulse: %.2f%% of one core on average, worst 256-sample block %.1f%%\n",
                         rate / 1000.0, seconds, best * 100.0, worstBlock * 100.0);
            CHECK (std::isfinite (l));
        }
    // One of the owner's impulses, if the folder is on this computer (not needed to pass).
    const auto files = impulses::scan (impulses::defaultFolder());
    if (! files.empty())
    {
        const auto list = impulses::pick (files, numImpulses);
        std::string error;
        const auto start = std::chrono::steady_clock::now();
        const auto ir = impulses::load (std::string (impulses::defaultFolder()) + "/" + list[0], 48000.0, error);
        const double ms = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() * 1000.0;
        std::printf ("  IR folder: %zu files, list of %zu; IR 1 \"%s\" loads in %.0f ms (%zu taps at 48 kHz)\n",
                     files.size(), list.size(), ir ? ir->name.c_str() : error.c_str(), ms, ir ? ir->taps : std::size_t (0));
    }
}

int main() { return testing_::runAll(); }
