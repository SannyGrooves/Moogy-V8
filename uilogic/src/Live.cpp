#include "ui/Live.h"

#include <cmath>
#include <cstdio>

namespace ui
{
using synth::ModDest;
using synth::params::Field;

synth::ModDest destinationOf (int parameter) noexcept
{
    if (parameter < 0 || parameter >= synth::params::count)
        return ModDest::none;
    const auto& info = synth::params::table()[static_cast<std::size_t> (parameter)];
    const auto from = [&info] (ModDest first)
    {
        return static_cast<ModDest> (static_cast<int> (first) + info.index);
    };
    switch (info.field)
    {
        case Field::oscFreq:         return from (ModDest::osc1Pitch);
        case Field::oscShape:        return from (ModDest::osc1Shape);
        case Field::oscWidth:        return from (ModDest::osc1Width);
        case Field::oscLevel:        return from (ModDest::osc1Level);
        case Field::oscPosition:     return from (ModDest::osc1Position);
        case Field::oscFm:           return from (ModDest::osc1Fm);
        case Field::noiseLevel:      return ModDest::noiseLevel;
        case Field::mixerDrive:      return ModDest::mixerDrive;
        case Field::filterCutoff:    return from (ModDest::svfCutoff);
        case Field::filterResonance: return from (ModDest::svfResonance);
        case Field::lfoRate:         return from (ModDest::lfo1Rate);
        default:                     return ModDest::none;
    }
}

float livePosition (int parameter, float engineValue) noexcept
{
    const ModDest dest = destinationOf (parameter);
    if (dest == ModDest::none || ! std::isfinite (engineValue))
        return -1.0f;
    const auto& info = synth::params::table()[static_cast<std::size_t> (parameter)];
    // Pitch is in semitones, cutoffs and LFO rates in Hz, as the controls are. The rest
    // are fractions of controls that read in percent.
    const bool asItIs = info.unit == synth::params::Unit::semitones || info.unit == synth::params::Unit::hertz;
    return synth::params::toNormalised (info, asItIs ? engineValue : engineValue * 100.0f);
}

std::string ampText (float gain)
{
    char text[32];
    std::snprintf (text, sizeof text, "%.0f%%", 100.0 * (std::isfinite (gain) ? gain : 0.0f));
    return text;
}

std::string panText (float pan)
{
    const int percent = std::isfinite (pan) ? static_cast<int> (std::lround (100.0f * pan)) : 0;
    if (percent == 0)
        return "centre";
    return std::to_string (percent < 0 ? -percent : percent) + (percent < 0 ? "% left" : "% right");
}
} // namespace ui
