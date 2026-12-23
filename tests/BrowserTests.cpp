// Phases 22 and 23 (docs/PHASE_22_24_PLAN.md): search and filters, stars and tags, the
// library file and its failures, factory sounds and starters. Everything runs in a new
// temporary folder.
#include "Library.h"
#include "PluginRig.h"
#include "TestHarness.h"

#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <utility>

#if JUCE_LINUX || JUCE_MAC
 #include <sys/stat.h>
#endif

using namespace testutil;
using namespace synth;

namespace
{
    struct TempFolder
    {
        juce::File folder = juce::File::createTempFile ("library");
        TempFolder()   { folder.createDirectory(); }
        ~TempFolder()  { folder.deleteRecursively(); }
        juce::File file (const juce::String& name) const   { return folder.getChildFile (name); }
        juce::File index() const                           { return file (library::indexName); }
        int count() const
        {
            return folder.findChildFiles (juce::File::findFilesAndDirectories, true, "*").size();
        }
    };

    juce::MemoryBlock bytesOf (const juce::File& f)
    {
        juce::MemoryBlock b;
        f.loadFileAsData (b);
        return b;
    }

    void writeBytes (const juce::File& f, const std::string& bytes)
    {
        f.deleteFile();
        juce::FileOutputStream out (f);
        out.write (bytes.data(), bytes.size());
    }

    juce::String star (const juce::File& folder, const juce::String& key, bool on = true)
    {
        return library::changeMark (folder, key, [on] (library::Mark& m) { m.favorite = on; });
    }

    juce::String tag (const juce::File& folder, const juce::String& key, const juce::String& typed)
    {
        juce::StringArray tags;
        const auto problem = library::parseTags (typed, tags);
        return problem.isNotEmpty() ? problem
                                    : library::changeMark (folder, key, [&tags] (library::Mark& m) { m.tags = tags; });
    }

    const library::Entry* entryNamed (const library::Contents& contents, const juce::String& name)
    {
        const int at = contents.findName (name);
        return at >= 0 ? &contents.entries[static_cast<std::size_t> (at)] : nullptr;
    }

    // Everything an undo step can change.
    struct Everything
    {
        ParameterValues values;
        RouteTable routes;
        SoundData sound;
        juce::String name, factoryId, file;
        bool modified = false;
        bool operator== (const Everything& o) const
        {
            return values == o.values && routes == o.routes && sound == o.sound && name == o.name
                   && factoryId == o.factoryId && file == o.file && modified == o.modified;
        }
    };

    Everything everything (SynthProcessor& p)
    {
        return { p.currentValues(), p.routeTable(), p.soundData(), p.presetName(), p.presetFactoryId(),
                 p.presetFile().getFullPathName(), p.presetModified() };
    }

    // A sound with something in every part, so that loading over it has much to replace.
    void makeBusy (Host& h)
    {
        h.set ("l1_svf_cutoff", 777.0f);
        h.set ("l2_on", 1.0f);
        h.set ("l1_delay_on", 1.0f);
        h.set ("global_reverb_on", 1.0f);
        h.set ("global_output_level", -7.0f);                  // belongs to the project
        h.set ("global_tempo", 93.0f);                         // belongs to the project
        CHECK (h.plugin->addRoute (5, { ModSource::lfo2, ModDest::pan, ModSource::velocity }, 1, 33.0f));
        auto wave = std::make_shared<WaveData>();
        for (int i = 0; i < waveFrameSize; ++i)
            wave->samples.push_back (static_cast<std::int16_t> ((i * 37) % 4001 - 2000));
        CHECK (h.plugin->setWave (0, 1, wave, 1, "Wave"));
        CHECK (h.plugin->captureSnapshot (2));
    }

    // True if `after` is exactly the recipe, with the project's own controls as in `before`.
    bool isRecipe (const Everything& after, const Everything& before, const factory::Recipe& recipe)
    {
        const auto built = factory::build (recipe);
        const auto& table = params::table();
        for (std::size_t i = 0; i < table.size(); ++i)
        {
            const float wanted = params::isInPreset (table[i]) ? built.values[i] : before.values[i];
            if (std::abs (params::toNormalised (table[i], after.values[i]) - params::toNormalised (table[i], wanted)) > 1.0e-6f)
            {
                std::printf ("  %s: %s is %g, wanted %g\n", recipe.name, table[i].id.c_str(),
                             static_cast<double> (after.values[i]), static_cast<double> (wanted));
                return false;
            }
        }
        return after.routes == built.routes && after.sound == SoundData {} && after.name == juce::String (recipe.name)
               && ! after.modified && after.file.isEmpty();
    }

    int undoDepth (SynthProcessor& p)
    {
        int n = 0;
        while (p.undo())
            ++n;
        for (int i = 0; i < n; ++i)
            p.redo();
        return n;
    }
}

// ---------------------------------------------------------------- B01

TEST_CASE (b01_search_and_filters_agree_with_a_simple_model)
{
    const char* const words[] = { "Bright", "pad", "WARM", "bass", "Glass", "\xC3\x84rger", "soft", "1", "2000", "-", "lead", "Pa" };
    std::mt19937 random (20261127);
    const auto pick = [&random] (int n) { return static_cast<int> (random() % static_cast<unsigned> (n)); };
    const auto word = [&] { return juce::String::fromUTF8 (words[pick (static_cast<int> (std::size (words)))]); };
    const auto recase = [&] (juce::String s)
    {
        const int how = pick (3);
        return how == 0 ? s : how == 1 ? s.toUpperCase() : s.toLowerCase();
    };
    int differences = 0, matched = 0;
    for (int n = 0; n < 10000; ++n)
    {
        library::Entry entry;
        for (int i = pick (3); i >= 0; --i)
            entry.name << recase (word()) << (pick (2) == 0 ? " " : "");
        for (int i = pick (4); i > 0; --i)
            entry.tags.add (recase (word()));
        entry.favorite = pick (2) == 0;
        if (pick (3) == 0)
            entry.factoryId = "f-x";

        library::Filter filter;
        juce::StringArray searched;
        for (int i = pick (3); i > 0; --i)
        {
            auto w = recase (word());
            if (pick (3) == 0)
                w = w.substring (pick (juce::jmax (1, w.length())));
            searched.add (w);
        }
        filter.search = searched.joinIntoString (pick (2) == 0 ? " " : "   ");
        filter.source = static_cast<library::Source> (pick (4));
        if (pick (3) == 0)
            filter.tag = recase (word());

        // The model, written out separately.
        bool expected = true;
        if (filter.source == library::Source::factory) expected = entry.factoryId.isNotEmpty();
        if (filter.source == library::Source::mine) expected = entry.factoryId.isEmpty();
        if (filter.source == library::Source::favorites) expected = entry.favorite;
        if (filter.tag.isNotEmpty())
        {
            bool has = false;
            for (const auto& t : entry.tags)
                has = has || t.toLowerCase() == filter.tag.toLowerCase();
            expected = expected && has;
        }
        for (const auto& w : searched)
        {
            bool found = entry.name.toLowerCase().contains (w.toLowerCase());
            for (const auto& t : entry.tags)
                found = found || t.toLowerCase().contains (w.toLowerCase());
            expected = expected && found;
        }
        matched += expected ? 1 : 0;
        differences += library::matches (entry, filter) != expected ? 1 : 0;
    }
    std::printf ("  10000 cases, %d matching, %d differences\n", matched, differences);
    CHECK (differences == 0);
    CHECK (matched > 500 && matched < 9500);                  // the cases are not all one way
}

// ---------------------------------------------------------------- B02

TEST_CASE (b02_stars_and_tags_are_kept_and_presets_are_not_touched)
{
    TempFolder t;
    Host h;
    h.plugin->setPresetFolder (t.folder);
    h.set ("l1_svf_cutoff", 900.0f);
    CHECK (h.plugin->savePreset ("Mine", false) == SynthProcessor::SaveOutcome::saved);
    CHECK (t.file ("Other.xml").replaceWithText (presets::toXmlText (defaultValues(), {})));
    CHECK (t.file ("Third.m1p").replaceWithText ("/p/version 14\n/p/part/t/1/p/mix/o1/g 0.5\n"));
    const auto a = bytesOf (t.file ("Mine.polypreset")), b = bytesOf (t.file ("Other.xml")), c = bytesOf (t.file ("Third.m1p"));

    CHECK (library::load (t.folder).indexProblem.isEmpty());   // no file yet
    CHECK (! t.index().exists());
    CHECK (star (t.folder, "Mine.polypreset").isEmpty());
    CHECK (tag (t.folder, "Mine.polypreset", " warm , Soft,, WARM ").isEmpty());
    CHECK (tag (t.folder, "Other.xml", "dark").isEmpty());
    CHECK (star (t.folder, "Third.m1p").isEmpty());
    CHECK (star (t.folder, library::factoryKey ("f-pad-1")).isEmpty());
    CHECK (bytesOf (t.file ("Mine.polypreset")) == a);
    CHECK (bytesOf (t.file ("Other.xml")) == b);
    CHECK (bytesOf (t.file ("Third.m1p")) == c);
    CHECK (t.count() == 4);                                    // three presets and the library file

    {
        const auto contents = library::load (t.folder);        // as a new instance reads it
        CHECK (contents.numFiles == 3 && contents.numFactory == 12);
        const auto* mine = entryNamed (contents, "Mine");
        CHECK (mine != nullptr && mine->favorite && mine->tags == juce::StringArray ({ "warm", "Soft" }));
        const auto* other = entryNamed (contents, "Other");
        CHECK (other != nullptr && ! other->favorite && other->tags == juce::StringArray ({ "dark" }));
        const auto* third = entryNamed (contents, "Third");
        CHECK (third != nullptr && third->favorite && third->tags.isEmpty());
        const auto* harbour = entryNamed (contents, "Slow Harbour");
        CHECK (harbour != nullptr && harbour->favorite && harbour->tags.contains ("pad"));
        CHECK (contents.allTags.contains ("dark") && contents.allTags.contains ("pad"));
        library::Filter favorites;
        favorites.source = library::Source::favorites;
        CHECK (library::filtered (contents, favorites).size() == 3);
    }
    // The index is not itself listed as a preset.
    CHECK (presets::list (t.folder).names.size() == 3);

    // A factory sound keeps its fixed tags whatever the file says.
    CHECK (library::changeMark (t.folder, library::factoryKey ("f-pad-1"),
                                [] (library::Mark& m) { m.tags.clear(); m.tags.add ("zzz"); }).isEmpty());
    CHECK (! entryNamed (library::load (t.folder), "Slow Harbour")->tags.contains ("zzz"));

    // Clearing the star and the tags removes the entry.
    CHECK (star (t.folder, "Mine.polypreset", false).isEmpty());
    CHECK (tag (t.folder, "Mine.polypreset", "").isEmpty());
    CHECK (library::readIndex (t.folder).index.count ("Mine.polypreset") == 0);

    // Tag rules.
    juce::StringArray tags;
    CHECK (library::parseTags (juce::String::repeatedString ("a", 24), tags).isEmpty() && tags.size() == 1);
    CHECK (library::parseTags (juce::String::repeatedString ("a", 25), tags).isNotEmpty());
    CHECK (library::parseTags ("1,2,3,4,5,6,7,8", tags).isEmpty() && tags.size() == 8);
    CHECK (library::parseTags ("1,2,3,4,5,6,7,8,9", tags).isNotEmpty());
    CHECK (library::parseTags ("a,A,a ,b", tags).isEmpty() && tags == juce::StringArray ({ "a", "b" }));
    CHECK (library::parseTags ("a\nb", tags).isNotEmpty());
    CHECK (library::parseTags (juce::String::charToString (7), tags).isNotEmpty());
    CHECK (library::parseTags (" , ,", tags).isEmpty() && tags.isEmpty());
    CHECK (library::parseTags (juce::String::fromUTF8 ("\xC3\xA4 <&\"'>"), tags).isEmpty() && tags.size() == 1);
    CHECK (tag (t.folder, "Other.xml", juce::String::fromUTF8 ("\xC3\xA4 <&\"'>, two words")).isEmpty());
    juce::StringArray awkward;
    awkward.add (juce::String::fromUTF8 ("\xC3\xA4 <&\"'>"));
    awkward.add ("two words");
    CHECK (entryNamed (library::load (t.folder), "Other")->tags == awkward);

    // A key that could not be read back is refused, and nothing is written.
    const auto before = bytesOf (t.index());
    CHECK (star (t.folder, juce::String ("bad") + juce::String::charToString (1)).isNotEmpty());
    CHECK (star (t.folder, "").isNotEmpty());
    CHECK (bytesOf (t.index()) == before);

    // A change that changes nothing writes nothing.
    const auto written = t.index().getLastModificationTime();
    CHECK (star (t.folder, "Third.m1p").isEmpty());
    CHECK (bytesOf (t.index()) == before && t.index().getLastModificationTime() == written);

    // A user file with a factory sound's name: both stay, and each is told apart.
    CHECK (h.plugin->savePreset ("pebble step", false) == SynthProcessor::SaveOutcome::saved);
    const auto contents = library::load (t.folder);
    const auto* user = entryNamed (contents, "pebble step");
    const auto* built = entryNamed (contents, "Pebble Step (factory)");
    CHECK (user != nullptr && ! user->isFactory());
    CHECK (built != nullptr && built->factoryId == "f-pluck-1");
}

// ---------------------------------------------------------------- B03

TEST_CASE (b03_a_library_file_that_cannot_be_used_is_left_alone)
{
    TempFolder t;
    CHECK (t.file ("Mine.polypreset").replaceWithText (presets::toXmlText (defaultValues(), {})));
    const std::string good = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<PolySynthLibrary format=\"1\">"
                             "<Entry key=\"Mine.polypreset\" favorite=\"1\"><Tag name=\"warm\"/></Entry></PolySynthLibrary>";
    writeBytes (t.index(), good);
    CHECK (library::load (t.folder).indexProblem.isEmpty());
    CHECK (entryNamed (library::load (t.folder), "Mine")->favorite);

    const auto entry = [] (const std::string& inside)
    {
        return "<PolySynthLibrary format=\"1\">" + inside + "</PolySynthLibrary>";
    };
    const std::pair<const char*, std::string> bad[] = {
        { "empty", "" },
        { "words", "not xml at all" },
        { "cut off", good.substr (0, good.size() / 2) },
        { "binary", std::string ("<PolySynthLibrary\0x", 19) },
        { "not UTF-8", "<PolySynthLibrary format=\"1\">\xff\xfe</PolySynthLibrary>" },
        { "wrong root", "<PolySynthPreset format=\"1\"/>" },
        { "no format", "<PolySynthLibrary/>" },
        { "newer", "<PolySynthLibrary format=\"2\"><Future/></PolySynthLibrary>" },
        { "document type", "<!DOCTYPE x [<!ENTITY a \"b\">]>" + entry ("") },
        { "unknown element", entry ("<Folder/>") },
        { "no key", entry ("<Entry favorite=\"1\"/>") },
        { "bad star", entry ("<Entry key=\"a\" favorite=\"yes\"/>") },
        { "repeated key", entry ("<Entry key=\"a\" favorite=\"1\"/><Entry key=\"a\" favorite=\"1\"/>") },
        { "long tag", entry ("<Entry key=\"a\" favorite=\"0\"><Tag name=\"" + std::string (25, 'x') + "\"/></Entry>") },
        { "repeated tag", entry ("<Entry key=\"a\" favorite=\"0\"><Tag name=\"x\"/><Tag name=\"X\"/></Entry>") },
        { "larger than 1 MB", entry ("") + std::string (1100000, ' ') },
        { "deeply nested", std::string (5000, '<') },
    };
    for (const auto& [what, text] : bad)
    {
        writeBytes (t.index(), text);
        const auto before = bytesOf (t.index());
        const auto contents = library::load (t.folder);
        const bool ok = contents.indexProblem.isNotEmpty() && contents.numFiles == 1 && contents.numFactory == 12
                        && ! entryNamed (contents, "Mine")->favorite;
        const bool refused = star (t.folder, "Mine.polypreset").isNotEmpty()
                             && tag (t.folder, "Mine.polypreset", "x").isNotEmpty();
        if (! (ok && refused && bytesOf (t.index()) == before))
            std::printf ("  not handled: %s\n", what);
        CHECK (ok);
        CHECK (refused);
        CHECK (bytesOf (t.index()) == before);
    }

    // A folder under that name.
    t.index().deleteFile();
    CHECK (t.index().createDirectory().wasOk());
    CHECK (library::load (t.folder).indexProblem.isNotEmpty());
    CHECK (star (t.folder, "Mine.polypreset").isNotEmpty());
    CHECK (t.index().isDirectory());
    t.index().deleteRecursively();

   #if JUCE_LINUX || JUCE_MAC
    // A pipe would stop a reader for ever if it were opened.
    CHECK (::mkfifo (t.index().getFullPathName().toRawUTF8(), 0600) == 0);
    const auto start = std::chrono::steady_clock::now();
    CHECK (library::load (t.folder).indexProblem.isNotEmpty());
    CHECK (star (t.folder, "Mine.polypreset").isNotEmpty());
    CHECK (std::chrono::steady_clock::now() - start < std::chrono::seconds (5));
    t.index().deleteFile();
   #endif

    // Each step of a write fails in turn: the old file stays, and no part file is left.
    writeBytes (t.index(), good);
    const auto before = bytesOf (t.index());
    for (int step = 0; step < 4; ++step)
    {
        presets::WriteFaults faults;
        faults.create = step == 0;
        faults.writePartway = step == 1;
        faults.readBack = step == 2;
        faults.replace = step == 3;
        const auto problem = library::changeMark (t.folder, "Mine.polypreset",
                                                  [] (library::Mark& m) { m.favorite = false; }, &faults);
        CHECK (problem.isNotEmpty());
        CHECK (bytesOf (t.index()) == before);
        CHECK (t.count() == 2);
    }

    // A folder that is not there yet is made by the first change.
    const auto missing = t.file ("not yet");
    CHECK (library::load (missing).indexProblem.isEmpty());
    CHECK (star (missing, library::factoryKey ("f-bass-1")).isEmpty());
    CHECK (missing.getChildFile (library::indexName).existsAsFile());

    // A full index takes no new entry, and keeps what it has.
    library::Index full;
    for (int i = 0; i < library::maximumEntries; ++i)
        full["p" + juce::String (i)].favorite = true;
    CHECK (t.index().replaceWithText (library::indexText (full)));
    CHECK (library::readIndex (t.folder).problem.isEmpty());
    const auto fullBytes = bytesOf (t.index());
    CHECK (star (t.folder, "one more").isNotEmpty());
    CHECK (bytesOf (t.index()) == fullBytes);
    CHECK (star (t.folder, "p5", false).isEmpty());
}

// ---------------------------------------------------------------- B04

TEST_CASE (b04_damaged_library_files_never_crash_and_are_read_by_the_rules_or_refused)
{
    library::Index source;
    source["A.polypreset"] = { true, { "warm", "soft" } };
    source["factory:f-pad-1"] = { true, {} };
    source[juce::String::fromUTF8 ("\xC3\x84 & <b>.xml")] = { false, { "dark" } };
    const auto text = library::indexText (source).toStdString();
    CHECK (library::parseIndex (text.data(), text.size()).index == source);

    std::mt19937 random (7);
    int accepted = 0, refused = 0, broken = 0;
    const char* const pieces[] = { "<", ">", "\"", "/", "&", "&#0;", "&#xD800;", "<Tag name=\"x\"/>", "<Entry key=\"A.polypreset\" favorite=\"1\"/>",
                                   "\xff", "\x01", "format=\"1\"", "]]>", "<!--", "<?x?>" };
    for (int n = 0; n < 10000; ++n)
    {
        std::string damaged = text;
        for (int change = static_cast<int> (random() % 4u); change >= 0; --change)
        {
            const auto at = damaged.empty() ? 0u : random() % damaged.size();
            switch (random() % 5u)
            {
                case 0: if (! damaged.empty()) damaged[at] = static_cast<char> (random() % 256u); break;
                case 1: damaged.erase (at, 1 + random() % 20u); break;
                case 2: damaged.insert (at, pieces[random() % std::size (pieces)]); break;
                case 3: damaged.resize (at); break;
                default: damaged.insert (at, damaged.substr (at, 1 + random() % 60u)); break;
            }
        }
        const auto read = library::parseIndex (damaged.data(), damaged.size());
        if (read.problem.isNotEmpty())
        {
            ++refused;
            broken += read.index.empty() ? 0 : 1;
            continue;
        }
        ++accepted;
        // What was accepted keeps every rule, and writing it gives it back.
        bool good = read.index.size() <= static_cast<std::size_t> (library::maximumEntries);
        for (const auto& [key, mark] : read.index)
        {
            juce::StringArray cleaned;
            good = good && key.isNotEmpty() && library::parseTags (mark.tags.joinIntoString (","), cleaned).isEmpty()
                   && cleaned == mark.tags;
        }
        const auto again = library::indexText (read.index).toStdString();
        const auto reread = library::parseIndex (again.data(), again.size());
        good = good && reread.problem.isEmpty() && reread.index == read.index;
        broken += good ? 0 : 1;
    }
    std::printf ("  10000 damaged files: %d refused, %d accepted, %d broke a rule\n", refused, accepted, broken);
    CHECK (broken == 0);
    CHECK (refused > 1000 && accepted > 100);
}

// ---------------------------------------------------------------- B05 and S01

TEST_CASE (b05_each_factory_sound_loads_as_one_undo_step)
{
    for (const auto& recipe : factory::sounds())
    {
        Host h (48000.0);
        makeBusy (h);
        const auto before = everything (*h.plugin);
        const int depth = undoDepth (*h.plugin);
        CHECK (h.plugin->loadFactory (recipe.id));
        const auto after = everything (*h.plugin);
        CHECK (isRecipe (after, before, recipe));
        CHECK (after.factoryId == juce::String (recipe.id));
        CHECK (undoDepth (*h.plugin) == depth + 1);
        CHECK (h.plugin->undo());
        CHECK (everything (*h.plugin) == before);
        CHECK (h.plugin->redo());
        CHECK (everything (*h.plugin) == after);
        h.on (60);
        h.seconds (0.2);
    }
    Host h;
    const auto before = everything (*h.plugin);
    CHECK (! h.plugin->loadFactory ("f-nothing"));
    CHECK (! h.plugin->loadFactory ("s-pad"));                 // a starter is not a factory sound
    CHECK (everything (*h.plugin) == before);
    CHECK (! h.plugin->canUndo());
}

TEST_CASE (b05_previous_next_save_and_projects_with_factory_sounds)
{
    TempFolder t;
    Host h;
    h.plugin->setPresetFolder (t.folder);
    const auto order = library::factoryOrder();
    CHECK (order.size() == 12);
    CHECK (h.plugin->loadFactory (order[0]));
    juce::StringArray seen { order[0] };
    for (int i = 1; i < 12; ++i)
    {
        CHECK (h.plugin->stepPreset (1));
        seen.add (h.plugin->presetFactoryId());
    }
    CHECK (seen == order);
    CHECK (h.plugin->stepPreset (1));
    CHECK (h.plugin->presetFactoryId() == order[0]);
    CHECK (h.plugin->stepPreset (-1));
    CHECK (h.plugin->presetFactoryId() == order[11]);

    // Saving makes your own copy, which is then an ordinary preset.
    CHECK (h.plugin->loadFactory ("f-bass-2"));
    const auto sound = everything (*h.plugin);
    CHECK (h.plugin->savePreset (h.plugin->presetName(), false) == SynthProcessor::SaveOutcome::saved);
    CHECK (h.plugin->presetFactoryId().isEmpty());
    CHECK (h.plugin->presetFile() == t.file ("Rubber Kerb.polypreset"));
    h.plugin->initPatch();
    CHECK (h.plugin->loadPreset ("Rubber Kerb"));
    CHECK (everything (*h.plugin).routes == sound.routes);
    // From a file, Next walks the folder as before.
    CHECK (h.plugin->stepPreset (1));
    CHECK (h.plugin->presetName() == "Rubber Kerb" && h.plugin->presetFactoryId().isEmpty());

    // A project keeps the settings and the name. It does not tie the song to the recipe.
    CHECK (h.plugin->loadFactory ("f-keys-2"));
    juce::MemoryBlock state;
    h.plugin->getStateInformation (state);
    Host again;
    again.plugin->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (again.plugin->presetName() == "Amber Tines");
    CHECK (! again.plugin->presetModified());
    CHECK (again.plugin->currentValues() == h.plugin->currentValues());
    CHECK (again.plugin->routeTable() == h.plugin->routeTable());
}

TEST_CASE (s01_each_starter_loads_as_one_undo_step)
{
    for (int k = 0; k < factory::numKinds; ++k)
    {
        const auto& recipe = factory::starters()[static_cast<std::size_t> (k)];
        Host h (48000.0);
        makeBusy (h);
        const auto before = everything (*h.plugin);
        const int depth = undoDepth (*h.plugin);
        CHECK (h.plugin->loadStarter (static_cast<factory::Kind> (k)));
        const auto after = everything (*h.plugin);
        CHECK (isRecipe (after, before, recipe));
        CHECK (after.factoryId.isEmpty());
        CHECK (undoDepth (*h.plugin) == depth + 1);
        CHECK (h.plugin->undoName() == juce::String (recipe.name));
        CHECK (h.plugin->undo());
        CHECK (everything (*h.plugin) == before);
        CHECK (h.plugin->redo());
        CHECK (everything (*h.plugin) == after);
    }
    Host h;
    CHECK (! h.plugin->loadStarter (static_cast<factory::Kind> (6)));
    CHECK (! h.plugin->canUndo());
}

// Export favorites (1.3): starred sounds only, nothing replaced, failures reported.
TEST_CASE (b06_export_favorites_copies_starred_sounds_and_replaces_nothing)
{
    TempFolder t, out;
    const auto plain = presets::toXmlText (defaultValues(), {});
    CHECK (t.file ("Mine.polypreset").replaceWithText (plain));
    CHECK (t.file ("Other.xml").replaceWithText (plain));
    CHECK (t.file ("Third.m1p").replaceWithText ("/p/version 14\n/p/part/t/1/p/mix/o1/g 0.5\n"));
    CHECK (t.file ("Broken.polypreset").replaceWithText ("not a preset"));
    CHECK (t.file ("Plain.polypreset").replaceWithText (plain));

    const auto none = library::exportFavorites (library::load (t.folder), out.folder);
    CHECK (none.favorites == 0 && none.problem.isNotEmpty() && out.count() == 0);

    for (const auto* key : { "Mine.polypreset", "Other.xml", "Third.m1p", "Broken.polypreset" })
        CHECK (star (t.folder, key).isEmpty());
    CHECK (star (t.folder, library::factoryKey ("f-pad-1")).isEmpty());
    const auto mine = bytesOf (t.file ("Mine.polypreset")), other = bytesOf (t.file ("Other.xml"));
    const int inFolder = t.count();
    CHECK (out.file ("Mine.polypreset").replaceWithText ("keep me"));

    const auto r = library::exportFavorites (library::load (t.folder), out.folder);
    CHECK (r.problem.isEmpty() && r.favorites == 5);
    CHECK (r.written.size() == 3 && r.renamed.size() == 1 && r.skipped.size() == 1 && r.failed.size() == 1);
    CHECK (r.skipped[0].startsWith ("Third") && r.failed[0].startsWith ("Broken"));
    CHECK (out.file ("Mine.polypreset").loadFileAsString() == "keep me");        // not replaced
    CHECK (bytesOf (out.file ("Mine (2).polypreset")) == mine);
    CHECK (bytesOf (out.file ("Other.polypreset")) == other);                   // .xml: same text
    const auto* recipe = factory::find ("f-pad-1");
    CHECK (recipe != nullptr);
    if (recipe != nullptr)
    {
        const auto built = factory::build (*recipe);
        CHECK (out.file (juce::String (recipe->name) + presets::extension).loadFileAsString()
               == presets::toXmlText (built.values, built.routes));
        CHECK (presets::readFile (out.file (juce::String (recipe->name) + presets::extension)).status
               == presets::Status::loaded);
    }
    CHECK (! out.file ("Plain.polypreset").exists() && ! out.file ("Third.polypreset").exists()
           && ! out.file ("Broken.polypreset").exists());
    CHECK (out.count() == 4);
    CHECK (bytesOf (t.file ("Mine.polypreset")) == mine && t.count() == inFolder);   // the library is untouched

    // Again: every name is taken now, so every file gets the next number.
    const auto again = library::exportFavorites (library::load (t.folder), out.folder);
    CHECK (again.written.size() == 3 && again.renamed.size() == 3);
    CHECK (out.file ("Mine (3).polypreset").existsAsFile() && out.file ("Other (2).polypreset").existsAsFile());

    // A write that fails leaves nothing behind and is reported for each sound.
    TempFolder third;
    presets::WriteFaults faults;
    faults.create = true;
    const auto bad = library::exportFavorites (library::load (t.folder), third.folder, &faults);
    CHECK (bad.written.isEmpty() && bad.failed.size() == 4 && third.count() == 0);
    faults = {};
    faults.readBack = true;
    const auto torn = library::exportFavorites (library::load (t.folder), third.folder, &faults);
    CHECK (torn.written.isEmpty() && torn.failed.size() == 4 && third.count() == 0);

    // A file is not a folder.
    CHECK (library::exportFavorites (library::load (t.folder), t.file ("Plain.polypreset")).problem.isNotEmpty());

    // Names a file cannot hold.
    CHECK (library::freeFileFor (out.folder, "a/b").getFileName() == "ab.polypreset"
           || library::freeFileFor (out.folder, "a/b").getFileName() == "a_b.polypreset");
    CHECK (library::freeFileFor (out.folder, "  ...  ").getFileName() == "Preset.polypreset");
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI juce;
    return testing_::runAll();
}
