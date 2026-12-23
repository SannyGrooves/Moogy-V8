#pragma once
// The factory sounds (F20) and the six starters (F21): written recipes, each Init plus
// the settings and routes listed in Factory.cpp. No audio files. Not for the audio thread.
//
// NOBODY HAS LISTENED TO THEM. The `factory` test only checks level and shape.
// HOW TO CHANGE: edit Factory.cpp, run the `factory` test, update docs/FACTORY_SOUNDS.md.
// An `id` is permanent. These recipes are not stored in projects: a project stores the
// settings, so changing a recipe does not change a saved song.
#include "synth/Session.h"

#include <string>
#include <vector>

namespace synth::factory
{
enum class Kind { pluck, pad, lead, bass, brass, keys };
constexpr int numKinds = 6;
constexpr const char* kindNames[numKinds] = { "pluck", "pad", "lead", "bass", "brass", "keys" };

struct Setting
{
    const char* id;               // a parameter ID
    float value;                  // plain, as displayed; for a list, the choice's number
};

struct Cable
{
    int layer;                    // 0..2
    ModSource source;
    ModDest dest;
    float depthPercent;           // -100..100
    ModSource via = ModSource::none;
};

struct Recipe
{
    const char* id;
    const char* name;
    Kind kind;
    const char* tags;             // separated by commas; the kind is one of them
    const char* note;             // what it is made of
    std::vector<Setting> settings;
    std::vector<Cable> cables;
};

const std::vector<Recipe>& sounds();       // two of each kind
const std::vector<Recipe>& starters();     // one of each kind, in Kind order

struct Sound
{
    ParameterValues values;
    RouteTable routes {};
};

// Init plus the recipe. `problems` counts unknown IDs, values outside their range and
// routes that do not fit; the test requires 0.
Sound build (const Recipe&, int* problems = nullptr);

// The factory sound with this id, or nullptr.
const Recipe* find (const std::string& id);
} // namespace synth::factory
