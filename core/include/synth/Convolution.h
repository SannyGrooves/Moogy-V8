#pragma once
// The IR reverb's convolution (1.3, D069): the reverb input (mono) convolved with a
// stereo impulse response, with no added latency.
//
// The impulse is cut into three parts, so that every output sample is on time:
//   taps 0 to 63:       a direct FIR, sample by sample;
//   taps 64 to 2047:    31 partitions of 64, FFT size 128, worked at each 64-sample boundary;
//   taps 2048 onwards:  partitions of 1024, FFT size 2048. Their result is needed only one
//                       block later, so the work is spread over that block in 16 slices
//                       (no large spike every 1024 samples).
// Uniformly partitioned overlap-save in each part (a frequency-domain delay line of the
// input spectra, multiplied by each partition's spectrum and summed).
//
// Real-time rules: Convolver::prepare() reserves all memory; process() never allocates,
// locks or frees. A new impulse is built on another thread (ImpulseResponse::build) and
// handed over through an atomic slot; the one it replaces goes back through another atomic
// slot for that thread to delete. The audio thread never deletes anything.
#include "synth/Math.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace synth
{
// The longest impulse used, in seconds. Longer ones are shortened with a 50 ms fade.
constexpr double maxImpulseSeconds = 6.0;

// A radix-2 complex FFT on separate real and imaginary arrays. prepare() allocates.
class Fft
{
public:
    void prepare (int newSize)
    {
        size = newSize;
        int bits = 0;
        while ((1 << bits) < size) ++bits;
        reversed.assign (static_cast<std::size_t> (size), 0);
        for (int i = 0; i < size; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                r |= ((i >> b) & 1) << (bits - 1 - b);
            reversed[static_cast<std::size_t> (i)] = r;
        }
        cosTable.assign (static_cast<std::size_t> (size / 2), 0.0f);
        sinTable.assign (static_cast<std::size_t> (size / 2), 0.0f);
        for (int i = 0; i < size / 2; ++i)
        {
            const double a = 2.0 * pi * i / size;
            cosTable[static_cast<std::size_t> (i)] = static_cast<float> (std::cos (a));
            sinTable[static_cast<std::size_t> (i)] = static_cast<float> (std::sin (a));
        }
    }
    int length() const noexcept { return size; }

    // In place. forward: e^(-i), no scaling. inverse: e^(+i), scaled by 1/size.
    void forward (float* re, float* im) const noexcept { run (re, im, -1.0f); }
    void inverse (float* re, float* im) const noexcept
    {
        run (re, im, 1.0f);
        const float scale = 1.0f / static_cast<float> (size);
        for (int i = 0; i < size; ++i)
        {
            re[i] *= scale;
            im[i] *= scale;
        }
    }

private:
    void run (float* re, float* im, float sign) const noexcept
    {
        for (int i = 0; i < size; ++i)
        {
            const int j = reversed[static_cast<std::size_t> (i)];
            if (j > i)
            {
                std::swap (re[i], re[j]);
                std::swap (im[i], im[j]);
            }
        }
        for (int half = 1; half < size; half <<= 1)
        {
            const int stride = size / (2 * half);
            for (int start = 0; start < size; start += 2 * half)
                for (int k = 0; k < half; ++k)
                {
                    const float c = cosTable[static_cast<std::size_t> (k * stride)];
                    const float s = sign * sinTable[static_cast<std::size_t> (k * stride)];
                    const int a = start + k, b = a + half;
                    const float tr = re[b] * c - im[b] * s;
                    const float ti = re[b] * s + im[b] * c;
                    re[b] = re[a] - tr;
                    im[b] = im[a] - ti;
                    re[a] += tr;
                    im[a] += ti;
                }
        }
    }

    int size = 0;
    std::vector<int> reversed;
    std::vector<float> cosTable, sinTable;
};

// The partition sizes of the three parts.
struct ConvolutionLayout
{
    static constexpr int headTaps = 64;
    static constexpr int smallBlock = 64, smallFirst = 64, smallPartitions = 31;   // taps 64..2047
    static constexpr int largeBlock = 1024, largeFirst = 2048;                    // taps 2048..
    static constexpr int slices = 16;                                             // per large block

    static int largePartitionsFor (std::size_t taps) noexcept
    {
        return taps <= static_cast<std::size_t> (largeFirst) ? 0
               : static_cast<int> ((taps - largeFirst + largeBlock - 1) / largeBlock);
    }
    static std::size_t maxTaps (double rate) noexcept
    {
        return static_cast<std::size_t> (std::ceil (maxImpulseSeconds * rate));
    }
};

// One impulse, ready for the convolver at one sample rate: the head taps and the spectra of
// every partition, for the left and right outputs. Built off the audio thread.
struct ImpulseResponse
{
    std::string name;
    double rate = 0.0;
    std::size_t taps = 0;
    int largePartitions = 0;
    std::array<std::array<float, ConvolutionLayout::headTaps>, 2> head {};
    // [side][partition * bins + bin], bins = block + 1
    std::array<std::vector<float>, 2> smallRe, smallIm, largeRe, largeIm;

    // left and right at `rate` (right may be empty: mono). The caller has already
    // resampled and scaled them. Allocates: not for the audio thread.
    static std::unique_ptr<ImpulseResponse> build (std::string name, std::vector<float> left, std::vector<float> right,
                                                   double rate)
    {
        using L = ConvolutionLayout;
        auto ir = std::make_unique<ImpulseResponse>();
        ir->name = std::move (name);
        ir->rate = rate;
        if (right.empty())
            right = left;
        const std::size_t limit = L::maxTaps (rate);
        std::size_t taps = std::max (left.size(), right.size());
        if (taps > limit)
        {
            // Shortened: the last 50 ms fade out, so the end is not a cut.
            const std::size_t fade = std::min (limit, static_cast<std::size_t> (0.05 * rate));
            for (auto* channel : { &left, &right })
            {
                channel->resize (limit, 0.0f);
                for (std::size_t i = 0; i < fade; ++i)
                    (*channel)[limit - 1 - i] *= static_cast<float> (static_cast<double> (i) / static_cast<double> (fade));
            }
            taps = limit;
        }
        left.resize (taps, 0.0f);
        right.resize (taps, 0.0f);
        ir->taps = taps;
        ir->largePartitions = L::largePartitionsFor (taps);

        Fft smallFft, largeFft;
        smallFft.prepare (2 * L::smallBlock);
        largeFft.prepare (2 * L::largeBlock);
        const std::vector<float>* source[2] = { &left, &right };
        for (int side = 0; side < 2; ++side)
        {
            const auto s = static_cast<std::size_t> (side);
            const auto& h = *source[side];
            const auto tap = [&h] (std::size_t i) { return i < h.size() ? h[i] : 0.0f; };
            for (std::size_t i = 0; i < static_cast<std::size_t> (L::headTaps); ++i)
                ir->head[s][i] = tap (i);
            const auto spectra = [&tap] (const Fft& fft, int block, std::size_t first, int count,
                                         std::vector<float>& outRe, std::vector<float>& outIm)
            {
                const auto bins = static_cast<std::size_t> (block + 1);
                outRe.assign (bins * static_cast<std::size_t> (count), 0.0f);
                outIm.assign (bins * static_cast<std::size_t> (count), 0.0f);
                std::vector<float> re (static_cast<std::size_t> (2 * block)), im (static_cast<std::size_t> (2 * block));
                for (int p = 0; p < count; ++p)
                {
                    std::fill (re.begin(), re.end(), 0.0f);
                    std::fill (im.begin(), im.end(), 0.0f);
                    for (int i = 0; i < block; ++i)
                        re[static_cast<std::size_t> (i)] = tap (first + static_cast<std::size_t> (p * block + i));
                    fft.forward (re.data(), im.data());
                    std::copy (re.begin(), re.begin() + static_cast<std::ptrdiff_t> (bins), outRe.begin() + static_cast<std::ptrdiff_t> (bins * static_cast<std::size_t> (p)));
                    std::copy (im.begin(), im.begin() + static_cast<std::ptrdiff_t> (bins), outIm.begin() + static_cast<std::ptrdiff_t> (bins * static_cast<std::size_t> (p)));
                }
            };
            spectra (smallFft, L::smallBlock, L::smallFirst, L::smallPartitions, ir->smallRe[s], ir->smallIm[s]);
            spectra (largeFft, L::largeBlock, L::largeFirst, ir->largePartitions, ir->largeRe[s], ir->largeIm[s]);
        }
        return ir;
    }
};

// One uniformly partitioned part (small or large).
class ConvolutionPart
{
public:
    // lag 1: the result is worked out at each block boundary, for the block that starts
    // then. lag 2: one block ahead, spread over `slices` steps.
    void prepare (int newBlock, int maxPartitions, int newLag, int newSlices)
    {
        block = newBlock;
        bins = block + 1;
        lag = newLag;
        slices = newSlices;
        capacity = std::max (1, maxPartitions);
        fft.prepare (2 * block);
        const auto n = static_cast<std::size_t> (2 * block);
        input.assign (n, 0.0f);
        workRe.assign (n, 0.0f);
        workIm.assign (n, 0.0f);
        fdlRe.assign (static_cast<std::size_t> (capacity * bins), 0.0f);
        fdlIm.assign (static_cast<std::size_t> (capacity * bins), 0.0f);
        for (auto* a : { &accLRe, &accLIm, &accRRe, &accRIm })
            a->assign (static_cast<std::size_t> (bins), 0.0f);
        for (auto& o : ready) o.assign (static_cast<std::size_t> (block), 0.0f);
        for (auto& o : working) o.assign (static_cast<std::size_t> (block), 0.0f);
        clear();
    }

    void clear() noexcept
    {
        // Only the slots written since the last clear (the head moves down from the top).
        const int used = std::min (pushed, capacity);
        if (used > 0)
        {
            const auto from = static_cast<std::size_t> ((capacity - used) * bins);
            const auto count = static_cast<std::size_t> (used * bins);
            std::memset (fdlRe.data() + from, 0, count * sizeof (float));
            std::memset (fdlIm.data() + from, 0, count * sizeof (float));
        }
        std::fill (input.begin(), input.end(), 0.0f);
        for (auto& o : ready) std::fill (o.begin(), o.end(), 0.0f);
        for (auto& o : working) std::fill (o.begin(), o.end(), 0.0f);
        pushed = 0;
        head = 0;
        at = 0;
        slice = 0;
    }

    // One input sample; returns this part's output for the left and right side.
    void process (float x, const float* hRe0, const float* hIm0, const float* hRe1, const float* hIm1,
                  int partitions, float& outLeft, float& outRight) noexcept
    {
        if (at == 0)
            boundary (hRe0, hIm0, hRe1, hIm1, partitions);
        else if (lag == 2)
            step (hRe0, hIm0, hRe1, hIm1, partitions);
        const auto i = static_cast<std::size_t> (at);
        outLeft = ready[0][i];
        outRight = ready[1][i];
        input[static_cast<std::size_t> (block) + i] = x;
        if (++at == block)
            at = 0;
    }

private:
    void boundary (const float* hRe0, const float* hIm0, const float* hRe1, const float* hIm1, int partitions) noexcept
    {
        // The block that just ended goes into the delay line: [previous, latest], transformed.
        if (pushed > 0 || anyInput())
        {
            std::copy (input.begin(), input.end(), workRe.begin());
            std::fill (workIm.begin(), workIm.end(), 0.0f);
            fft.forward (workRe.data(), workIm.data());
            head = head == 0 ? capacity - 1 : head - 1;
            const auto at0 = static_cast<std::size_t> (head * bins);
            std::copy (workRe.begin(), workRe.begin() + bins, fdlRe.begin() + static_cast<std::ptrdiff_t> (at0));
            std::copy (workIm.begin(), workIm.begin() + bins, fdlIm.begin() + static_cast<std::ptrdiff_t> (at0));
            ++pushed;
        }
        std::copy (input.begin() + block, input.end(), input.begin());   // latest becomes previous
        if (lag == 1)
        {
            clearAccumulators();
            accumulate (hRe0, hIm0, hRe1, hIm1, 0, partitions);
            transformBack (ready);
        }
        else
        {
            std::swap (ready, working);               // what was worked out during the last block
            clearAccumulators();
            slice = 0;
            step (hRe0, hIm0, hRe1, hIm1, partitions);
        }
    }

    // lag 2: one slice of the partitions every block/slices samples; the last one also
    // transforms back, ready for the next block.
    void step (const float* hRe0, const float* hIm0, const float* hRe1, const float* hIm1, int partitions) noexcept
    {
        if (slice >= slices || at % (block / slices) != 0)
            return;
        const int from = partitions * slice / slices, to = partitions * (slice + 1) / slices;
        accumulate (hRe0, hIm0, hRe1, hIm1, from, to);
        if (++slice == slices)
            transformBack (working);
    }

    bool anyInput() const noexcept
    {
        for (float v : input)
            if (v != 0.0f) return true;
        return false;
    }

    void clearAccumulators() noexcept
    {
        for (auto* a : { &accLRe, &accLIm, &accRRe, &accRIm })
            std::fill (a->begin(), a->end(), 0.0f);
    }

    void accumulate (const float* hRe0, const float* hIm0, const float* hRe1, const float* hIm1, int from, int to) noexcept
    {
        const int available = std::min (std::min (to, pushed), capacity);
        float* aLr = accLRe.data();
        float* aLi = accLIm.data();
        float* aRr = accRRe.data();
        float* aRi = accRIm.data();
        for (int p = from; p < available; ++p)
        {
            const int slot = (head + p) % capacity;
            const float* xr = fdlRe.data() + slot * bins;
            const float* xi = fdlIm.data() + slot * bins;
            const float* lr = hRe0 + p * bins;
            const float* li = hIm0 + p * bins;
            const float* rr = hRe1 + p * bins;
            const float* ri = hIm1 + p * bins;
            for (int k = 0; k < bins; ++k)
            {
                aLr[k] += xr[k] * lr[k] - xi[k] * li[k];
                aLi[k] += xr[k] * li[k] + xi[k] * lr[k];
                aRr[k] += xr[k] * rr[k] - xi[k] * ri[k];
                aRi[k] += xr[k] * ri[k] + xi[k] * rr[k];
            }
        }
    }

    // Both sides in one inverse FFT: left in the real part, right in the imaginary part.
    void transformBack (std::array<std::vector<float>, 2>& out) noexcept
    {
        const int n = 2 * block;
        for (int k = 0; k <= block; ++k)
        {
            const auto i = static_cast<std::size_t> (k);
            workRe[i] = accLRe[i] - accRIm[i];
            workIm[i] = accLIm[i] + accRRe[i];
        }
        for (int k = block + 1; k < n; ++k)
        {
            const auto m = static_cast<std::size_t> (n - k), i = static_cast<std::size_t> (k);
            workRe[i] = accLRe[m] + accRIm[m];
            workIm[i] = accRRe[m] - accLIm[m];
        }
        fft.inverse (workRe.data(), workIm.data());
        for (int i = 0; i < block; ++i)
        {
            out[0][static_cast<std::size_t> (i)] = workRe[static_cast<std::size_t> (block + i)];
            out[1][static_cast<std::size_t> (i)] = workIm[static_cast<std::size_t> (block + i)];
        }
    }

    Fft fft;
    int block = 64, bins = 65, lag = 1, slices = 1, capacity = 1, pushed = 0, head = 0, at = 0, slice = 0;
    std::vector<float> input, workRe, workIm, fdlRe, fdlIm, accLRe, accLIm, accRRe, accRIm;
    std::array<std::vector<float>, 2> ready, working;
};

// Convolves a mono input with the current impulse; stereo out. See the top of this file.
class Convolver
{
public:
    Convolver() = default;
    Convolver (const Convolver&) = delete;
    Convolver& operator= (const Convolver&) = delete;
    ~Convolver()
    {
        delete current;
        delete incoming.exchange (nullptr);
        delete retired.exchange (nullptr);
    }

    // Reserves memory: not for the audio thread. An impulse made for another rate is dropped.
    void prepare (double newRate)
    {
        using L = ConvolutionLayout;
        rate = newRate;
        small.prepare (L::smallBlock, L::smallPartitions, 1, 1);
        large.prepare (L::largeBlock, L::largePartitionsFor (L::maxTaps (rate)), 2, L::slices);
        if (current != nullptr && current->rate != rate)
        {
            delete current;
            current = nullptr;
        }
        clear();
    }

    void clear() noexcept
    {
        history.fill (0.0f);
        at = 0;
        small.clear();
        large.clear();
    }

    // From the loading thread: hands over a new impulse (ownership passes). One that was
    // offered before and not yet taken is deleted here.
    void offer (std::unique_ptr<ImpulseResponse> ir) noexcept
    {
        delete incoming.exchange (ir.release());
    }
    // From the loading thread: the impulse the audio thread let go of, to delete there.
    std::unique_ptr<ImpulseResponse> takeRetired() noexcept
    {
        return std::unique_ptr<ImpulseResponse> (retired.exchange (nullptr));
    }
    // Audio thread: a new impulse is waiting and can be taken now.
    bool hasIncoming() const noexcept
    {
        return incoming.load (std::memory_order_acquire) != nullptr && retired.load (std::memory_order_acquire) == nullptr;
    }
    // Audio thread: takes the waiting impulse (call while the output is faded out, then
    // clear()). The old one goes to the retired slot.
    void adopt() noexcept
    {
        if (! hasIncoming())
            return;
        ImpulseResponse* fresh = incoming.exchange (nullptr);
        if (fresh == nullptr)
            return;
        if (fresh->rate != rate)
        {
            retired.store (fresh, std::memory_order_release);    // made for another rate: unused
            return;
        }
        retired.store (current, std::memory_order_release);
        current = fresh;
    }
    const ImpulseResponse* impulse() const noexcept { return current; }
    std::size_t lengthInUse() const noexcept { return current != nullptr ? current->taps : 0; }

    void process (float x, float& left, float& right) noexcept
    {
        using L = ConvolutionLayout;
        if (current == nullptr)
        {
            left = right = 0.0f;
            return;
        }
        at = (at + 1) & (L::headTaps - 1);
        history[static_cast<std::size_t> (at)] = x;
        history[static_cast<std::size_t> (at + L::headTaps)] = x;
        // Direct part: newest sample first.
        const float* h = history.data() + at + L::headTaps;
        const float* h0 = current->head[0].data();
        const float* h1 = current->head[1].data();
        float sumL = 0.0f, sumR = 0.0f;
        for (int k = 0; k < L::headTaps; ++k)
        {
            sumL += h0[k] * h[-k];
            sumR += h1[k] * h[-k];
        }
        float sl = 0.0f, sr = 0.0f, ll = 0.0f, lr = 0.0f;
        small.process (x, current->smallRe[0].data(), current->smallIm[0].data(), current->smallRe[1].data(),
                       current->smallIm[1].data(), L::smallPartitions, sl, sr);
        large.process (x, current->largeRe[0].data(), current->largeIm[0].data(), current->largeRe[1].data(),
                       current->largeIm[1].data(), current->largePartitions, ll, lr);
        left = sumL + sl + ll;
        right = sumR + sr + lr;
    }

private:
    double rate = 48000.0;
    ImpulseResponse* current = nullptr;
    std::atomic<ImpulseResponse*> incoming { nullptr }, retired { nullptr };
    // Twice the head, so the newest 64 samples are always in one straight run.
    std::array<float, 2 * ConvolutionLayout::headTaps + 1> history {};
    int at = 0;
    ConvolutionPart small, large;
};
} // namespace synth
