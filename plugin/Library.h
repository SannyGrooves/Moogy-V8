#pragma once
// The preset browser's data (F20, docs/PHASE_22_24_PLAN.md): factory sounds and the
// preset folder as one list, search and filters, and the file that holds stars and tags.
// Nothing here is called from the audio thread, and nothing here changes the sound.
// A preset file is never rewritten to store a star or a tag.
#include "PresetFiles.h"
#include "synth/Factory.h"

#include <functional>
#include <map>
#include <vector>

namespace library
{
constexpr int formatNumber = 1;
constexpr int maximumBytes = 1024 * 1024;
constexpr int maximumEntries = 5000;
constexpr int maximumTagLength = 24, maximumTags = 8;
constexpr const char* indexName = "library.index";       // not .xml: it is not a preset

struct Mark
{
    bool favorite = false;
    juce::StringArray tags;
    bool operator== (const Mark& o) const   { return favorite == o.favorite && tags == o.tags; }
    bool isEmpty() const                    { return ! favorite && tags.isEmpty(); }
};

// By key: a preset file's name with its ending, or "factory:" and the sound's id.
using Index = std::map<juce::String, Mark>;

juce::String factoryKey (const juce::String& id);         // "factory:<id>"

// Splits "warm, soft" into tags: trimmed, empty ones dropped, repeats that differ only in
// capitals counted once. Returns an empty string, or why the tags are not allowed.
juce::String parseTags (const juce::String& typed, juce::StringArray& tags);

struct IndexRead
{
    Index index;                           // empty if there is a problem
    juce::String problem;                  // why it cannot be used; empty if usable or missing
};
IndexRead readIndex (const juce::File& folder);
IndexRead parseIndex (const void* data, std::size_t size);
juce::String indexText (const Index&);

// Reads the file again, applies `change` to the entry for `key`, and writes it with the
// same safe replace as a preset. Returns an empty string, or why nothing was changed.
// A file that cannot be used is left exactly as it is.
juce::String changeMark (const juce::File& folder, const juce::String& key, const std::function<void (Mark&)>& change,
                         const presets::WriteFaults* = nullptr);

struct Entry
{
    juce::String name;                     // as listed; all different
    juce::String key;                      // as in Index
    juce::File file;                       // empty for a factory sound
    juce::String factoryId;                // empty for a file
    juce::StringArray tags;
    bool favorite = false;
    bool isFactory() const                 { return factoryId.isNotEmpty(); }
};

struct Contents
{
    std::vector<Entry> entries;            // in order: ignoring capitals
    presets::Listing files;                // the preset folder alone
    int numFactory = 0, numFiles = 0;
    bool truncated = false;
    juce::String folderProblem, indexProblem;
    juce::StringArray allTags;             // every tag in use, once each, in order

    int findName (const juce::String&) const;          // exact, or -1
    int findFile (const juce::File&) const;
    int findFactory (const juce::String& id) const;
};

Contents load (const juce::File& folder);

enum class Source { all, factory, mine, favorites };

struct Filter
{
    juce::String search;                   // every word must be in the name or in a tag
    Source source = Source::all;
    juce::String tag;                      // empty: any
};

bool matches (const Entry&, const Filter&);
std::vector<int> filtered (const Contents&, const Filter&);          // indices into entries

// Factory sound ids in the order Previous and Next walk them.
juce::StringArray factoryOrder();

// ---------------- Export Favorites
// Every starred sound, written to another folder as a .polypreset file. A .polypreset or
// .xml file is copied as it is (the same text); a factory sound is written as Save would
// write it. A .m1p file is skipped: it holds three synths, so one has to be chosen and
// saved first. A file that is already there is never replaced: the new one gets " (2)",
// " (3)" and so on. Nothing in the preset folder or the library file is changed.
struct ExportReport
{
    int favorites = 0;                     // starred sounds found
    juce::StringArray written;             // file names written, in list order
    juce::StringArray renamed;             // "Pad: saved as Pad (2).polypreset"
    juce::StringArray skipped;             // "name: why"
    juce::StringArray failed;              // "name: why"
    juce::String problem;                  // why nothing was tried; empty otherwise
};

int numFavorites (const Contents&);
ExportReport exportFavorites (const Contents&, const juce::File& destination, const presets::WriteFaults* = nullptr);

// "<name>.polypreset" in `folder`, or the first of "<name> (2).polypreset", "<name> (3)..."
// that is not there yet. Characters a file name cannot hold are replaced.
juce::File freeFileFor (const juce::File& folder, const juce::String& name);

// The folder the export window opened last, kept in export-folder.txt beside the preset
// folder (as ir-folder.txt). Empty if none was chosen yet.
juce::File rememberedExportFolder();
void rememberExportFolder (const juce::File&);
} // namespace library
