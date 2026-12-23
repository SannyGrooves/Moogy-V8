#pragma once
// Which names a preset may have (docs/PHASE_3_PLAN.md section 2). No JUCE.
// The same rules apply on every system, so a preset saved on one can be copied to another.
#include <string>

namespace ui
{
constexpr int maxPresetNameLength = 64;            // characters, not bytes
constexpr int maxPresetsListed = 2000;

// Removes spaces and tabs from both ends.
std::string trimmedName (const std::string& utf8);

// Empty when the trimmed name is allowed; otherwise the reason, for the screen.
std::string presetNameProblem (const std::string& utf8);
} // namespace ui
