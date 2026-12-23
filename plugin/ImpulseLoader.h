#pragma once
// The IR reverb's loading thread (1.3, D069). It reads the user's IR folder, keeps the
// list of 120 impulses (picked at random with a fixed seed, named by file name), and when
// the reverb's engine is IR, loads the chosen one: reads it, resamples it to the host rate,
// prepares the convolver's spectra and hands it to the engine. It also deletes the impulse
// the engine let go of. Nothing here runs on the audio thread.
//
// The folder is a setting of this computer, not of the project: it is kept in
// ir-folder.txt next to the default preset folder. With none chosen it is the folder the
// owner keeps impulses in (synth::impulses::defaultFolder()).
#include <juce_core/juce_core.h>

#include "synth/ImpulseFile.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class ImpulseLoader final : private juce::Thread
{
public:
    struct Hooks
    {
        std::function<bool()> wanted;                 // the IR engine is chosen
        std::function<int()> index;                   // 0..119
        std::function<double()> rate;                 // the prepared host rate, 0 if none
        std::function<void (std::unique_ptr<synth::ImpulseResponse>)> offer;
        std::function<std::unique_ptr<synth::ImpulseResponse>()> takeRetired;
    };

    explicit ImpulseLoader (Hooks);
    ~ImpulseLoader() override;

    // The folder in use and the file that remembers it.
    juce::File folder() const;
    void setFolder (const juce::File&);               // remembered; the list is read again
    static juce::File settingsFile();

    // The list, once read (empty before, or if the folder has no .wav files).
    juce::StringArray names() const;
    juce::String nameAt (int index) const;            // "" if there is none
    // What the IR engine is doing, for the screen.
    juce::String status() const;

    void wake() { notify(); }                         // something changed: look now

    // For tests: waits until the wanted impulse is loaded (or failed). False on time-out.
    bool waitUntilSettled (int milliseconds);

private:
    void run() override;
    void scanLocked();

    Hooks hooks;
    juce::CriticalSection lock;
    juce::File chosen;                                // guarded by `lock`
    bool scanned = false;                             // guarded by `lock`
    std::vector<std::string> files;                   // relative paths, guarded by `lock`
    juce::StringArray listNames;                      // guarded by `lock`
    juce::String state { "IR engine not in use" };    // guarded by `lock`
    std::string loadedKey;                            // loading thread only
    std::atomic<int> rounds { 0 };
    std::atomic<bool> stopping { false };              // set when closing: a load stops early
};
