// Phases 7 and 8: drawn and wavetable waves, WAV import, and the FM routes.
#include "Spectrum.h"
#include "TestHarness.h"

#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

using namespace testutil;
using namespace synth;

namespace
{
    using Bytes = std::vector<unsigned char>;

    void put32 (Bytes& b, std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back (static_cast<unsigned char> (v >> (8 * i))); }
    void put16 (Bytes& b, std::uint32_t v) { b.push_back (static_cast<unsigned char> (v)); b.push_back (static_cast<unsigned char> (v >> 8)); }
    void tag (Bytes& b, const char* t)     { b.insert (b.end(), t, t + 4); }

    // bits 8, 16, 24 or 32 PCM; 33 means 32-bit float.
    Bytes makeWav (const std::vector<double>& samples, int bits, int channels = 1, bool extensible = false)
    {
        const bool floating = bits == 33;
        const int width = floating ? 4 : bits / 8;
        Bytes data;
        for (double v : samples)
            for (int c = 0; c < channels; ++c)
            {
                const double x = c == 0 ? v : -v;                    // only the first channel counts
                if (floating)
                {
                    const float f = static_cast<float> (x);
                    std::uint32_t u;
                    std::memcpy (&u, &f, 4);
                    put32 (data, u);
                }
                else if (bits == 8)
                    data.push_back (static_cast<unsigned char> (std::lround (std::min (255.0, 128 + x * 128))));
                else
                {
                    const auto i = static_cast<std::int32_t> (std::llround (x * (std::pow (2.0, bits - 1) - 1)));
                    for (int k = 0; k < width; ++k)
                        data.push_back (static_cast<unsigned char> (static_cast<std::uint32_t> (i) >> (8 * k)));
                }
            }
        Bytes fmt;
        put16 (fmt, extensible ? 0xFFFE : (floating ? 3 : 1));
        put16 (fmt, static_cast<std::uint32_t> (channels));
        put32 (fmt, 48000);
        put32 (fmt, static_cast<std::uint32_t> (48000 * channels * width));
        put16 (fmt, static_cast<std::uint32_t> (channels * width));
        put16 (fmt, static_cast<std::uint32_t> (width * 8));
        if (extensible)
        {
            put16 (fmt, 22); put16 (fmt, static_cast<std::uint32_t> (width * 8)); put32 (fmt, 0);
            put16 (fmt, floating ? 3 : 1);
            const unsigned char guid[14] = { 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 };
            fmt.insert (fmt.end(), guid, guid + 14);
        }
        Bytes out;
        tag (out, "RIFF"); put32 (out, static_cast<std::uint32_t> (20 + fmt.size() + data.size())); tag (out, "WAVE");
        tag (out, "fmt "); put32 (out, static_cast<std::uint32_t> (fmt.size())); out.insert (out.end(), fmt.begin(), fmt.end());
        tag (out, "data"); put32 (out, static_cast<std::uint32_t> (data.size())); out.insert (out.end(), data.begin(), data.end());
        return out;
    }

    std::vector<double> cycles (int frames, int length = waveFrameSize)
    {
        std::vector<double> v;
        for (int f = 0; f < frames; ++f)
            for (int i = 0; i < length; ++i)
                v.push_back (0.9 * std::sin (2.0 * pi * (f + 1) * i / waveFrameSize));
        return v;
    }

    WaveData drawn (const std::function<double (double)>& shape)
    {
        std::vector<float> c (waveFrameSize);
        for (int i = 0; i < waveFrameSize; ++i)
            c[static_cast<std::size_t> (i)] = static_cast<float> (shape (static_cast<double> (i) / waveFrameSize));
        return waveFromCycle (c.data(), waveFrameSize);
    }

    Patch tablePatch (const WaveTable* table, OscSource source = OscSource::wavetable)
    {
        auto p = cleanPatch();
        p.layer[0].osc[0].source = source;
        p.layer[0].osc[0].table = table;
        return p;
    }

    std::vector<double> take (Rig& rig, int n)
    {
        const auto from = rig.render (n);
        return { rig.left.begin() + static_cast<std::ptrdiff_t> (from), rig.left.end() };
    }
}

// ---------------------------------------------------------------- Phase 7

TEST_CASE (p7_wav_formats_that_work)
{
    for (int bits : { 8, 16, 24, 32, 33 })
        for (int channels : { 1, 2 })
            for (bool extensible : { false, true })
            {
                const auto file = makeWav (cycles (2), bits, channels, extensible);
                WaveData w;
                const auto reason = readWavetableWav (file.data(), file.size(), w);
                CHECK (reason.empty() && w.frames() == 2);
                if (w.frames() != 2) { std::printf ("  %d bits, %d ch: %s\n", bits, channels, reason.c_str()); continue; }
                const double expected = 0.9 * 32767.0, tolerance = bits == 8 ? 300.0 : 3.0;
                CHECK (std::abs (w.samples[waveFrameSize / 4] - expected) < tolerance);
            }
    for (int frames : { 1, 256 })
    {
        const auto file = makeWav (cycles (frames), 16);
        WaveData w;
        CHECK (readWavetableWav (file.data(), file.size(), w).empty() && w.frames() == frames);
        CHECK (WaveTable::build (w) != nullptr);
    }
}

TEST_CASE (p7_bad_wav_files_fail_safely)
{
    const auto good = makeWav (cycles (1), 16);
    std::vector<std::pair<const char*, Bytes>> bad;
    bad.push_back ({ "empty", {} });
    bad.push_back ({ "text", { 'h', 'e', 'l', 'l', 'o' } });
    bad.push_back ({ "half a header", Bytes (good.begin(), good.begin() + 20) });
    bad.push_back ({ "cut off", Bytes (good.begin(), good.end() - 100) });
    bad.push_back ({ "not a whole frame", makeWav (cycles (1, 2000), 16) });
    bad.push_back ({ "no samples", makeWav ({}, 16) });
    bad.push_back ({ "257 frames", makeWav (std::vector<double> (257 * waveFrameSize, 0.1), 8) });
    auto compressed = good; compressed[20] = 2;
    bad.push_back ({ "compressed", compressed });
    auto noChannels = good; noChannels[22] = 0;
    bad.push_back ({ "no channels", noChannels });
    auto oddDepth = good; oddDepth[34] = 12;
    bad.push_back ({ "12 bit", oddDepth });
    auto hugeChunk = good; hugeChunk[40] = hugeChunk[41] = hugeChunk[42] = hugeChunk[43] = 0xFF;
    bad.push_back ({ "length past the end", hugeChunk });
    const auto before = sineWave();
    for (const auto& [name, file] : bad)
    {
        auto w = before;
        const auto reason = readWavetableWav (file.data(), file.size(), w);
        if (reason.empty() || ! (w == before))
            std::printf ("  accepted or changed: %s\n", name);
        CHECK (! reason.empty());
        CHECK (w == before);
    }
    // A float file with NaN and huge values is read as safe samples.
    auto values = cycles (1);
    values[5] = std::numeric_limits<double>::quiet_NaN();
    values[6] = 1.0e30;
    values[7] = -std::numeric_limits<double>::infinity();
    const auto file = makeWav (values, 33);
    WaveData w;
    if (readWavetableWav (file.data(), file.size(), w).empty())
        CHECK (w.samples[5] == 0 && std::abs (w.samples[6]) <= 32767 && std::abs (w.samples[7]) <= 32767);

    // 20,000 damaged copies: no crash; every result is a whole wave or an untouched one.
    Random r;
    r.seed (11);
    int loaded = 0;
    for (int n = 0; n < 20000; ++n)
    {
        auto f = good;
        const int hits = 1 + static_cast<int> (r.next() % 6);
        for (int h = 0; h < hits; ++h)
        {
            const std::size_t at = (r.next() % 3 == 0) ? r.next() % f.size() : r.next() % 48;
            f[at] = static_cast<unsigned char> (r.next());
        }
        if (r.next() % 5 == 0)
            f.resize (r.next() % f.size());
        auto out = before;
        const auto reason = readWavetableWav (f.data(), f.size(), out);
        loaded += reason.empty() ? 1 : 0;
        CHECK (reason.empty() ? out.isValid() : out == before);
    }
    std::printf ("  20000 damaged files: %d read, %d refused\n", loaded, 20000 - loaded);
}

TEST_CASE (p7_tables_play_in_tune_and_scan)
{
    const auto table = WaveTable::build (sineWave());
    for (double rate : { 44100.0, 192000.0 })
        for (int note : { 33, 69, 93 })
        {
            Rig rig (tablePatch (table.get(), OscSource::drawn), rate);
            rig.on (note, 127);
            rig.seconds (0.1);
            const auto from = rig.seconds (0.5);
            CHECK (std::abs (cents (frequencyOf (rig.left, from, rig.left.size(), rate), noteHz (note))) < 0.5);
        }
    // Two frames: harmonic 1 and harmonic 2. Position 0 plays the first, 1 the second.
    WaveData two;
    two.samples = sineWave().samples;
    const auto second = drawn ([] (double p) { return std::sin (4.0 * pi * p); });
    two.samples.insert (two.samples.end(), second.samples.begin(), second.samples.end());
    const auto scan = WaveTable::build (two);
    const auto pitchAt = [&] (float position)
    {
        auto p = tablePatch (scan.get());
        p.layer[0].osc[0].position = position;
        Rig rig (p);
        rig.on (57, 127);
        rig.seconds (0.1);
        const auto from = rig.seconds (0.5);
        return frequencyOf (rig.left, from, rig.left.size(), 48000.0);
    };
    CHECK (std::abs (cents (pitchAt (0.0f), 220.0)) < 0.5);
    CHECK (std::abs (cents (pitchAt (1.0f), 440.0)) < 0.5);
    // An empty table slot is silent, not a crash.
    Rig rig (tablePatch (nullptr));
    rig.on (60);
    rig.seconds (0.1);
    CHECK (std::isfinite (peak (rig.left, 0, rig.left.size())));
}

TEST_CASE (p7_table_aliasing_at_high_notes)
{
    const struct { const char* name; WaveData wave; } waves[] = {
        { "drawn saw", drawn ([] (double p) { return 2.0 * p - 1.0; }) },
        { "drawn square", drawn ([] (double p) { return p < 0.5 ? 1.0 : -1.0; }) },
        { "drawn 5% pulse", drawn ([] (double p) { return p < 0.05 ? 1.0 : -1.0; }) } };
    double worst = -400.0;
    for (const auto& w : waves)
    {
        const auto table = WaveTable::build (w.wave);
        for (int factor : { 2, 4 })
            for (double rate : { 44100.0, 48000.0 })
                for (int note : { 72, 84, 96, 108 })
                {
                    Rig rig (tablePatch (table.get()), rate, factor);
                    rig.on (note, 127);
                    rig.seconds (0.25);
                    const double db = analyse (take (rig, static_cast<int> (fftSize)), noteHz (note), rate).belowFundamentalDb;
                    worst = std::max (worst, db);
                    if (db > -35.0)
                        std::printf ("  over: %s note %d %.0f Hz %dx: %.1f dB\n", w.name, note, rate, factor, db);
                    CHECK (db <= -35.0);
                }
    }
    std::printf ("  48 table cases; worst %.1f dB (limit -35)\n", worst);
}

TEST_CASE (p7_swapping_a_table_does_not_click)
{
    const auto a = WaveTable::build (sineWave());
    const auto b = WaveTable::build (drawn ([] (double p) { return 0.8 * std::sin (2.0 * pi * p + 2.0); }));
    auto p = tablePatch (a.get());
    Rig rig (p);
    rig.on (45, 127);
    rig.seconds (0.3);
    const double normal = maxStep (rig.left, 4800, rig.left.size());
    double worst = 0.0;
    Random r;
    r.seed (4);
    for (int i = 0; i < 200; ++i)
    {
        p.layer[0].osc[0].table = (i & 1) != 0 ? a.get() : b.get();
        rig.set (p);
        const auto from = rig.render (600 + static_cast<int> (r.next() % 400));
        worst = std::max (worst, maxStep (rig.left, from, rig.left.size()));
    }
    std::printf ("  largest step %.2f times the steady tone's\n", worst / normal);
    CHECK (worst < 1.5 * normal);
}

// ---------------------------------------------------------------- Phase 8

namespace
{
    const WaveTable* sineTable()
    {
        static const auto table = WaveTable::build (sineWave());
        return table.get();
    }

    // Two sine oscillators (the drawn sine), only the carrier heard.
    Patch sinePair (int carrier, int modulator, float amount)
    {
        auto p = cleanPatch();
        for (auto& o : p.layer[0].osc)
        {
            o.source = OscSource::drawn;
            o.table = sineTable();
            o.level = 0.0f;
        }
        p.layer[0].osc[static_cast<std::size_t> (carrier)].level = 0.7f;
        p.layer[0].osc[static_cast<std::size_t> (carrier)].fmFrom = modulator + 1;
        p.layer[0].osc[static_cast<std::size_t> (carrier)].fmAmount = amount;
        return p;
    }

    std::vector<float> played (const Patch& p, int note = 57, double seconds = 0.5)
    {
        Rig rig (p);
        rig.on (note, 127);
        rig.seconds (seconds);
        return rig.left;
    }
}

TEST_CASE (p8_all_six_oscillator_routes_work)
{
    for (int carrier = 0; carrier < 3; ++carrier)
        for (int modulator = 0; modulator < 3; ++modulator)
        {
            if (carrier == modulator)
                continue;
            const auto off = played (sinePair (carrier, modulator, 0.0f));
            auto p = sinePair (carrier, modulator, 0.6f);
            const auto on = played (p);
            CHECK (on != off);
            CHECK (peak (on, 0, on.size()) < 1.0);
            // The modulator's pitch matters: moving it moves the sidebands.
            p.layer[0].osc[static_cast<std::size_t> (modulator)].semitones = 7.0f;
            CHECK (played (p) != on);
            // The sound stays put with the modulator also audible or not.
            auto none = sinePair (carrier, modulator, 0.0f);
            none.layer[0].osc[static_cast<std::size_t> (carrier)].fmFrom = 0;
            CHECK (played (none) == off);
        }
    // Choosing itself does nothing.
    auto self = sinePair (0, 0, 1.0f);
    auto plain = sinePair (0, 0, 0.0f);
    plain.layer[0].osc[0].fmFrom = 0;
    CHECK (played (self) == played (plain));
}

TEST_CASE (p8_sidebands_are_where_fm_puts_them)
{
    // Carrier 440 Hz, modulator a twelfth above (3 times): lines at 440 +/- k * 1320.
    auto p = sinePair (0, 1, 0.5f);
    p.layer[0].osc[1].octave = 1;
    p.layer[0].osc[1].semitones = 7.019550f;
    Rig rig (p);
    rig.on (69, 127);
    rig.seconds (0.25);
    const auto y = take (rig, static_cast<int> (fftSize));
    std::vector<std::complex<double>> a (fftSize);
    for (std::size_t i = 0; i < fftSize; ++i) a[i] = y[i] * spectrumWindow (i);
    fft (a);
    const auto level = [&] (double hz)
    {
        double m = 0.0;
        const long centre = std::lround (hz / (48000.0 / fftSize));
        for (long b = centre - 3; b <= centre + 3; ++b) m = std::max (m, std::abs (a[static_cast<std::size_t> (b)]));
        return toDb (m);
    };
    const double top = std::max (level (440.0), std::max (level (880.0), level (1760.0)));
    std::printf ("  dB below the strongest: 440 %.0f, 880 %.0f, 1760 %.0f, 1100 %.0f, 1320 %.0f, 2200 %.0f\n", level (440.0) - top,
                 level (880.0) - top, level (1760.0) - top, level (1100.0) - top, level (1320.0) - top, level (2200.0) - top);
    CHECK (level (880.0) > top - 30.0 && level (1760.0) > top - 30.0);   // |440 - 1320|, 440 + 1320
    CHECK (level (1100.0) < top - 50.0 && level (1320.0) < top - 40.0);
}

TEST_CASE (p8_filter_fm_works_for_both_filters)
{
    for (int which = 0; which < 2; ++which)
        for (int from = 0; from < 3; ++from)
        {
            auto p = cleanPatch (Waveform::saw);
            auto& l = p.layer[0];
            (which == 0 ? l.svf.on : l.ladder.on) = true;
            l.svf.cutoffHz = l.ladder.cutoffHz = 1000.0f;
            l.ladder.resonance = l.svf.resonance = 0.8f;
            l.filterFmFrom = from + 1;
            const auto off = played (p);
            (which == 0 ? l.svf.fmAmount : l.ladder.fmAmount) = 0.7f;
            const auto on = played (p);
            CHECK (on != off);
            bool finite = true;
            for (float v : on) finite = finite && std::isfinite (v);
            CHECK (finite && peak (on, 0, on.size()) < 4.0);
            l.filterFmFrom = 0;
            CHECK (played (p) == off);
        }
}

TEST_CASE (p8_t05_aliasing_for_each_fm_mode)
{
    // Integer ratios keep every true line on the carrier's harmonic grid, so anything
    // between the lines is aliasing. Judged as D107 words it: against the fundamental.
    struct Mode { const char* name; int kind, ratioOctaves, pair; };
    const Mode modes[] = { { "sine by sine, ratio 1", 0, 0, 0 }, { "sine by sine, ratio 2", 0, 1, 0 },
                           { "triangle by triangle, 1", 0, 0, 1 }, { "triangle by triangle, 2", 0, 1, 1 },
                           { "saw by sine, ratio 1", 0, 0, 2 }, { "saw by sine, ratio 2", 0, 1, 2 },
                           { "filter FM into SVF", 2, 0, 0 }, { "filter FM into ladder", 3, 0, 0 } };
    int failedTotal = 0;
    for (const auto& mode : modes)
        for (float amount : { 0.25f, 0.5f, 1.0f })
        {
            double worst = -400.0, worstStrongest = -400.0;
            int failed = 0, cases = 0;
            std::string where;
            for (int factor : { 2, 4 })
                for (double rate : { 44100.0, 48000.0 })
                    for (int note : { 72, 84, 96, 108 })
                    {
                        Patch p;
                        if (mode.kind < 2)
                        {
                            p = sinePair (0, 1, amount);
                            p.layer[0].osc[1].octave = mode.ratioOctaves;
                            for (int o = 0; o < 2; ++o)
                                if (mode.pair == 1 || (mode.pair == 2 && o == 0))
                                {
                                    auto& osc = p.layer[0].osc[static_cast<std::size_t> (o)];
                                    osc.source = OscSource::analog;
                                    osc.wave = mode.pair == 1 ? Waveform::triangle : Waveform::saw;
                                    osc.shape = 0.0f;
                                }
                        }
                        else
                        {
                            p = cleanPatch (Waveform::saw);
                            auto& l = p.layer[0];
                            l.osc[1] = l.osc[0];
                            l.osc[1].level = 0.0f;
                            l.osc[1].wave = Waveform::triangle;
                            l.osc[1].shape = 1.0f;
                            l.filterFmFrom = 2;
                            if (mode.kind == 2) { l.svf.on = true; l.svf.cutoffHz = 3000.0f; l.svf.resonance = 0.5f; l.svf.fmAmount = amount; }
                            else                { l.ladder.on = true; l.ladder.cutoffHz = 3000.0f; l.ladder.resonance = 0.5f; l.ladder.fmAmount = amount; }
                        }
                        Rig rig (p, rate, factor);
                        rig.on (note, 127);
                        rig.seconds (0.25);
                        const auto r = analyse (take (rig, static_cast<int> (fftSize)), noteHz (note), rate);
                        ++cases;
                        worstStrongest = std::max (worstStrongest, r.belowStrongestDb);
                        if (r.belowFundamentalDb > worst)
                        {
                            worst = r.belowFundamentalDb;
                            where = "note " + std::to_string (note) + ", " + std::to_string (static_cast<int> (rate)) + " Hz, "
                                    + std::to_string (factor) + "x";
                        }
                        failed += r.belowFundamentalDb <= -35.0 ? 0 : 1;
                    }
            std::printf ("  %-24s amount %3.0f%%: %2d of %d over; worst %6.1f dB (%s); against the strongest line %6.1f dB\n",
                         mode.name, amount * 100.0f, failed, cases, worst, where.c_str(), worstStrongest);
            failedTotal += failed;
        }
    CHECK (failedTotal == 0);
}

int main() { return testing_::runAll(); }
