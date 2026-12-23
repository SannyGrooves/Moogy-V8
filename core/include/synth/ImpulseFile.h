#pragma once
// The IR reverb's impulses (1.3, D069): reading them from a folder the user picks, choosing
// the list of 120, and preparing one for the convolver. Nothing here is for the audio
// thread: it reads files and allocates. The plug-in runs it on its own loading thread.
//
// No impulse ships inside the plug-in. The owner's folder holds a commercial library, so the
// plug-in only reads what the user points it at (option A, chosen on 9 December 2026).
#include "synth/Convolution.h"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace synth::impulses
{
struct Audio
{
    std::vector<float> left, right;           // right is empty for a mono file
    double rate = 0.0;
    int channels = 0;
};

// Reads a WAV file: PCM 16, 24 or 32 bit, or 32/64-bit float, any number of channels.
// Channels 1 and 2 are used (left, right); a mono file has only `left`. With more than two
// channels (true stereo or surround impulses) the first two are taken as left and right.
// `path` is UTF-8. Returns false with `error` set if it cannot be used.
bool readWav (const std::string& path, Audio& out, std::string& error);

// Band-limited resampling (windowed sinc). Same rate: a copy. If `abort` becomes true it
// stops early and returns an empty vector (a slow resample must not hold up closing).
std::vector<float> resample (const std::vector<float>& in, double fromRate, double toRate,
                             const std::atomic<bool>* abort = nullptr);

// The level every impulse is scaled to: the square root of the sum of its squared taps,
// on the louder side. A guess, so that the IR engine is about as loud as the others.
constexpr double impulseEnergy = 0.5;

// Reads, resamples to `rate`, scales and prepares one impulse, named by its file name.
// Returns nullptr with `error` "stopped" if `abort` becomes true while it works.
std::unique_ptr<ImpulseResponse> load (const std::string& path, double rate, std::string& error,
                                       const std::atomic<bool>* abort = nullptr);

// Every .wav file in `folder` and its subfolders, as UTF-8 paths relative to `folder` with
// forward slashes, sorted. Empty if the folder cannot be read.
std::vector<std::string> scan (const std::string& folder);

// The IR list: `count` files picked at random from `files` with a fixed seed, so the same
// folder always gives the same list in the same order (a saved IR number keeps its sound).
// Fewer if the folder holds fewer.
std::vector<std::string> pick (const std::vector<std::string>& files, int count);

// The name shown for a file: its file name without folder or extension.
std::string nameOf (const std::string& relativePath);

// The folder the owner keeps impulses in: offered first when no folder was chosen.
const char* defaultFolder() noexcept;
} // namespace synth::impulses
