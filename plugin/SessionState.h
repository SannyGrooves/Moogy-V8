#pragma once
// The saved session (D026): readable XML inside JUCE's binary wrapper. This file only
// turns bytes into plain data and back. It never touches the sound.
// HOW TO CHANGE the format: raise formatNumber and keep reading every older number.
#include <juce_audio_processors/juce_audio_processors.h>

#include "synth/Session.h"

#include <string>

namespace session
{
// Format 2 added the Phase 4 to 21 controls, the waves and the snapshots. Format 3 added
// the X/Y pad, its two route sources and the MIDI CC mappings. Format 4 added the tube
// controls. Older formats are still read: what they do not have takes its default, which
// leaves the sound as it was.
constexpr int formatNumber = 4, engineNumber = 1;
// Nine 256-frame waves are about 12 MB as text.
constexpr int maximumBytes = 32 * 1024 * 1024;

struct Data
{
    synth::ParameterValues values = synth::defaultValues();
    synth::RouteTable routes {};
    synth::SoundData sound;             // waves and snapshots
    int voicePool = 16;
    bool offlineFourTimes = false;      // false: "Same as live"
    double screenScale = 1.0;
    // Added in Phase 3. Neither changes the sound. An older session does not have them:
    // it is then compared with Init, so any other sound shows as "Init*".
    std::string presetName;             // empty: Init
    bool presetModified = false;
    bool hasPresetFields = true;        // false after reading a session without them
    // Format 3. Which MIDI controller moves which control. Saved with the project only;
    // presets never have them. An older session has none.
    synth::controllers::Table controls {};
};

enum class Status
{
    loaded,
    rejected,           // empty, cut off, not this format or too large
    newerFormat         // keep the bytes
};

struct ReadResult
{
    Status status = Status::rejected;
    Data data;                          // only meaningful when status is loaded
    juce::String reason;                // why it was rejected
    int skippedMappings = 0;            // controller mappings that could not be used
};

void write (const Data&, juce::MemoryBlock&);
ReadResult read (const void* bytes, int size);
juce::String toXmlText (const Data&);   // the text inside the wrapper, for tests

// ---------------- Shared with preset files (PresetFiles.cpp), so both read alike

// True if the text may be given to JUCE's XML reader: no DTD, comments or CDATA, nothing
// cut off and not nested more than 16 levels.
bool isSafeToParse (const char* text, std::size_t size);

// Adds <Parameters>, <Routes> and, when used, <Waves> and <Snapshots>. With presetOnly,
// only the values a preset stores.
void addSoundElements (juce::XmlElement& root, const synth::ParameterValues&, const synth::RouteTable&,
                       const synth::SoundData&, bool presetOnly);

// Reads one <Waves> or <Snapshots> element and returns how many entries were skipped.
int readWaveElements (const juce::XmlElement& waves, synth::SoundData&);
int readSnapshotElements (const juce::XmlElement& snapshots, synth::SoundData&);

// One stored value. `repaired` is set when the text was not used exactly as written.
float readParameterValue (const synth::params::Info&, const juce::String& text, bool& repaired);

// Adds one <Route>. False if it was skipped (unknown name or slot, or not a route).
bool readRouteElement (const juce::XmlElement&, synth::RouteTable&);

enum class Version { current, newer, invalid };
// "format" must be present; "engine" only has to be no newer if it is there. Formats 1
// to `newest` are current.
Version readVersion (const juce::XmlElement& root, int newest);
} // namespace session
