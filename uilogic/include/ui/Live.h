#pragma once
// How the live picture (synth/Telemetry.h) is shown on the screen's controls, and which
// controls a route source can be dropped on. No JUCE.
#include "synth/Parameters.h"

#include <string>

namespace ui
{
// The route destination this control sets, or none. Amp level and pan have no knob of
// their own: the screen shows them as two tiles.
synth::ModDest destinationOf (int parameter) noexcept;
// Where on this control's travel (0 to 1) the engine's value for its destination is.
float livePosition (int parameter, float engineValue) noexcept;
// A mark is drawn only when it is at least this far from the knob's own position.
constexpr float markThreshold = 0.005f;
std::string ampText (float gain);               // "100%"
std::string panText (float pan);                // "centre", "30% left"
} // namespace ui
