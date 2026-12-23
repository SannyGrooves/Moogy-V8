#pragma once
// The preset randomizer (Phase 25, docs/PHASE_25_PLAN.md). It turns only the smooth tone
// controls listed there, each by at most `amount` of its whole travel. No JUCE. Not for
// the audio thread.
//
// HOW TO CHANGE what it may turn: add the field to mayChange() in Randomizer.cpp, give it
// a safe limit in safeRange() if it can silence or blow up a sound, update the table in
// docs/PHASE_25_PLAN.md, then run the `randomizer` test.
#include "synth/Session.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ui
{
constexpr double minRandomAmount = 0.001, maxRandomAmount = 0.5;       // 0.1% to 50%
constexpr double defaultRandomAmount = 0.1;

// Inside the range; the default for anything that is not a number.
double limitRandomAmount (double amount) noexcept;
// The slider: 0..1 to an amount and back. Equal steps multiply the amount equally.
double randomAmountAt (double position) noexcept;
double randomPositionOf (double amount) noexcept;
std::string formatRandomAmount (double amount);                        // "0.1%" to "50.0%"
// Reads "2.5", "2.5%" or "2,5 %". A number outside the range is limited to it.
bool parseRandomAmount (const std::string& typed, double& amount);

// The new values of the parameters a press changes, as (parameter index, plain value).
// The same inputs give the same result.
std::vector<std::pair<int, float>> randomize (const synth::ParameterValues&, const synth::RouteTable&,
                                              double amount, std::uint32_t seed);

// Whether a press may turn this parameter, with these settings.
bool randomizerMayTurn (int parameter, const synth::ParameterValues&, const synth::RouteTable&);
} // namespace ui
