#include "PresetFiles.h"

#include "ui/PresetNames.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <vector>

namespace presets
{
using namespace synth;

namespace
{
    ReadResult reject (const char* reason)
    {
        ReadResult r;
        r.reason = reason;
        return r;
    }

    int compareNames (const juce::String& a, const juce::String& b)
    {
        const int ignoringCapitals = a.compareIgnoreCase (b);
        return ignoringCapitals != 0 ? ignoringCapitals : a.compare (b);
    }

    std::filesystem::path pathOf (const juce::File& file)
    {
       #if JUCE_WINDOWS
        return std::filesystem::path (file.getFullPathName().toWideCharPointer());
       #else
        return std::filesystem::path (file.getFullPathName().toRawUTF8());
       #endif
    }

    // The preset's name as its file spells it: the file name without a known ending.
    juce::String stemOf (const juce::File& file)
    {
        const auto name = file.getFileName();
        for (const char* ending : { extension, ".xml", ".m1p" })
            if (name.endsWithIgnoreCase (ending))
                return name.dropLastCharacters (static_cast<int> (std::strlen (ending)));
        return name;
    }

    ReadResult convertM1p (const void* data, std::size_t size, int synthNumber)
    {
        synth::m1p::File parsed;
        const auto unreadable = synth::m1p::parse (static_cast<const char*> (data), size, parsed);
        if (! unreadable.empty())
            return reject (unreadable.c_str());
        synth::m1p::Result converted;
        const auto nothing = synth::m1p::convert (parsed, synthNumber, converted);
        if (! nothing.empty())
            return reject (nothing.c_str());
        using synth::m1p::Note;
        ReadResult r;
        r.status = Status::loaded;
        r.values = converted.values;
        r.routes = converted.routes;
        r.m1pSynth = synthNumber;
        r.importedCount = converted.count (Note::imported);
        r.guessedCount = converted.count (Note::guessed);
        r.limitedCount = converted.count (Note::limited);
        r.notImportedCount = converted.count (Note::notImported);
        r.report = std::move (converted.report);
        return r;
    }
}

Kind kindOf (const juce::File& file)
{
    const auto name = file.getFileName();
    if (name.endsWithIgnoreCase (extension)) return Kind::native;
    if (name.endsWithIgnoreCase (".xml"))    return Kind::xml;
    if (name.endsWithIgnoreCase (".m1p"))    return Kind::m1p;
    return Kind::other;
}

bool isOrdinaryFile (const juce::File& file)
{
    std::error_code error;
    return std::filesystem::is_regular_file (pathOf (file), error);
}

juce::String readWholeFile (const juce::File& file, int maximum, juce::MemoryBlock& bytes)
{
    bytes.reset();
    if (! file.exists())
        return "the file is missing";
    if (! isOrdinaryFile (file))
        return "it is not an ordinary file";
    const auto tooLarge = "the file is larger than " + juce::String (maximum / (1024 * 1024)) + " MB";
    if (file.getSize() > maximum)
        return tooLarge;
    juce::FileInputStream in (file);
    if (in.failedToOpen())
        return "the file cannot be read";
    // One byte more than allowed, in case the file grew since it was measured.
    in.readIntoMemoryBlock (bytes, maximum + 1);
    if (in.getStatus().failed())
        return "reading the file failed";
    if (bytes.getSize() > static_cast<std::size_t> (maximum))
        return tooLarge;
    return {};
}

juce::String toXmlText (const ParameterValues& values, const RouteTable& routes, const SoundData& sound)
{
    juce::XmlElement root ("PolySynthPreset");
    root.setAttribute ("format", formatNumber);
    root.setAttribute ("engine", session::engineNumber);
    session::addSoundElements (root, values, routes, sound, true);
    return root.toString();
}

ReadResult read (const void* data, std::size_t size)
{
    if (data == nullptr || size == 0)
        return reject ("the file is empty");
    if (size > static_cast<std::size_t> (maximumBytes))
        return reject ("the file is larger than 16 MB");
    const char* text = static_cast<const char*> (data);
    if (size >= 3 && std::memcmp (text, "\xEF\xBB\xBF", 3) == 0)       // a byte order mark
    {
        text += 3;
        size -= 3;
    }
    if (size == 0)
        return reject ("the file is empty");
    if (std::memchr (text, 0, size) != nullptr || ! juce::CharPointer_UTF8::isValidString (text, static_cast<int> (size)))
        return reject ("the file is not UTF-8 text");
    if (! session::isSafeToParse (text, size))
        return reject ("the file is cut off, damaged, nested too deeply or has comments or a document type, "
                       "which are not accepted");

    const auto xml = juce::parseXML (juce::String::fromUTF8 (text, static_cast<int> (size)));
    if (xml == nullptr)
        return reject ("the file is damaged or not XML");
    if (xml->hasTagName ("PolySynthState"))
        return reject ("it is a saved project state of this synth, not a preset");
    if (! xml->hasTagName ("PolySynthPreset"))
        return reject ("it is not a preset of this synth (XML from another program cannot be read)");
    switch (session::readVersion (*xml, formatNumber))
    {
        case session::Version::invalid:
            return reject ("the file is damaged or not a preset");
        case session::Version::newer:
        {
            ReadResult r;
            r.status = Status::newerFormat;
            r.reason = "it was made by a newer version";
            return r;
        }
        case session::Version::current:
            break;
    }

    const auto& table = params::table();
    ReadResult result;
    std::array<bool, params::count> seen {}, repaired {};
    bool anyKnown = false;
    int skippedRoutes = 0;
    // An older file never had the newer settings, so their absence is not a repair. A
    // parameter's version hint is the format that brought it in.
    const int fileFormat = xml->getStringAttribute ("format").getIntValue();
    for (const auto* container : xml->getChildIterator())
    {
        if (container->hasTagName ("Parameters"))
        {
            for (const auto* p : container->getChildWithTagNameIterator ("P"))
            {
                const int index = params::indexOf (p->getStringAttribute ("id").toStdString());
                if (index < 0 || ! params::isInPreset (table[static_cast<std::size_t> (index)]))
                    continue;                                  // unknown or not part of presets
                const auto i = static_cast<std::size_t> (index);
                bool changed = false;
                result.values[i] = session::readParameterValue (table[i], p->getStringAttribute ("value"), changed);
                seen[i] = anyKnown = true;
                repaired[i] = changed;
            }
        }
        else if (container->hasTagName ("Routes"))
        {
            for (const auto* e : container->getChildWithTagNameIterator ("Route"))
                skippedRoutes += session::readRouteElement (*e, result.routes) ? 0 : 1;
        }
        else if (container->hasTagName ("Waves"))
            skippedRoutes += session::readWaveElements (*container, result.sound);
        else if (container->hasTagName ("Snapshots"))
            skippedRoutes += session::readSnapshotElements (*container, result.sound);
    }
    if (! anyKnown)
        return reject ("the file is damaged: it has no settings");

    result.status = Status::loaded;
    result.repaired = skippedRoutes;
    for (std::size_t i = 0; i < table.size(); ++i)
        if (params::isInPreset (table[i]) && (repaired[i] || (! seen[i] && table[i].versionHint <= fileFormat)))
            ++result.repaired;
    return result;
}

ReadResult readM1pBytes (const void* data, std::size_t size, int synthNumber)
{
    return convertM1p (data, size, synthNumber);
}

ReadResult readFile (const juce::File& file, int m1pSynth)
{
    const bool isM1p = kindOf (file) == Kind::m1p;
    juce::MemoryBlock bytes;
    const auto problem = readWholeFile (file, isM1p ? static_cast<int> (synth::m1p::maximumBytes) : maximumBytes, bytes);
    if (problem.isNotEmpty())
        return reject (problem.toRawUTF8());
    return isM1p ? readM1pBytes (bytes.getData(), bytes.getSize(), m1pSynth) : read (bytes.getData(), bytes.getSize());
}

juce::File defaultFolder()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
               .getChildFile ("Library/Audio/Presets").getChildFile (JucePlugin_Manufacturer).getChildFile ("PolySynth");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile (JucePlugin_Manufacturer).getChildFile ("PolySynth").getChildFile ("Presets");
   #endif
}

Listing list (const juce::File& folder, bool limited)
{
    struct Found { juce::String stem; Kind kind; juce::File file; };
    Listing result;
    std::vector<Found> found;
    if (folder.exists() && ! folder.isDirectory())
        result.problem = "There is a file where the preset folder should be.";
    else if (folder.isDirectory())
    {
        std::error_code error;
        std::filesystem::directory_iterator probe (pathOf (folder), error);
        if (error)
            result.problem = "The preset folder cannot be read. Check its permissions.";
        else
            for (const auto& file : folder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, "*"))
            {
                const Kind kind = kindOf (file);
                if (kind != Kind::other && ! file.getFileName().startsWithChar ('.') && stemOf (file).isNotEmpty())
                    found.push_back ({ stemOf (file), kind, file });
            }
    }
    std::sort (found.begin(), found.end(), [] (const Found& a, const Found& b)
    {
        const int byName = compareNames (a.stem, b.stem);
        if (byName != 0)
            return byName < 0;
        if (a.kind != b.kind)
            return a.kind < b.kind;                            // .polypreset first
        return a.file.getFileName().compare (b.file.getFileName()) < 0;
    });

    // Files whose names are alike apart from capitals are now side by side.
    juce::StringArray names;
    names.ensureStorageAllocated (static_cast<int> (found.size()));
    for (std::size_t i = 0; i < found.size(); ++i)
    {
        const bool alike = (i > 0 && found[i - 1].stem.equalsIgnoreCase (found[i].stem))
                           || (i + 1 < found.size() && found[i + 1].stem.equalsIgnoreCase (found[i].stem));
        // Two .polypreset names that differ in capitals stay as they are spelt.
        names.add (alike && found[i].kind != Kind::native
                       ? found[i].stem + " (" + found[i].file.getFileName().fromLastOccurrenceOf (".", true, false) + ")"
                       : found[i].stem);
    }

    result.truncated = limited && found.size() > static_cast<std::size_t> (ui::maxPresetsListed);
    const std::size_t count = result.truncated ? static_cast<std::size_t> (ui::maxPresetsListed) : found.size();
    result.names.ensureStorageAllocated (static_cast<int> (count));
    result.files.ensureStorageAllocated (static_cast<int> (count));
    for (std::size_t i = 0; i < count; ++i)
    {
        result.names.add (names[static_cast<int> (i)]);
        result.files.add (found[i].file);
    }
    return result;
}

int find (const Listing& listing, const juce::String& name)
{
    // The listed name, then the preset name. In both, exact capitals win, and the list's
    // order puts .polypreset first.
    for (int pass = 0; pass < 4; ++pass)
        for (int i = 0; i < listing.names.size(); ++i)
        {
            const auto candidate = pass < 2 ? listing.names[i] : stemOf (listing.files[i]);
            if ((pass % 2) == 0 ? candidate == name : candidate.equalsIgnoreCase (name))
                return i;
        }
    return -1;
}

int findFile (const Listing& listing, const juce::File& file)
{
    for (int i = 0; i < listing.files.size(); ++i)
        if (listing.files[i].getFullPathName() == file.getFullPathName())
            return i;
    return -1;
}

int neighbour (const Listing& listing, const juce::String& current, int direction, const juce::File& currentFile)
{
    const int n = listing.names.size();
    if (n == 0)
        return -1;
    const int step = direction < 0 ? -1 : 1;
    if (current.isEmpty())
        return step > 0 ? 0 : n - 1;
    int at = currentFile == juce::File() ? -1 : findFile (listing, currentFile);
    if (at < 0)
        at = find (listing, current);
    if (at >= 0)
        return (at + step + n) % n;
    // Gone: carry on from where its name would be.
    int after = 0;
    while (after < n && compareNames (stemOf (listing.files[after]), current) < 0)
        ++after;
    return step > 0 ? after % n : (after - 1 + n) % n;
}

juce::File fileFor (const juce::File& folder, const juce::String& name)
{
    const Listing all = list (folder, false);
    juce::File ignoringCapitals;
    for (const auto& file : all.files)
        if (kindOf (file) == Kind::native)
        {
            if (stemOf (file) == name)
                return file;
            if (ignoringCapitals == juce::File() && stemOf (file).equalsIgnoreCase (name))
                ignoringCapitals = file;
        }
    return ignoringCapitals != juce::File() ? ignoringCapitals : folder.getChildFile (name + extension);
}

juce::String writeSafely (const juce::File& target, const juce::String& text, const WriteFaults* faults)
{
    if (target.isDirectory())
        return "a folder has that name";
    if (target.exists() && ! isOrdinaryFile (target))
        return "something that is not an ordinary file has that name";
    const juce::File folder = target.getParentDirectory();
    if (! folder.isDirectory() && folder.createDirectory().failed())
        return "the preset folder cannot be created";

    // Removed again by its destructor on every path that does not replace the target.
    const juce::TemporaryFile temporary (target, juce::TemporaryFile::useHiddenFile);
    const char* const bytes = text.toRawUTF8();
    const auto size = text.getNumBytesAsUTF8();
    {
        juce::FileOutputStream out (temporary.getFile());
        if ((faults != nullptr && faults->create) || out.failedToOpen())
            return "a file cannot be created in that folder";
        bool written = true;
        if (faults != nullptr && faults->writePartway)
        {
            out.write (bytes, size / 2);
            written = false;
        }
        else
            written = out.write (bytes, size);
        out.flush();
        if (! written || out.getStatus().failed())
            return "writing the file failed (is the disk full?)";
    }

    if (faults != nullptr && faults->readBack)
        temporary.getFile().appendText ("x", false, false, nullptr);
    juce::MemoryBlock check;
    if (! temporary.getFile().loadFileAsData (check) || ! check.matches (bytes, size))
        return "the written file did not read back correctly";

    if ((faults != nullptr && faults->replace) || ! temporary.overwriteTargetFileWithTemporary())
        return "the old file could not be replaced";
    return {};
}
} // namespace presets
