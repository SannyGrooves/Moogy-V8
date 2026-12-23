#pragma once
// How parameter values are shown and how typed text is read. No JUCE; independent of locale.
#include "synth/Parameters.h"

#include <string>

namespace ui
{
// The unit that goes with the value as it is shown now, e.g. "kHz" for 2500 Hz.
std::string shownUnit (const synth::params::Info&, float value);
std::string formatValue (const synth::params::Info&, float value);

// Reads typed text. Units are optional and capitals do not matter; a dot or a comma is the
// decimal mark. A bare number uses the unit shown for `currentValue`. Out-of-range values
// are limited. Returns false, leaving `result` alone, for unreadable text.
bool parseValue (const synth::params::Info&, const std::string& text, float currentValue, float& result);
} // namespace ui
