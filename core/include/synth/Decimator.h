#pragma once
// Downsampler for the oversampled voice path (D114, D024).
// The synth generates audio at the processing rate, so only downsampling is needed.
// Two designs are provided for comparison: linear-phase FIR and polyphase allpass IIR.
#include <array>
#include <cstddef>

namespace synth
{
enum class DecimatorType { linearPhaseFir, polyphaseIir };

// HOW TO CHANGE the filters: edit these values, then run tools/oversampler_report.
// They are measured by tests, not judged by ear.
namespace decimator_design
{
    constexpr int    firTapsFinal   = 63;    // 2x to 1x. Must be 4k + 3
    constexpr int    firTapsFirst   = 23;    // 4x to 2x. Must be 4k + 3
    constexpr double firKaiserBeta  = 8.4;
    constexpr int    iirCoefsFinal  = 6;
    constexpr int    iirCoefsFirst  = 3;
    constexpr double passbandEdge   = 18000.0 / 88200.0;   // relative to the final stage's input rate
}

// One 2:1 half-band FIR stage.
class FirHalfBand
{
public:
    static constexpr int maxTaps = 63;

    void design (int taps, double kaiserBeta) noexcept;   // not for the audio thread
    void reset() noexcept;

    void push (float x) noexcept
    {
        history[static_cast<std::size_t> (write)] = x;
        history[static_cast<std::size_t> (write + numTaps)] = x;
        write = write + 1 == numTaps ? 0 : write + 1;
    }

    float output() const noexcept
    {
        // history[write .. write + numTaps - 1] is oldest to newest.
        const float* h = history.data() + write;
        const int centre = (numTaps - 1) / 2;
        double sum = 0.5 * h[centre];
        for (int i = 0, offset = 1; i < numPairs; ++i, offset += 2)
            sum += pairs[static_cast<std::size_t> (i)] * (static_cast<double> (h[centre - offset]) + h[centre + offset]);
        return static_cast<float> (sum);
    }

    int delayInInputSamples() const noexcept { return (numTaps - 1) / 2; }

private:
    std::array<double, (maxTaps + 1) / 4> pairs {};
    std::array<float, 2 * maxTaps> history {};
    int numTaps = 3, numPairs = 1, write = 0;
};

// One 2:1 half-band IIR stage: two parallel allpass chains.
class IirHalfBand
{
public:
    static constexpr int maxCoefs = 8;

    void design (int numCoefficients, double transitionWidth) noexcept; // not for the audio thread
    void reset() noexcept;
    float process (float first, float second) noexcept;

    // Group delay at 0 Hz in input samples (relative to the first sample of the pair).
    double lowFrequencyDelay() const noexcept;

private:
    std::array<double, maxCoefs> coef {}, x1 {}, y1 {};
    int count = 0;
};

// Turns `factor` processing-rate samples into one output sample.
class Decimator
{
public:
    // factor is 2 or 4. Not for the audio thread.
    void prepare (int factor, DecimatorType type) noexcept;
    void reset() noexcept;

    // in[0 .. factor-1], oldest first.
    float process (const float* in) noexcept;

    // Latency in whole output samples, including `sourceDelay` processing samples of delay
    // already present in the input. Extra padding is added so the FIR result is exact.
    int latencySamples() const noexcept { return latency; }
    int paddingSamples() const noexcept { return padding; }

    // The oscillators delay their output by this many processing samples (see Oscillator.h).
    static constexpr int sourceDelay = 1;

private:
    float pad (float x) noexcept;

    FirHalfBand firFirst, firFinal;
    IirHalfBand iirFirst, iirFinal;
    std::array<float, 8> padLine {};
    int factor_ = 2, padding = 0, padWrite = 0, latency = 0;
    DecimatorType type_ = DecimatorType::linearPhaseFir;
};
} // namespace synth
