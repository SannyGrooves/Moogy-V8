// Phase 2 engine additions: setPatch, bypass, output level and fixed latency.
// These are the engine-level parts of P08, P11 and P17; the plug-in tests repeat them.
#include "RandomPatch.h"
#include "TestHarness.h"

#include <cstring>

using namespace testutil;
using namespace synth;

namespace
{
    std::unique_ptr<SynthEngine> makeEngine (double rate, int factor, int fixedLatency)
    {
        auto engine = std::make_unique<SynthEngine>();
        SynthEngine::Options o;
        o.oversampling = factor;
        o.fixedLatencySamples = fixedLatency;
        engine->prepare (rate, o);
        return engine;
    }

    bool same (const std::vector<float>& a, const std::vector<float>& b)
    {
        return a.size() == b.size() && std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0;
    }

    bool allZero (const std::vector<float>& x, std::size_t from)
    {
        for (std::size_t i = from; i < x.size(); ++i)
            if (x[i] != 0.0f)
                return false;
        return true;
    }
}

TEST_CASE (set_patch_sounds_exactly_like_publish_patch)
{
    PatchMaker make (21);
    long samples = 0;
    int different = 0;
    for (int trial = 0; trial < 12; ++trial)
    {
        Rig a (48000.0, trial % 2 == 0 ? 2 : 4), b (48000.0, trial % 2 == 0 ? 2 : 4);
        for (int block = 0; block < 60; ++block)
        {
            if (block % 3 == 0)
            {
                Patch p = make.make();
                p.outputLevelDb = make.between (-60.0f, 6.0f);
                a.engine->publishPatch (p);
                b.engine->setPatch (p);
            }
            for (int e = 0; e < 3; ++e)
            {
                std::uint8_t d[3];
                make.midi (d);
                const int size = (d[0] & 0xF0) == 0xD0 ? 2 : 3;
                a.engine->handleMidi (d, size);
                b.engine->handleMidi (d, size);
            }
            const int n = 1 + make.pick (300);
            a.render (n);
            b.render (n);
            samples += n;
        }
        different += same (a.left, b.left) && same (a.right, b.right) ? 0 : 1;
    }
    std::printf ("  12 runs, %ld samples each way: %d runs differ\n", samples, different);
    CHECK (different == 0);
}

TEST_CASE (reset_keeps_the_newest_patch_however_it_arrived)
{
    Patch a, b;
    a.layer[0].svf.cutoffHz = 700.0f;
    b.layer[0].svf.cutoffHz = 1500.0f;
    Rig rig;
    rig.engine->publishPatch (a);
    rig.render (64);
    rig.engine->setPatch (b);                    // applied directly
    rig.engine->reset();
    CHECK (rig.engine->patch().layer[0].svf.cutoffHz == 1500.0f);

    Rig other;
    other.engine->publishPatch (a);              // published, never rendered
    other.engine->reset();
    CHECK (other.engine->patch().layer[0].svf.cutoffHz == 700.0f);

    Rig third;
    third.engine->setPatch (b);
    third.engine->prepare (96000.0);
    CHECK (third.engine->patch().layer[0].svf.cutoffHz == 1500.0f);
}

TEST_CASE (output_level_0_db_is_bit_exact_and_other_levels_are_accurate)
{
    // OutputStage at 0 dB without padding, with the output multiband off, is the multiband's
    // lookahead delay and nothing else: no limiter follows it since 1.3. (The multiband has
    // its own bit-exact tests in MultibandTests.cpp.)
    OutputStage stage;
    stage.prepare (48000.0, 0, 0.005);
    stage.setLevel (0.0, true);
    {
        synth::MultibandSettings off;
        off.on = false;
        stage.multiband.setSettings (off, true);
    }
    const auto delay = static_cast<std::size_t> (stage.latencySamples());
    Random random;
    random.seed (5);
    std::vector<float> in;
    long differ = 0;
    for (std::size_t i = 0; i < 200000; ++i)
    {
        float a = static_cast<float> (random.bipolar() * 1.5), b = a;
        in.push_back (a);
        stage.process (a, b);
        const float want = i < delay ? 0.0f : in[i - delay];
        differ += std::memcmp (&a, &want, sizeof a) != 0 || std::memcmp (&b, &want, sizeof b) != 0 ? 1 : 0;
    }
    CHECK (delay == 240);
    CHECK (differ == 0);

    // A quiet note, so the limiter stays out of the way even at +6 dB.
    auto quiet = cleanPatch (Waveform::saw);
    quiet.layer[0].osc[0].level = 0.2f;
    Rig reference (quiet);
    reference.on (60);
    reference.seconds (0.5);
    CHECK (peak (reference.left, 0, reference.left.size()) * 2.0 < std::pow (10.0, -1.0 / 20.0));
    double worstDb = 0.0;
    for (float db : { -59.9f, -30.0f, -6.0f, -0.5f, 0.5f, 6.0f })
    {
        auto p = quiet;
        p.outputLevelDb = db;
        Rig rig (p);
        rig.on (60);
        rig.seconds (0.5);
        const double measured = toDb (rms (rig.left, 12000, 24000) / rms (reference.left, 12000, 24000));
        worstDb = std::max (worstDb, std::abs (measured - db));
    }
    std::printf ("  200000 samples at 0 dB: %ld differ; worst level error %.5f dB (limit 0.01)\n", differ, worstDb);
    CHECK (worstDb <= 0.01);
}

TEST_CASE (output_off_reaches_exact_zero_after_its_ramp)
{
    for (double rate : hostRates)
    {
        auto p = cleanPatch (Waveform::saw);
        Rig rig (p, rate);
        rig.on (57);
        rig.seconds (0.2);
        CHECK (peak (rig.left, rig.left.size() - 1000, rig.left.size()) > 0.1);
        p.outputLevelDb = -60.0f;
        rig.set (p);
        const auto from = rig.seconds (0.1);
        const auto ramp = static_cast<std::size_t> (std::lround (SynthEngine::rampSeconds * rate))
                          + static_cast<std::size_t> (synth::MultibandLimiter::lookaheadSamples (rate));   // + the lookahead
        CHECK (allZero (rig.left, from + ramp));
        CHECK (allZero (rig.right, from + ramp));
    }
}

TEST_CASE (plus_6_db_and_loud_playing_stays_finite_and_the_multiband_turns_it_down)
{
    // No limiter since 1.3: the output may pass 0 dBFS. The multiband (fully wet) must bring
    // the loud chord down compared with it off, and nothing may become non-finite.
    double top[2] = {};
    for (int k = 0; k < 2; ++k)
    {
        auto p = cleanPatch (Waveform::saw);
        p.layer[0].osc[0].level = 1.0f;
        p.outputLevelDb = 6.0f;
        p.multiband.on = k == 0;
        p.multiband.mix = 1.0f;
        Rig rig (p);
        for (int note = 36; note < 52; ++note)
            rig.on (note, 127);
        rig.seconds (1.0);
        bool finite = true;
        for (std::size_t i = 0; i < rig.left.size(); ++i)
            finite = finite && std::isfinite (rig.left[i]) && std::isfinite (rig.right[i]);
        CHECK (finite);
        const auto half = rig.left.size() / 2;
        top[k] = std::max (peak (rig.left, half, rig.left.size()), peak (rig.right, half, rig.right.size()));
    }
    std::printf ("  16 loud saws at +6 dB, last 0.5 s: peak %+.2f dBFS with the multiband, %+.2f dBFS off\n",
                 20.0 * std::log10 (top[0]), 20.0 * std::log10 (top[1]));
    CHECK (top[0] < 0.5 * top[1]);
}

TEST_CASE (fixed_latency_is_18_samples_plus_the_lookahead_at_every_rate_and_factor)
{
    int wrong = 0;
    for (double rate : hostRates)
        for (int factor : { 2, 4 })
        {
            const int lookahead = synth::MultibandLimiter::lookaheadSamples (rate);
            const auto engine = makeEngine (rate, factor, 18);
            CHECK (engine->latencySamples() == 18 + lookahead);

            // As in P08: a source impulse for output time 10 leaves the oscillator one
            // processing sample late, then passes the downsampler and the output stage.
            Decimator d;
            d.prepare (factor, DecimatorType::linearPhaseFir);
            OutputStage stage;
            stage.prepare (rate, 18 - d.latencySamples(), 0.005);
            const int length = 200 + lookahead;
            std::vector<float> in (static_cast<std::size_t> (length * factor), 0.0f), out;
            in[static_cast<std::size_t> (10 * factor + Decimator::sourceDelay)] = 0.5f;
            for (int m = 0; m < length; ++m)
            {
                float l = d.process (in.data() + m * factor), r = l;
                stage.process (l, r);
                out.push_back (l);
            }
            const auto top = std::max_element (out.begin(), out.end()) - out.begin();
            wrong += top == 28 + lookahead ? 0 : 1;
            std::printf ("  %6.0f Hz %dx: downsampler %d + padding %d, peak %ld samples after the source\n",
                         rate, factor, d.latencySamples(), stage.paddingSamples(), static_cast<long> (top - 10));
        }
    CHECK (wrong == 0);
}

TEST_CASE (padding_only_delays_the_audio)
{
    PatchMaker make (8);
    int different = 0;
    for (int trial = 0; trial < 6; ++trial)
    {
        const Patch p = make.make (false);
        const auto plain = makeEngine (48000.0, 2, 0), padded = makeEngine (48000.0, 2, 18);
        const int shift = padded->latencySamples() - plain->latencySamples();
        CHECK (shift == 2);
        plain->setPatch (p);
        padded->setPatch (p);
        constexpr int n = 9600;
        std::vector<float> a (n), b (n), ar (n), br (n);
        for (int note : { 40, 52, 64 })
        {
            plain->noteOn (note, 110);
            padded->noteOn (note, 110);
        }
        plain->render (a.data(), ar.data(), n);
        padded->render (b.data(), br.data(), n);
        for (int i = 0; i < n; ++i)
        {
            const float wantLeft = i < shift ? 0.0f : a[static_cast<std::size_t> (i - shift)];
            const float wantRight = i < shift ? 0.0f : ar[static_cast<std::size_t> (i - shift)];
            if (b[static_cast<std::size_t> (i)] != wantLeft || br[static_cast<std::size_t> (i)] != wantRight)
            {
                ++different;
                break;
            }
        }
    }
    CHECK (different == 0);
}

TEST_CASE (bypass_fades_clears_everything_and_stays_silent_until_a_new_note)
{
    for (double rate : hostRates)
        for (int factor : { 2, 4 })
        {
            auto p = cleanPatch (Waveform::saw);
            p.layer[0].osc[0].level = 0.1f;
            for (auto& e : p.layer[0].env)
                e.release = 5.0f;
            Rig rig (p, rate, factor);
            rig.pedal (true);
            rig.cc (1, 127);
            for (int note = 48; note < 56; ++note)
                rig.on (note);
            rig.seconds (0.3);
            const double steady = maxStep (rig.left, rig.left.size() - 4000, rig.left.size());

            rig.engine->setBypassed (true);
            const auto from = rig.seconds (0.05);
            const auto fade = static_cast<std::size_t> (std::lround (SynthEngine::fadeSeconds * rate));
            CHECK (allZero (rig.left, from + fade));
            CHECK (allZero (rig.right, from + fade));
            CHECK (maxStep (rig.left, from, from + fade + 2) <= 1.5 * steady);
            CHECK (rig.engine->isBypassSilent());
            CHECK (rig.engine->activeVoiceCount() + rig.engine->fadingVoiceCount() == 0);

            rig.on (72);                                   // ignored while bypassed
            rig.engine->noteOn (74, 100);
            rig.pedal (true);
            CHECK (rig.engine->activeVoiceCount() == 0);
            rig.engine->setBypassed (false);
            const auto back = rig.seconds (0.05);
            CHECK (allZero (rig.left, back));
            CHECK (allZero (rig.right, back));
            rig.on (60);
            rig.seconds (0.05);
            CHECK (peak (rig.left, back, rig.left.size()) > 0.01);
            rig.off (60);                                   // the old pedal state is forgotten
            CHECK (rig.engine->activeVoiceCount() == 1);    // still releasing, not pedal-held
            for (int i = 0; i < SynthEngine::totalVoices; ++i)
                if (rig.engine->voice (i).state == Voice::State::active)
                    CHECK (rig.engine->voice (i).releasing && ! rig.engine->voice (i).pedalHeld);
        }
}

TEST_CASE (a_bypass_fade_that_has_started_always_finishes)
{
    auto p = cleanPatch (Waveform::saw);
    Rig rig (p);
    rig.on (57);
    rig.seconds (0.2);
    rig.engine->setBypassed (true);
    const auto from = rig.render (20);                      // 20 of 144 fade samples
    rig.engine->setBypassed (false);
    rig.on (64);                                            // still fading: ignored
    CHECK (rig.engine->activeVoiceCount() == 1);
    rig.render (1000);
    CHECK (allZero (rig.left, from + 144));
    CHECK (rig.engine->activeVoiceCount() == 0);
    CHECK (! rig.engine->isBypassSilent());
    rig.on (64);
    CHECK (rig.engine->activeVoiceCount() == 1);
}

int main() { return testing_::runAll(); }
