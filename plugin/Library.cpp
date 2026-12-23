#include "Library.h"

#include "SessionState.h"

#include <algorithm>
#include <cstring>

namespace library
{
namespace
{
    bool hasControlCharacter (const juce::String& text)
    {
        for (auto p = text.getCharPointer(); ! p.isEmpty();)
        {
            const auto c = static_cast<juce::uint32> (p.getAndAdvance());
            if (c < 0x20 || (c >= 0x7f && c <= 0x9f) || c == 0xfffe || c == 0xffff || (c >= 0xd800 && c <= 0xdfff)
                || c > 0x10ffff)
                return true;
        }
        return false;
    }

    bool isAllowedTag (const juce::String& tag)
    {
        return tag.isNotEmpty() && tag.length() <= maximumTagLength && tag == tag.trim()
               && ! tag.containsChar (',') && ! hasControlCharacter (tag);
    }

    bool isAllowedKey (const juce::String& key)
    {
        return key.isNotEmpty() && key.length() <= 400 && ! hasControlCharacter (key);
    }

    bool containsIgnoringCapitals (const juce::StringArray& list, const juce::String& text)
    {
        return list.contains (text, true);
    }

    IndexRead refuse (const char* why)
    {
        IndexRead r;
        r.problem = why;
        return r;
    }

    int compareNames (const juce::String& a, const juce::String& b)
    {
        const int ignoringCapitals = a.compareIgnoreCase (b);
        return ignoringCapitals != 0 ? ignoringCapitals : a.compare (b);
    }
}

juce::String factoryKey (const juce::String& id)    { return "factory:" + id; }

juce::String parseTags (const juce::String& typed, juce::StringArray& tags)
{
    tags.clear();
    juce::StringArray parts;
    parts.addTokens (typed, ",", "");
    for (const auto& part : parts)
    {
        const auto tag = part.trim();
        if (tag.isEmpty() || containsIgnoringCapitals (tags, tag))
            continue;
        if (tag.length() > maximumTagLength)
            return "a tag can have at most " + juce::String (maximumTagLength) + " characters";
        if (! isAllowedTag (tag))
            return "a tag has a character that is not allowed";
        if (tags.size() >= maximumTags)
            return "a preset can have at most " + juce::String (maximumTags) + " tags";
        tags.add (tag);
    }
    return {};
}

namespace
{
IndexRead readEntries (const void* data, std::size_t size)
{
    if (data == nullptr || size == 0)
        return refuse ("it is empty");
    if (size > static_cast<std::size_t> (maximumBytes))
        return refuse ("it is larger than 1 MB");
    const char* text = static_cast<const char*> (data);
    if (std::memchr (text, 0, size) != nullptr || ! juce::CharPointer_UTF8::isValidString (text, static_cast<int> (size)))
        return refuse ("it is not UTF-8 text");
    if (! session::isSafeToParse (text, size))
        return refuse ("it is cut off or damaged");
    const auto xml = juce::parseXML (juce::String::fromUTF8 (text, static_cast<int> (size)));
    if (xml == nullptr || ! xml->hasTagName ("PolySynthLibrary"))
        return refuse ("it is damaged or is not this synth's library file");
    switch (session::readVersion (*xml, formatNumber))
    {
        case session::Version::invalid: return refuse ("it is damaged");
        case session::Version::newer:   return refuse ("it was made by a newer version");
        case session::Version::current: break;
    }

    // Anything unexpected refuses the whole file, so that a later write can never drop it.
    IndexRead result;
    for (const auto* e : xml->getChildIterator())
    {
        if (! e->hasTagName ("Entry"))
            return refuse ("it has something this version does not know");
        const auto key = e->getStringAttribute ("key");
        const auto favorite = e->getStringAttribute ("favorite");
        if (! isAllowedKey (key) || (favorite != "0" && favorite != "1") || result.index.count (key) != 0)
            return refuse ("it has a damaged or repeated entry");
        Mark mark;
        mark.favorite = favorite == "1";
        for (const auto* t : e->getChildIterator())
        {
            const auto tag = t->getStringAttribute ("name");
            if (! t->hasTagName ("Tag") || ! isAllowedTag (tag) || containsIgnoringCapitals (mark.tags, tag)
                || mark.tags.size() >= maximumTags)
                return refuse ("it has a damaged tag");
            mark.tags.add (tag);
        }
        if (result.index.size() >= static_cast<std::size_t> (maximumEntries))
            return refuse ("it has too many entries");
        result.index.emplace (key, std::move (mark));
    }
    return result;
}
}

IndexRead parseIndex (const void* data, std::size_t size)
{
    auto result = readEntries (data, size);
    if (result.problem.isNotEmpty())
        return result;
    // The XML reader accepts some broken character codes that cannot be written back as
    // they were read. Such a file is damaged: rewriting it would change its entries.
    const auto text = indexText (result.index);
    const auto again = readEntries (text.toRawUTF8(), text.getNumBytesAsUTF8());
    if (again.problem.isNotEmpty() || again.index != result.index)
        return refuse ("it has characters that cannot be kept");
    return result;
}

juce::String indexText (const Index& index)
{
    juce::XmlElement root ("PolySynthLibrary");
    root.setAttribute ("format", formatNumber);
    for (const auto& [key, mark] : index)
    {
        auto* e = root.createNewChildElement ("Entry");
        e->setAttribute ("key", key);
        e->setAttribute ("favorite", mark.favorite ? "1" : "0");
        for (const auto& tag : mark.tags)
            e->createNewChildElement ("Tag")->setAttribute ("name", tag);
    }
    return root.toString();
}

IndexRead readIndex (const juce::File& folder)
{
    const auto file = folder.getChildFile (indexName);
    if (! file.exists())
        return {};
    juce::MemoryBlock bytes;
    const auto problem = presets::readWholeFile (file, maximumBytes, bytes);
    if (problem.isNotEmpty())
    {
        IndexRead r;
        r.problem = problem;
        return r;
    }
    return parseIndex (bytes.getData(), bytes.getSize());
}

juce::String changeMark (const juce::File& folder, const juce::String& key, const std::function<void (Mark&)>& change,
                         const presets::WriteFaults* faults)
{
    if (! isAllowedKey (key))
        return "this file's name cannot be stored in the library file";
    auto read = readIndex (folder);
    if (read.problem.isNotEmpty())
        return "the library file cannot be used (" + read.problem + "). It was left as it is";

    const auto found = read.index.find (key);
    Mark mark = found == read.index.end() ? Mark {} : found->second;
    const Mark before = mark;
    change (mark);
    if (mark == before)
        return {};
    if (mark.tags.size() > maximumTags)
        return "a preset can have at most " + juce::String (maximumTags) + " tags";
    for (const auto& tag : mark.tags)
        if (! isAllowedTag (tag))
            return "a tag is not allowed";
    if (mark.isEmpty())
        read.index.erase (key);
    else
        read.index[key] = mark;
    if (read.index.size() > static_cast<std::size_t> (maximumEntries))
        return "the library file is full";

    const auto text = indexText (read.index);
    // Never write a file that would not read back as meant.
    const auto check = parseIndex (text.toRawUTF8(), text.getNumBytesAsUTF8());
    if (check.problem.isNotEmpty() || check.index != read.index)
        return "the library file would be too large or could not be read back";
    return presets::writeSafely (folder.getChildFile (indexName), text, faults);
}

int Contents::findName (const juce::String& name) const
{
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (entries[i].name == name)
            return static_cast<int> (i);
    return -1;
}

int Contents::findFile (const juce::File& file) const
{
    if (file != juce::File())
        for (std::size_t i = 0; i < entries.size(); ++i)
            if (! entries[i].isFactory() && entries[i].file == file)
                return static_cast<int> (i);
    return -1;
}

int Contents::findFactory (const juce::String& id) const
{
    if (id.isNotEmpty())
        for (std::size_t i = 0; i < entries.size(); ++i)
            if (entries[i].factoryId == id)
                return static_cast<int> (i);
    return -1;
}

Contents load (const juce::File& folder)
{
    Contents result;
    const auto listing = presets::list (folder);
    result.folderProblem = listing.problem;
    result.truncated = listing.truncated;
    const auto marks = readIndex (folder);
    result.indexProblem = marks.problem;

    const auto markFor = [&marks] (const juce::String& key)
    {
        const auto found = marks.index.find (key);
        return found == marks.index.end() ? Mark {} : found->second;
    };

    juce::StringArray taken;                 // for telling alike names apart
    result.entries.reserve (static_cast<std::size_t> (listing.names.size()) + synth::factory::sounds().size());
    for (int i = 0; i < listing.names.size(); ++i)
    {
        Entry e;
        e.name = listing.names[i];
        e.file = listing.files[i];
        e.key = e.file.getFileName();
        const auto mark = markFor (e.key);
        e.favorite = mark.favorite;
        e.tags = mark.tags;
        taken.add (e.name.toLowerCase());
        result.entries.push_back (std::move (e));
    }
    result.numFiles = listing.names.size();
    result.files = listing;
    taken.sort (false);
    const auto isTaken = [&taken] (const juce::String& name)
    {
        const auto lower = name.toLowerCase();
        return std::binary_search (taken.begin(), taken.end(), lower,
                                   [] (const juce::String& a, const juce::String& b) { return a.compare (b) < 0; });
    };

    for (const auto& recipe : synth::factory::sounds())
    {
        Entry e;
        e.name = recipe.name;
        while (isTaken (e.name))
            e.name << " (factory)";
        e.factoryId = recipe.id;
        e.key = factoryKey (e.factoryId);
        e.favorite = markFor (e.key).favorite;
        e.tags.addTokens (juce::String (recipe.tags), ",", "");   // fixed
        result.entries.push_back (std::move (e));
        ++result.numFactory;
    }

    std::stable_sort (result.entries.begin(), result.entries.end(),
                      [] (const Entry& a, const Entry& b) { return compareNames (a.name, b.name) < 0; });
    for (const auto& e : result.entries)
        for (const auto& tag : e.tags)
            if (! containsIgnoringCapitals (result.allTags, tag))
                result.allTags.add (tag);
    result.allTags.sortNatural();
    return result;
}

bool matches (const Entry& entry, const Filter& filter)
{
    if ((filter.source == Source::factory && ! entry.isFactory())
        || (filter.source == Source::mine && entry.isFactory())
        || (filter.source == Source::favorites && ! entry.favorite))
        return false;
    if (filter.tag.isNotEmpty() && ! containsIgnoringCapitals (entry.tags, filter.tag))
        return false;
    juce::StringArray words;
    words.addTokens (filter.search, " \t\r\n", "");
    for (const auto& word : words)
    {
        if (word.isEmpty() || entry.name.containsIgnoreCase (word))
            continue;
        bool inTag = false;
        for (const auto& tag : entry.tags)
            inTag = inTag || tag.containsIgnoreCase (word);
        if (! inTag)
            return false;
    }
    return true;
}

std::vector<int> filtered (const Contents& contents, const Filter& filter)
{
    std::vector<int> out;
    for (std::size_t i = 0; i < contents.entries.size(); ++i)
        if (matches (contents.entries[i], filter))
            out.push_back (static_cast<int> (i));
    return out;
}

juce::StringArray factoryOrder()
{
    std::vector<const synth::factory::Recipe*> list;
    for (const auto& r : synth::factory::sounds())
        list.push_back (&r);
    std::sort (list.begin(), list.end(), [] (const synth::factory::Recipe* a, const synth::factory::Recipe* b)
    {
        return compareNames (a->name, b->name) < 0;
    });
    juce::StringArray ids;
    for (const auto* r : list)
        ids.add (r->id);
    return ids;
}

// ---------------------------------------------------------------- Export Favorites

int numFavorites (const Contents& contents)
{
    int n = 0;
    for (const auto& e : contents.entries)
        n += e.favorite ? 1 : 0;
    return n;
}

juce::File freeFileFor (const juce::File& folder, const juce::String& name)
{
    auto base = juce::File::createLegalFileName (name.trim()).trim();
    while (base.startsWithChar ('.'))
        base = base.substring (1);
    while (base.endsWithChar ('.'))
        base = base.dropLastCharacters (1);
    if (base.isEmpty())
        base = "Preset";
    auto file = folder.getChildFile (base + presets::extension);
    for (int n = 2; file.exists() && n < 100000; ++n)
        file = folder.getChildFile (base + " (" + juce::String (n) + ")" + presets::extension);
    return file;
}

ExportReport exportFavorites (const Contents& contents, const juce::File& destination, const presets::WriteFaults* faults)
{
    ExportReport report;
    report.favorites = numFavorites (contents);
    if (contents.indexProblem.isNotEmpty())
    {
        report.problem = "the library file cannot be used (" + contents.indexProblem + "), so the favorites are not known";
        return report;
    }
    if (report.favorites == 0)
    {
        report.problem = "there are no favorites yet";
        return report;
    }
    if (destination == juce::File() || (destination.exists() && ! destination.isDirectory()))
    {
        report.problem = "that is not a folder";
        return report;
    }
    if (! destination.isDirectory() && destination.createDirectory().failed())
    {
        report.problem = "the folder cannot be created";
        return report;
    }

    for (const auto& e : contents.entries)
    {
        if (! e.favorite)
            continue;
        juce::String text, name;
        if (e.isFactory())
        {
            const auto* recipe = synth::factory::find (e.factoryId.toStdString());
            if (recipe == nullptr)
            {
                report.skipped.add (e.name + ": this factory sound is not in this version");
                continue;
            }
            const auto built = synth::factory::build (*recipe);
            text = presets::toXmlText (built.values, built.routes);
            name = recipe->name;
        }
        else
        {
            const auto kind = presets::kindOf (e.file);
            if (kind == presets::Kind::m1p)
            {
                report.skipped.add (e.name + ": a .m1p file holds three synths. Load it, choose one and save it first");
                continue;
            }
            if (! presets::isOrdinaryFile (e.file))
            {
                report.failed.add (e.name + ": the file is no longer there");
                continue;
            }
            juce::MemoryBlock bytes;
            const auto readProblem = presets::readWholeFile (e.file, presets::maximumBytes, bytes);
            if (readProblem.isNotEmpty())
            {
                report.failed.add (e.name + ": " + readProblem);
                continue;
            }
            const auto check = presets::read (bytes.getData(), bytes.getSize());
            if (check.status == presets::Status::rejected)
            {
                report.failed.add (e.name + ": it is not a preset this synth can read ("
                                   + check.reason + ")");
                continue;
            }
            text = juce::String::fromUTF8 (static_cast<const char*> (bytes.getData()), static_cast<int> (bytes.getSize()));
            name = e.file.getFileNameWithoutExtension();
        }

        const auto target = freeFileFor (destination, name);
        if (target.exists())
        {
            report.failed.add (e.name + ": every free name is taken");
            continue;
        }
        const auto failure = presets::writeSafely (target, text, faults);
        if (failure.isNotEmpty())
        {
            report.failed.add (e.name + ": " + failure);
            continue;
        }
        report.written.add (target.getFileName());
        if (target.getFileNameWithoutExtension() != name)
            report.renamed.add (e.name + ": saved as " + target.getFileName());
    }
    return report;
}

namespace
{
    juce::File exportSettingsFile()
    {
        return presets::defaultFolder().getParentDirectory().getChildFile ("export-folder.txt");
    }
}

juce::File rememberedExportFolder()
{
    const auto remembered = exportSettingsFile().loadFileAsString().trim();
    return remembered.isNotEmpty() && juce::File::isAbsolutePath (remembered) ? juce::File (remembered) : juce::File();
}

void rememberExportFolder (const juce::File& folder)
{
    const auto file = exportSettingsFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (folder.getFullPathName());
}
} // namespace library
