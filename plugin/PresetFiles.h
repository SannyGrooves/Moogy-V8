#pragma once
// Preset files and the preset folder (docs/PHASE_3_PLAN.md section 2). Nothing here is
// ever called from the audio thread, and nothing here changes the sound.
//
// Three kinds of file count as presets:
//   .polypreset  this synth's own format. The only kind that is ever written.
//   .xml         the same text under another name. Read only.
//   .m1p         one synth of a hardware preset, converted (docs/M1P_IMPORT_PLAN.md).
//                Read only and approximate.
// HOW TO CHANGE the format: raise formatNumber and keep reading every older number. Raise
// it whenever an older build would play a newer file differently.
#include "SessionState.h"
#include "synth/M1pImport.h"

namespace presets
{
// Format 2 added the Phase 4 to 21 controls, waves and snapshots. Format 3 added the
// X/Y pad and its two route sources. Format 4 added the tube controls. Older formats still
// load and sound the same.
constexpr int formatNumber = 4;
constexpr int maximumBytes = 16 * 1024 * 1024;
constexpr const char* extension = ".polypreset";

enum class Kind { native, xml, m1p, other };
Kind kindOf (const juce::File&);                  // by the end of the name

// True only for an ordinary file (or a link to one). A pipe or device with a preset's
// name would otherwise stop the screen for ever when it is opened.
bool isOrdinaryFile (const juce::File&);

// Reads a whole file of at most `maximum` bytes, even if it grows meanwhile. Returns an
// empty string, or why it could not be read.
juce::String readWholeFile (const juce::File&, int maximum, juce::MemoryBlock&);

// The text of a preset: the values a preset stores, the routes, waves and snapshots.
juce::String toXmlText (const synth::ParameterValues&, const synth::RouteTable&, const synth::SoundData& = {});

enum class Status { loaded, rejected, newerFormat };

struct ReadResult
{
    Status status = Status::rejected;
    // When loaded. Values that a preset does not store are left at their defaults.
    synth::ParameterValues values = synth::defaultValues();
    synth::RouteTable routes {};
    synth::SoundData sound;
    int repaired = 0;                  // values replaced or limited; routes, waves, snapshots skipped
    juce::String reason;               // why it did not load
    // For a .m1p file: which synth was converted (otherwise 0), and what happened to it.
    int m1pSynth = 0;
    std::vector<synth::m1p::Entry> report;
    int importedCount = 0, guessedCount = 0, limitedCount = 0, notImportedCount = 0;
};

ReadResult read (const void* data, std::size_t size);               // preset text
ReadResult readM1pBytes (const void* data, std::size_t size, int synthNumber);
// Any of the three kinds. A name with another ending is read as preset text.
// `m1pSynth` (1 to 3) is used only for a .m1p file.
ReadResult readFile (const juce::File&, int m1pSynth = 1);

// The folder presets are saved in. It is made by the first save, not before.
juce::File defaultFolder();

struct Listing
{
    // Names as listed, all different: the file name without its ending, and the ending
    // in brackets, such as "Pad (.xml)", only where two files would otherwise look alike.
    juce::StringArray names;           // in order: ignoring capitals, plain character order
    juce::Array<juce::File> files;     // the same order
    bool truncated = false;            // more than ui::maxPresetsListed files
    juce::String problem;              // why the folder could not be read, or empty
};

// Top level only; hidden files skipped. Reads names, never contents.
Listing list (const juce::File& folder, bool limited = true);

// The entry with this listed name or, failing that, this preset name, ignoring capitals
// (an exact match wins; .polypreset before .xml before .m1p). -1 if there is none.
int find (const Listing&, const juce::String& name);

// The entry that is this very file, or -1.
int findFile (const Listing&, const juce::File&);

// Where Next (+1) or Previous (-1) starts from `current` ("" is Init), whether or not
// `current` is in the list. `currentFile` is used first when it is listed. -1 if the list
// is empty.
int neighbour (const Listing&, const juce::String& current, int direction, const juce::File& currentFile = {});

// The .polypreset file a save under this name would write: the existing one, whatever its
// capitals, or a new one. A .xml or .m1p file is never returned.
juce::File fileFor (const juce::File& folder, const juce::String& name);

// For tests only: makes one step of a save fail.
struct WriteFaults
{
    bool create = false, writePartway = false, readBack = false, replace = false;
};

// Writes a temporary file beside the target, checks it, and only then replaces the target.
// Returns an empty string, or why it failed. After a failure the target is as it was.
juce::String writeSafely (const juce::File& target, const juce::String& text, const WriteFaults* = nullptr);
} // namespace presets
