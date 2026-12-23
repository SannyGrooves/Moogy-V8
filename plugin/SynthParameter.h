#pragma once
// One host parameter. It stores the exact plain value (Hz, seconds, dB ...) in one atomic,
// so a loaded session plays back bit for bit and the audio thread can read it directly.
// The list, ranges and mappings are in core/src/Parameters.cpp, not here.
#include <juce_audio_processors/juce_audio_processors.h>

#include "synth/Parameters.h"
#include "ui/ValueText.h"

#include <atomic>
#include <cstdint>

class SynthParameter final : public juce::RangedAudioParameter
{
public:
    // `details` must stay alive (it is in params::table()). `changes` counts real changes.
    SynthParameter (const synth::params::Info& details, std::atomic<std::uint32_t>& changes)
        : juce::RangedAudioParameter (juce::ParameterID (juce::String (details.id), details.versionHint),
                                      juce::String (details.name)),
          info (details),
          changeCount (changes),
          range (details.minimum, details.maximum,
                 [&details] (float, float, float position) { return synth::params::fromNormalised (details, position); },
                 [&details] (float, float, float value)    { return synth::params::toNormalised (details, value); },
                 [&details] (float, float, float value)    { return synth::params::limit (details, value); }),
          plain (details.defaultValue)
    {
        static_assert (std::atomic<float>::is_always_lock_free, "atomic must be lock-free");
    }

    const synth::params::Info& details() const noexcept   { return info; }

    // Any thread, including audio.
    float plainValue() const noexcept                     { return plain.load (std::memory_order_acquire); }

    // For loading a session: stores the exact value without telling anyone.
    // Call notifyListeners() afterwards if this returns true.
    bool setPlainQuietly (float value) noexcept
    {
        const float limited = synth::params::limit (info, value);
        if (plain.load (std::memory_order_relaxed) == limited)
            return false;
        plain.store (limited, std::memory_order_release);
        changeCount.fetch_add (1, std::memory_order_acq_rel);
        return true;
    }
    void notifyListeners()                                { sendValueChangedMessageToListeners (getValue()); }

    float getValue() const override                       { return synth::params::toNormalised (info, plainValue()); }

    // Hosts and the screen. A host that writes back the position it just read changes nothing.
    void setValue (float position) override
    {
        if (! std::isfinite (position) || position == getValue())
            return;
        const float value = synth::params::fromNormalised (info, position);
        if (value != plain.load (std::memory_order_relaxed))
        {
            plain.store (value, std::memory_order_release);
            changeCount.fetch_add (1, std::memory_order_acq_rel);
        }
    }

    float getDefaultValue() const override                { return synth::params::toNormalised (info, info.defaultValue); }

    juce::String getText (float position, int maximumLength) const override
    {
        const juce::String text (ui::formatValue (info, synth::params::fromNormalised (info, position)));
        return maximumLength > 0 ? text.substring (0, maximumLength) : text;
    }

    float getValueForText (const juce::String& text) const override
    {
        float value = 0.0f;
        if (ui::parseValue (info, text.toStdString(), plainValue(), value))
            return synth::params::toNormalised (info, value);
        return getValue();
    }

    bool isDiscrete() const override                      { return info.isStepped(); }
    bool isBoolean() const override                       { return info.isSwitch(); }
    int getNumSteps() const override
    {
        return info.isStepped() ? info.numSteps() : juce::AudioProcessorParameter::getNumSteps();
    }

    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }

private:
    const synth::params::Info& info;
    std::atomic<std::uint32_t>& changeCount;
    const juce::NormalisableRange<float> range;
    std::atomic<float> plain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthParameter)
};
