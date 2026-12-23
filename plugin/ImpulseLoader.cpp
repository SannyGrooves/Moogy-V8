#include "ImpulseLoader.h"

#include "PresetFiles.h"

ImpulseLoader::ImpulseLoader (Hooks h)
    : juce::Thread ("Moogy IR loader"), hooks (std::move (h))
{
    const auto remembered = settingsFile().loadFileAsString().trim();
    chosen = remembered.isNotEmpty() && juce::File::isAbsolutePath (remembered)
                 ? juce::File (remembered)
                 : juce::File (juce::String::fromUTF8 (synth::impulses::defaultFolder()));
    startThread (juce::Thread::Priority::low);
}

ImpulseLoader::~ImpulseLoader()
{
    // A load checks `stopping` every 4096 samples of resampling, so it ends within
    // milliseconds and the thread is never killed (crashreport B4).
    stopping.store (true, std::memory_order_relaxed);
    signalThreadShouldExit();
    notify();
    stopThread (10000);
    if (hooks.takeRetired)
        hooks.takeRetired();                          // deleted here, not on the audio thread
}

juce::File ImpulseLoader::settingsFile()
{
    return presets::defaultFolder().getParentDirectory().getChildFile ("ir-folder.txt");
}

juce::File ImpulseLoader::folder() const
{
    const juce::ScopedLock hold (lock);
    return chosen;
}

void ImpulseLoader::setFolder (const juce::File& f)
{
    {
        const juce::ScopedLock hold (lock);
        chosen = f;
        scanned = false;
        files.clear();
        listNames.clear();
    }
    const auto file = settingsFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (f.getFullPathName());
    notify();
}

juce::StringArray ImpulseLoader::names() const
{
    const juce::ScopedLock hold (lock);
    return listNames;
}

juce::String ImpulseLoader::nameAt (int index) const
{
    const juce::ScopedLock hold (lock);
    return juce::isPositiveAndBelow (index, listNames.size()) ? listNames[index] : juce::String();
}

juce::String ImpulseLoader::status() const
{
    const juce::ScopedLock hold (lock);
    return state;
}

bool ImpulseLoader::waitUntilSettled (int milliseconds)
{
    const int from = rounds.load();
    notify();
    const auto until = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (milliseconds);
    while (rounds.load() < from + 2)                  // one whole round after this call
    {
        if (juce::Time::getMillisecondCounter() > until)
            return false;
        juce::Thread::sleep (5);
    }
    return true;
}

void ImpulseLoader::scanLocked()
{
    files = synth::impulses::pick (synth::impulses::scan (chosen.getFullPathName().toStdString()), synth::numImpulses);
    listNames.clear();
    for (const auto& f : files)
        listNames.add (juce::String::fromUTF8 (synth::impulses::nameOf (f).c_str()));
    scanned = true;
}

void ImpulseLoader::run()
{
    while (! threadShouldExit())
    {
        if (hooks.takeRetired)
            hooks.takeRetired();                      // the unique_ptr deletes it here

        const bool wanted = hooks.wanted && hooks.wanted();
        const double rate = hooks.rate ? hooks.rate() : 0.0;
        std::string path, key;
        juce::String name;
        {
            const juce::ScopedLock hold (lock);
            if (wanted && ! scanned)
                scanLocked();
            if (! wanted)
                state = "IR engine not in use";
            else if (files.empty())
                state = "No .wav impulses in " + chosen.getFullPathName() + ". Choose a folder with IR folder...";
            else if (rate <= 0.0)
                state = "Waiting for the host to start audio";
            else
            {
                const int index = juce::jlimit (0, static_cast<int> (files.size()) - 1, hooks.index ? hooks.index() : 0);
                path = chosen.getChildFile (juce::String::fromUTF8 (files[static_cast<std::size_t> (index)].c_str()))
                           .getFullPathName().toStdString();
                key = path + "@" + std::to_string (rate);
                name = listNames[index];
            }
        }
        if (! key.empty() && key != loadedKey)
        {
            {
                const juce::ScopedLock hold (lock);
                state = "Loading " + name + "...";
            }
            std::string error;
            const auto started = juce::Time::getMillisecondCounterHiRes();
            auto ir = synth::impulses::load (path, rate, error, &stopping);
            if (threadShouldExit())
                break;
            const auto took = juce::Time::getMillisecondCounterHiRes() - started;
            const juce::ScopedLock hold (lock);
            if (ir != nullptr)
            {
                const double seconds = static_cast<double> (ir->taps) / rate;
                if (hooks.offer)
                    hooks.offer (std::move (ir));
                state = name + " (" + juce::String (seconds, 2) + " s, loaded in " + juce::String (juce::roundToInt (took)) + " ms)";
            }
            else
                state = name + ": " + juce::String (error);
            loadedKey = key;
        }
        ++rounds;
        // In use: look again soon (the folder or the host rate may change). Not in use: the
        // processor wakes this thread when the reverb settings change, so sleep longer.
        wait (wanted ? 150 : 1000);
    }
}
