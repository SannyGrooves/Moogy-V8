#include "TestHarness.h"
#include "synth/TestToneEngine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <new>
#include <random>
#include <vector>

// Counts global operator new while armed. It does not see direct malloc calls or locks.
static std::atomic<bool> countAllocations { false };
static std::atomic<int>  allocations { 0 };

void* operator new (std::size_t size)
{
    if (countAllocations) ++allocations;
    if (void* p = std::malloc (size != 0 ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept              { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

using synth::TestToneEngine;

static std::vector<float> renderMono (TestToneEngine& e, int n)
{
    std::vector<float> out (static_cast<std::size_t> (n), 99.0f);
    e.render (out.data(), nullptr, n);
    return out;
}

static float peak (const std::vector<float>& v)
{
    float p = 0.0f;
    for (float x : v) p = std::max (p, std::fabs (x));
    return p;
}

// Frequency from interpolated rising zero crossings.
static double measureHz (const std::vector<float>& v, double rate)
{
    double first = -1.0, last = -1.0;
    int periods = -1;
    for (std::size_t i = 1; i < v.size(); ++i)
        if (v[i - 1] < 0.0f && v[i] >= 0.0f)
        {
            const double at = static_cast<double> (i - 1) + v[i - 1] / (v[i - 1] - v[i]);
            if (first < 0.0) first = at;
            last = at;
            ++periods;
        }
    return periods > 0 ? periods * rate / (last - first) : 0.0;
}

static const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };

TEST_CASE (idle_output_is_exact_zero_in_both_channels)
{
    TestToneEngine e;
    e.prepare (48000.0);
    std::vector<float> l (512, 1.0f), r (512, 1.0f);
    e.render (l.data(), r.data(), 512);
    CHECK (peak (l) == 0.0f);
    CHECK (peak (r) == 0.0f);
}

TEST_CASE (pitch_is_within_one_cent_at_supported_rates)
{
    for (double rate : rates)
        for (int note : { 33, 69, 105 })
        {
            TestToneEngine e;
            e.prepare (rate);
            CHECK (e.isSampleRateSupported());
            e.noteOn (note, 127);
            renderMono (e, static_cast<int> (rate / 10));
            const double hz = measureHz (renderMono (e, static_cast<int> (rate * 2)), rate);
            const double want = 440.0 * std::pow (2.0, (note - 69) / 12.0);
            CHECK (hz > 0.0 && std::fabs (1200.0 * std::log2 (hz / want)) < 1.0);
        }
}

TEST_CASE (note_off_reaches_exact_zero_after_release)
{
    for (double rate : rates)
    {
        TestToneEngine e;
        e.prepare (rate);
        e.noteOn (60, 127);
        CHECK (peak (renderMono (e, 4096)) > 0.19f);
        e.noteOff (60);
        renderMono (e, static_cast<int> (rate * TestToneEngine::releaseSeconds) + 4);
        CHECK (peak (renderMono (e, 1024)) == 0.0f);
    }
}

TEST_CASE (level_stays_bounded_without_large_steps)
{
    TestToneEngine e;
    e.prepare (48000.0);
    e.noteOn (69, 127);
    auto a = renderMono (e, 1000);
    e.noteOn (81, 40);                  // overlapping note with new level
    auto b = renderMono (e, 1000);
    e.noteOff (81);
    e.noteOff (69);
    auto c = renderMono (e, 2000);
    a.insert (a.end(), b.begin(), b.end());
    a.insert (a.end(), c.begin(), c.end());
    float step = 0.0f;
    for (std::size_t i = 1; i < a.size(); ++i) step = std::max (step, std::fabs (a[i] - a[i - 1]));
    CHECK (peak (a) <= TestToneEngine::peakLevel + 1.0e-6f);
    CHECK (step < 0.03f);               // 880 Hz at full level moves about 0.023 per sample
}

TEST_CASE (held_notes_return_and_do_not_stick)
{
    TestToneEngine e;
    e.prepare (48000.0);
    e.noteOn (57, 100);
    e.noteOn (69, 100);
    e.noteOn (69, 100);                 // duplicate note-on
    CHECK (e.heldNoteCount() == 2);
    e.noteOff (69);
    renderMono (e, 4800);
    CHECK (std::fabs (measureHz (renderMono (e, 48000), 48000.0) - 220.0) < 0.1);
    e.noteOff (57);
    e.noteOff (57);
    CHECK (e.heldNoteCount() == 0);
    renderMono (e, 2000);
    CHECK (peak (renderMono (e, 512)) == 0.0f);
}

TEST_CASE (raw_midi_messages_are_handled)
{
    TestToneEngine e;
    e.prepare (48000.0);
    const std::uint8_t on[]       { 0x93, 60, 100 };
    const std::uint8_t offAsOn[]  { 0x93, 60, 0 };
    const std::uint8_t off[]      { 0x83, 60, 64 };
    const std::uint8_t notesOff[] { 0xb0, 123, 0 };
    const std::uint8_t soundOff[] { 0xb0, 120, 0 };

    e.handleMidi (on, 3);       CHECK (e.heldNoteCount() == 1);
    e.handleMidi (offAsOn, 3);  CHECK (e.heldNoteCount() == 0);
    e.handleMidi (on, 3);
    e.handleMidi (off, 3);      CHECK (e.heldNoteCount() == 0);
    e.handleMidi (on, 3);       renderMono (e, 1000);
    e.handleMidi (notesOff, 3); CHECK (e.heldNoteCount() == 0);
    renderMono (e, 2000);       CHECK (peak (renderMono (e, 64)) == 0.0f);
    e.handleMidi (on, 3);       renderMono (e, 1000);
    e.handleMidi (soundOff, 3); CHECK (peak (renderMono (e, 64)) == 0.0f);

    const std::uint8_t badData[] { 0x90, 200, 100 };
    e.handleMidi (badData, 3);
    e.handleMidi (on, 2);
    e.handleMidi (nullptr, 3);
    e.noteOn (-1, 100);
    e.noteOn (128, 100);
    e.noteOff (500);
    CHECK (e.heldNoteCount() == 0);
}

TEST_CASE (all_128_notes_can_be_held)
{
    TestToneEngine e;
    e.prepare (48000.0);
    for (int pass = 0; pass < 2; ++pass)
        for (int n = 0; n < 128; ++n) e.noteOn (n, 100);
    CHECK (e.heldNoteCount() == 128);
    for (int n = 0; n < 128; ++n) e.noteOff (n);
    CHECK (e.heldNoteCount() == 0);
}

TEST_CASE (block_partitioning_is_bit_exact)
{
    TestToneEngine a, b;
    a.prepare (48000.0);
    b.prepare (48000.0);
    a.noteOn (64, 90);
    b.noteOn (64, 90);
    const auto whole = renderMono (a, 10000);
    std::vector<float> parts;
    const int sizes[] = { 0, 1, 2, 63, 0, 4096, 1, 777 };
    for (int k = 0; parts.size() < whole.size(); ++k)
    {
        const int n = std::min (sizes[k % 8], static_cast<int> (whole.size() - parts.size()));
        const auto block = renderMono (b, n);
        parts.insert (parts.end(), block.begin(), block.end());
    }
    CHECK (parts == whole);
    CHECK (peak (renderMono (a, 20000)) <= TestToneEngine::peakLevel + 1.0e-6f);  // oversized block
}

TEST_CASE (unusual_sample_rates_are_safe_and_marked)
{
    const double bad[] = { 0.0, -48000.0, std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity() };
    for (double rate : bad)
    {
        TestToneEngine e;
        e.prepare (rate);
        e.noteOn (60, 100);
        CHECK (! e.isSampleRateSupported());
        CHECK (peak (renderMono (e, 256)) == 0.0f);
    }
    TestToneEngine low;
    low.prepare (8000.0);
    CHECK (! low.isSampleRateSupported());
    low.noteOn (127, 127);              // above the usable range
    CHECK (peak (renderMono (low, 256)) == 0.0f);
}

TEST_CASE (random_events_stay_finite_and_bounded)
{
    std::mt19937 rng (12345);
    for (double rate : rates)
    {
        TestToneEngine e;
        e.prepare (rate);
        bool ok = true;
        for (int i = 0; i < 3000; ++i)
        {
            const std::uint8_t msg[] { static_cast<std::uint8_t> (0x80 + rng() % 0x70),
                                       static_cast<std::uint8_t> (rng() % 128),
                                       static_cast<std::uint8_t> (rng() % 128) };
            e.handleMidi (msg, 3);
            for (float x : renderMono (e, static_cast<int> (rng() % 128)))
                ok = ok && std::isfinite (x) && std::fabs (x) <= TestToneEngine::peakLevel + 1.0e-6f;
        }
        CHECK (ok);
    }
}

TEST_CASE (midi_and_render_do_not_call_operator_new)
{
    TestToneEngine e;
    e.prepare (48000.0);
    std::vector<float> l (4096), r (4096);
    allocations = 0;
    countAllocations = true;
    for (int n = 0; n < 128; ++n) e.noteOn (n, 100);
    e.render (l.data(), r.data(), 4096);
    e.allNotesOff();
    e.render (l.data(), r.data(), 4096);
    e.reset();
    countAllocations = false;
    CHECK (allocations == 0);
}

int main() { return testing_::runAll(); }
