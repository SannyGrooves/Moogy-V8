// Q04 to Q08, Q11, Q15 of docs/PHASE_3_PLAN.md and M04 of docs/M1P_IMPORT_PLAN.md, through
// the processor. File tests use a new folder of their own, never the real preset folder.
#include "FixtureRender.h"
#include "PluginRig.h"
#include "TestHarness.h"
#include "ui/PresetNames.h"

#include <cmath>
#include <fstream>
#include <random>

#if ! JUCE_WINDOWS
 #include <sys/stat.h>
 #include <unistd.h>
#endif

using namespace testutil;
using namespace synth;

namespace
{
    struct TempFolder
    {
        juce::File folder = juce::File::createTempFile ("presets");
        TempFolder()   { folder.createDirectory(); }
        ~TempFolder()  { folder.deleteRecursively(); }
        juce::File file (const juce::String& name) const   { return folder.getChildFile (name); }
        // Everything inside, hidden files too: used to look for leftovers.
        int count() const
        {
            return folder.findChildFiles (juce::File::findFilesAndDirectories, true, "*").size();
        }
    };

    struct Sound
    {
        ParameterValues values;
        RouteTable routes;
        bool operator== (const Sound& o) const { return values == o.values && routes == o.routes; }
    };

    RouteTable routesOf (SynthProcessor& p)
    {
        juce::MemoryBlock bytes;
        p.getStateInformation (bytes);
        return session::read (bytes.getData(), static_cast<int> (bytes.getSize())).data.routes;
    }

    Sound soundOf (SynthProcessor& p)  { return { p.currentValues(), routesOf (p) }; }

    std::string stateText (SynthProcessor& p)
    {
        juce::MemoryBlock bytes;
        p.getStateInformation (bytes);
        return std::string (static_cast<const char*> (bytes.getData()), bytes.getSize());
    }

    session::Data sessionOf (SynthProcessor& p)
    {
        juce::MemoryBlock bytes;
        p.getStateInformation (bytes);
        return session::read (bytes.getData(), static_cast<int> (bytes.getSize())).data;
    }

    juce::String presetText (SynthProcessor& p)  { return presets::toXmlText (p.currentValues(), routesOf (p)); }

    // The limiter's two parameters were removed in 1.3 (D067), and so were the pattern
    // filter's and tracking oscillator's (D069). Older files still have them; they are
    // ignored on loading and no longer written, so they are left out of comparisons.
    bool isRetired (const juce::String& id)
    {
        return id.startsWith ("global_limiter_") || id.contains ("_pattern_") || id.contains ("_tracker_");
    }
    void dropRetired (juce::XmlElement& root)
    {
        if (auto* list = root.getChildByName ("Parameters"))
            for (int i = list->getNumChildElements(); --i >= 0;)
                if (isRetired (list->getChildElement (i)->getStringAttribute ("id")))
                    list->removeChildElement (list->getChildElement (i), true);
    }
    juce::String withoutRetired (const juce::String& text)
    {
        auto xml = juce::parseXML (text);
        if (xml == nullptr)
            return text;
        dropRetired (*xml);
        return xml->toString (juce::XmlElement::TextFormat().singleLine());
    }

    // Turns what is written now back into what format 1 would have written, so that it can
    // be compared with a file from before. Every setting added since must be at its
    // default (counted in `notAtDefault` if not); nothing else may be left out.
    juce::String asFormat1 (juce::XmlElement& now, const juce::XmlElement& defaults, int& notAtDefault)
    {
        const auto valueIn = [] (const juce::XmlElement& root, const juce::String& id)
        {
            auto* list = root.getChildByName ("Parameters");
            auto* found = list != nullptr ? list->getChildByAttribute ("id", id) : nullptr;
            return found != nullptr ? found->getStringAttribute ("value") : juce::String ("(missing)");
        };
        if (auto* list = now.getChildByName ("Parameters"))
            for (int i = list->getNumChildElements(); --i >= 0;)
            {
                auto* entry = list->getChildElement (i);
                const auto id = entry->getStringAttribute ("id");
                if (params::indexOf (id.toStdString()) < params::numOriginalParameters)
                    continue;
                notAtDefault += entry->getStringAttribute ("value") == valueIn (defaults, id) ? 0 : 1;
                list->removeChildElement (entry, true);
            }
        now.setAttribute ("format", 1);
        return now.toString (juce::XmlElement::TextFormat().singleLine());
    }

    bool samePositions (const ParameterValues& a, const ParameterValues& b, bool presetOnly)
    {
        const auto& table = params::table();
        for (std::size_t i = 0; i < table.size(); ++i)
            if ((! presetOnly || params::isInPreset (table[i]))
                && std::abs (params::toNormalised (table[i], a[i]) - params::toNormalised (table[i], b[i])) > 1.0e-6f)
                return false;
        return true;
    }

    // What a loaded preset must leave alone.
    bool excludedUntouched (const session::Data& before, const session::Data& after)
    {
        const auto& table = params::table();
        for (std::size_t i = 0; i < table.size(); ++i)
            if (! params::isInPreset (table[i]) && before.values[i] != after.values[i])
                return false;
        return before.voicePool == after.voicePool && before.offlineFourTimes == after.offlineFourTimes
               && before.screenScale == after.screenScale;
    }

    struct Listener : juce::AudioProcessorListener
    {
        int values = 0, gesturesBegun = 0, gesturesEnded = 0, projectChanged = 0;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override     { ++values; }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { projectChanged += d.nonParameterStateChanged ? 1 : 0; }
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++gesturesBegun; }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override   { ++gesturesEnded; }
        void clear()  { values = gesturesBegun = gesturesEnded = projectChanged = 0; }
    };

    void writeText (const juce::File& file, const std::string& text)
    {
        std::ofstream out (file.getFullPathName().toStdString(), std::ios::binary);
        out << text;
    }

    // A small preset text with the given Parameters and Routes lines.
    std::string preset (const std::string& parameters, const std::string& routes = {},
                        const std::string& attributes = "format=\"1\" engine=\"1\"")
    {
        return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<PolySynthPreset " + attributes + ">\n<Parameters>"
               + parameters + "</Parameters>\n<Routes>" + routes + "</Routes>\n</PolySynthPreset>\n";
    }

    std::string p (const std::string& id, const std::string& value)  { return "<P id=\"" + id + "\" value=\"" + value + "\"/>"; }
}

// ---------------------------------------------------------------- Q04

TEST_CASE (q04_preset_round_trip)
{
    TempFolder temp;
    PatchMaker make (3004);
    int textDiffers = 0, positionDiffers = 0, routesDiffer = 0, excludedChanged = 0, failed = 0;
    for (int trial = 0; trial < 1000; ++trial)
    {
        Host a, b;
        a.plugin->setPresetFolder (temp.folder);
        b.plugin->setPresetFolder (temp.folder);
        load (*a.plugin, randomSession (make));
        load (*b.plugin, randomSession (make));           // different project settings
        failed += a.plugin->savePreset ("Round trip", true) == SynthProcessor::SaveOutcome::saved ? 0 : 1;
        const auto first = temp.file ("Round trip.polypreset").loadFileAsString();
        const auto before = sessionOf (*b.plugin);
        failed += b.plugin->loadPreset ("Round trip") ? 0 : 1;
        const auto after = sessionOf (*b.plugin);
        positionDiffers += samePositions (a.plugin->currentValues(), after.values, true) ? 0 : 1;
        routesDiffer += routesOf (*a.plugin) == after.routes ? 0 : 1;
        excludedChanged += excludedUntouched (before, after) ? 0 : 1;
        failed += b.plugin->savePreset ("Round trip", true) == SynthProcessor::SaveOutcome::saved ? 0 : 1;
        textDiffers += temp.file ("Round trip.polypreset").loadFileAsString() == first ? 0 : 1;
        failed += b.plugin->presetModified() ? 1 : 0;
        temp.file ("Round trip.polypreset").deleteFile();
    }
    std::printf ("  1000 round trips: %d text, %d position, %d route and %d excluded-setting differences; %d failures\n",
                 textDiffers, positionDiffers, routesDiffer, excludedChanged, failed);
    CHECK (textDiffers == 0 && positionDiffers == 0 && routesDiffer == 0 && excludedChanged == 0 && failed == 0);
}

TEST_CASE (q04_loaded_presets_sound_bit_for_bit_the_same)
{
    TempFolder temp;
    PatchMaker make (3005);
    int different = 0, audible = 0;
    for (int trial = 0; trial < 100; ++trial)
    {
        auto data = randomSession (make);
        auto other = randomSession (make);
        // Equal project settings: what a preset does not store.
        const auto& table = params::table();
        for (std::size_t i = 0; i < table.size(); ++i)
            if (! params::isInPreset (table[i]))
                other.values[i] = data.values[i];
        other.voicePool = data.voicePool;
        other.offlineFourTimes = data.offlineFourTimes;

        Host a, b;
        load (*a.plugin, data);
        load (*b.plugin, other);
        a.plugin->setPresetFolder (temp.folder);
        b.plugin->setPresetFolder (temp.folder);
        CHECK (a.plugin->savePreset ("Pair", true) == SynthProcessor::SaveOutcome::saved);
        CHECK (b.plugin->loadPreset ("Pair"));
        a.prepare (48000.0);
        b.prepare (48000.0);
        std::vector<Midi> events { { 0, 0x90, 50, 100 } };
        for (int at = 1; at < 48000; at += 200 + make.pick (3000))
        {
            std::uint8_t d[3];
            make.midi (d);
            events.push_back ({ at, d[0], d[1], d[2] });
        }
        a.play (events, 48000, [] { return 256; });
        b.play (events, 48000, [] { return 256; });
        different += sameBits (a.left, b.left) && sameBits (a.right, b.right) ? 0 : 1;
        audible += peak (a.left, 0, a.left.size()) > 1.0e-3 ? 1 : 0;
    }
    std::printf ("  100 pairs, 1 s each (%d audible): %d differ\n", audible, different);
    CHECK (different == 0);
    CHECK (audible >= 60);
}

// ---------------------------------------------------------------- Q05

TEST_CASE (q05_each_row_of_the_loading_table)
{
    TempFolder temp;
    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    h.set ("l1_svf_cutoff", 1234.0f);
    plugin.addRoute (5, { ModSource::lfo1, ModDest::pan, ModSource::none });
    const auto start = soundOf (plugin);

    const auto refuses = [&] (const std::string& text, const char* what)
    {
        writeText (temp.file ("bad.polypreset"), text);
        const int messages = plugin.messageNumber();
        const bool loaded = plugin.loadPreset ("bad");
        const bool good = ! loaded && soundOf (plugin) == start && plugin.messageNumber() > messages
                          && plugin.loadMessage().isNotEmpty();
        if (! good) std::printf ("  not refused cleanly: %s (%s)\n", what, plugin.loadMessage().toRawUTF8());
        return good;
    };
    // Missing, and cannot be read (a folder of that name given as a file).
    CHECK (! plugin.loadPreset ("not there") && soundOf (plugin) == start);
    CHECK (plugin.loadMessage().contains ("missing"));
    temp.file ("folder.polypreset").createDirectory();
    CHECK (! plugin.loadPresetFile (temp.file ("folder.polypreset")) && soundOf (plugin) == start);
    temp.file ("folder.polypreset").deleteRecursively();

    const auto good = preset (p ("l1_svf_cutoff", "500"));
    CHECK (refuses ("", "empty"));
    CHECK (refuses (good.substr (0, good.size() - 30), "cut off"));
    CHECK (refuses ("just some words", "not XML"));
    CHECK (refuses ("<Other format=\"1\"/>", "other root"));
    CHECK (refuses ("<PolySynthState format=\"1\"><Parameters>" + p ("l1_svf_cutoff", "500") + "</Parameters></PolySynthState>",
                    "a saved session"));
    CHECK (refuses (preset (p ("l1_svf_cutoff", "500") + std::string (presets::maximumBytes, ' ')), "over the size limit"));
    std::string deep;
    for (int i = 0; i < 17; ++i) deep = "<a>" + deep + "</a>";
    CHECK (refuses (preset (p ("l1_svf_cutoff", "500") + deep), "nested more than 16"));
    CHECK (refuses (preset (p ("l1_svf_cutoff", "500") + "<!-- note -->"), "comment"));
    CHECK (refuses ("<!DOCTYPE PolySynthPreset [<!ENTITY a \"b\">]>" + good.substr (good.find ("<PolySynthPreset")), "declaration"));
    CHECK (refuses ("<PolySynthPreset format=\"1\"><Routes/></PolySynthPreset>", "no Parameters"));
    CHECK (refuses (preset (p ("someone_elses_id", "1")), "no known parameter"));
    CHECK (refuses (preset (p ("global_output_level", "-3")), "only an excluded parameter"));
    CHECK (refuses (preset (p ("l1_svf_cutoff", "500"), {}, "engine=\"1\""), "no format"));

    for (const char* attributes : { "format=\"5\" engine=\"1\"", "format=\"1\" engine=\"2\"", "format=\"99999999999\"" })
    {
        CHECK (refuses (preset (p ("l1_svf_cutoff", "500"), {}, attributes), attributes));
        CHECK (plugin.loadMessage().contains ("newer version"));
        // Save and Save as refuse to replace it, confirmed or not.
        const auto bytes = temp.file ("bad.polypreset").loadFileAsString();
        for (bool confirmed : { false, true })
            CHECK (plugin.savePreset ("BAD", confirmed) == SynthProcessor::SaveOutcome::failed);
        CHECK (temp.file ("bad.polypreset").loadFileAsString() == bytes);
    }
    // A damaged file may be replaced after the normal confirmation.
    writeText (temp.file ("bad.polypreset"), "rubbish");
    CHECK (plugin.savePreset ("bad", false) == SynthProcessor::SaveOutcome::needsConfirmation);
    CHECK (temp.file ("bad.polypreset").loadFileAsString() == "rubbish");
    CHECK (plugin.savePreset ("bad", true) == SynthProcessor::SaveOutcome::saved);
    CHECK (presets::readFile (temp.file ("bad.polypreset")).status == presets::Status::loaded);
}

TEST_CASE (q05_values_replaced_limited_and_ignored)
{
    const auto& table = params::table();
    const auto at = [&] (const presets::ReadResult& r, const char* id) { return r.values[static_cast<std::size_t> (indexOf (id))]; };
    const auto read = [] (const std::string& text) { return presets::read (text.data(), text.size()); };
    // A complete preset: no repairs.
    const std::string full = presets::toXmlText (defaultValues(), {}).toStdString();
    auto r = read (full);
    CHECK (r.status == presets::Status::loaded && r.repaired == 0);
    const auto with = [&] (const std::string& extraParameters, const std::string& routes = {})
    {
        std::string text = full;
        text.insert (text.find ("</Parameters>"), extraParameters);
        const auto empty = text.find ("<Routes/>");
        if (empty != std::string::npos)
            text.replace (empty, 9, "<Routes>" + routes + "</Routes>");
        return text;
    };
    // Missing parameter: its default, and counted. A format 1 file is not expected to
    // have the settings added after it, so those are not counted there.
    int inFormat1 = 0;
    for (std::size_t i = 0; i < table.size(); ++i)
        inFormat1 += i < static_cast<std::size_t> (params::numOriginalParameters) && params::isInPreset (table[i]) ? 1 : 0;
    constexpr int tubeControls = synth::numLayers * params::numTubeParameters;
    r = read (preset (p ("l1_svf_cutoff", "500"), {}, "format=\"4\" engine=\"1\""));
    CHECK (r.status == presets::Status::loaded && r.repaired == params::numPresetParameters - 1);
    // A format 3 file is not expected to have the tube controls that format 4 added, nor
    // a format 2 file the two pad controls of format 3.
    r = read (preset (p ("l1_svf_cutoff", "500"), {}, "format=\"3\" engine=\"1\""));
    CHECK (r.status == presets::Status::loaded && r.repaired == params::numPresetParameters - 1 - tubeControls);
    r = read (preset (p ("l1_svf_cutoff", "500"), {}, "format=\"2\" engine=\"1\""));
    CHECK (r.status == presets::Status::loaded && r.repaired == params::numPresetParameters - 1 - 2 - tubeControls);
    r = read (preset (p ("l1_svf_cutoff", "500")));
    CHECK (r.status == presets::Status::loaded && r.repaired == inFormat1 - 1);
    CHECK (at (r, "l1_osc1_level") == table[static_cast<std::size_t> (indexOf ("l1_osc1_level"))].defaultValue);
    CHECK (at (r, "l1_svf_cutoff") == 500.0f);
    // Unreadable, non-finite and unknown choice: default. The same item twice: the last counts.
    for (const char* text : { "abc", "", "nan", "inf", "1e999", "5,5" })
    {
        r = read (with (p ("l1_svf_cutoff", text)));
        CHECK (r.repaired == 1 && at (r, "l1_svf_cutoff") == 20000.0f);
    }
    r = read (with (p ("l1_osc1_wave", "squircle")));
    CHECK (r.repaired == 1 && at (r, "l1_osc1_wave") == 1.0f);
    r = read (with (p ("l1_svf_cutoff", "99999") + p ("l1_osc1_level", "-5")));
    CHECK (r.repaired == 2 && at (r, "l1_svf_cutoff") == 20000.0f && at (r, "l1_osc1_level") == 0.0f);
    r = read (with (p ("l1_svf_cutoff", "100") + p ("l1_svf_cutoff", "200")));
    CHECK (r.repaired == 0 && at (r, "l1_svf_cutoff") == 200.0f);
    // Ignored, with no message: unknown ID or element, and the excluded controls.
    r = read (with (p ("l9_nothing", "1") + "<Extra a=\"1\"/>" + p ("global_output_level", "-20")
                    + p ("global_limiter_ceiling", "-6") + p ("global_limiter_release", "50")
                    + p ("l1_pattern_on", "on") + p ("l2_pattern_type", "pump") + p ("l3_pattern_mix", "40")
                    + p ("l1_tracker_on", "on") + p ("l2_tracker_interval", "7") + p ("l3_tracker_wave", "square")));
    CHECK (r.repaired == 0);                                   // nor the pattern filter or tracker (gone in 1.3)
    CHECK (at (r, "global_output_level") == 0.0f);             // the limiter IDs (gone in 1.3) are unknown now
    // Routes with an unknown name or slot are skipped and counted.
    const std::string routes =
        "<Route layer=\"1\" slot=\"3\" source=\"lfo1\" dest=\"pan\" via=\"none\"/>"
        "<Route layer=\"1\" slot=\"65\" source=\"lfo1\" dest=\"pan\" via=\"none\"/>"
        "<Route layer=\"1\" slot=\"4\" source=\"lfo9\" dest=\"pan\" via=\"none\"/>"
        "<Route layer=\"4\" slot=\"4\" source=\"lfo1\" dest=\"pan\" via=\"none\"/>"
        "<Route layer=\"1\" slot=\"3\" source=\"lfo2\" dest=\"pan\" via=\"modwheel\"/>";
    r = read (with ({}, routes));
    CHECK (r.repaired == 3);
    CHECK ((r.routes[0][2] == RouteIdentity { ModSource::lfo2, ModDest::pan, ModSource::modWheel }));
    CHECK (! r.routes[0][3].isUsed());
    // A byte order mark is accepted.
    CHECK (read ("\xEF\xBB\xBF" + full).status == presets::Status::loaded);

    // Through the processor, a repair gives a message and ignored items give none.
    TempFolder temp;
    Host h;
    h.plugin->setPresetFolder (temp.folder);
    writeText (temp.file ("a.polypreset"), with (p ("l1_svf_cutoff", "99999")));
    CHECK (h.plugin->loadPreset ("a") && h.plugin->loadMessage().contains ("1 setting"));
    writeText (temp.file ("b.polypreset"), with (p ("l9_nothing", "1")));
    CHECK (h.plugin->loadPreset ("b") && h.plugin->loadMessage().isEmpty());
}

TEST_CASE (q05_ten_thousand_damaged_files)
{
    TempFolder temp;
    PatchMaker make (3006);
    Host h;
    h.plugin->setPresetFolder (temp.folder);
    std::mt19937 random (3006);
    const auto pick = [&random] (int n) { return static_cast<int> (random() % static_cast<unsigned> (n)); };
    const char* const pieces[] = { "<", ">", "\"", "/>", "</", "<!", "<?", "&", "&amp;", "&#0;", "<![CDATA[", "<!DOCTYPE x>",
                                   "<a>", "</a>", "value=\"1e39\"", "format=\"2\"", "id=\"\"", "\xff", "\xc0\xaf", " " };
    int loaded = 0, refused = 0, wrong = 0;
    std::vector<std::string> bases;
    for (int i = 0; i < 20; ++i)
    {
        const auto data = randomSession (make);
        bases.push_back (presets::toXmlText (data.values, data.routes).toStdString());
    }
    for (int n = 0; n < 10000; ++n)
    {
        std::string text = bases[static_cast<std::size_t> (pick (20))];
        if (n % 20 == 0)
        {
            text.assign (static_cast<std::size_t> (pick (3000)), ' ');
            for (auto& c : text) c = static_cast<char> (pick (256));
        }
        else
            for (int k = 0, changes = 1 + pick (6); k < changes && ! text.empty(); ++k)
            {
                const auto where = static_cast<std::size_t> (pick (static_cast<int> (text.size())));
                switch (pick (5))
                {
                    case 0:  text[where] = static_cast<char> (pick (256)); break;
                    case 1:  text.erase (where, static_cast<std::size_t> (1 + pick (80))); break;
                    case 2:  text.insert (where, pieces[pick (20)]); break;
                    case 3:  if (pick (4) == 0) text.resize (where); else text[where] = '0'; break;
                    default: text.insert (where, text.substr (static_cast<std::size_t> (pick (static_cast<int> (text.size()))), 60));
                }
            }
        writeText (temp.file ("fuzz.polypreset"), text);
        const auto before = soundOf (*h.plugin);
        const bool ok = h.plugin->loadPresetFile (temp.file ("fuzz.polypreset"));
        const auto after = soundOf (*h.plugin);
        if (ok)
        {
            ++loaded;
            const auto& table = params::table();
            for (std::size_t i = 0; i < table.size(); ++i)
                if (! std::isfinite (after.values[i]) || params::limit (table[i], after.values[i]) != after.values[i]
                    || (! params::isInPreset (table[i]) && after.values[i] != before.values[i]))
                    ++wrong;
        }
        else
        {
            ++refused;
            wrong += after == before && h.plugin->loadMessage().isNotEmpty() ? 0 : 1;
        }
        if (n % 500 == 0)
            h.process (256);                              // the audio side takes what was loaded
    }
    std::printf ("  10000 damaged files: %d loaded, %d refused, %d wrong results\n", loaded, refused, wrong);
    CHECK (wrong == 0);
    CHECK (loaded > 500);
    CHECK (refused > 500);
}

// ---------------------------------------------------------------- Q06

TEST_CASE (q06_a_failed_save_leaves_the_old_file_alone)
{
    TempFolder temp;
    Host h;
    h.plugin->setPresetFolder (temp.folder);
    CHECK (h.plugin->savePreset ("Keep", false) == SynthProcessor::SaveOutcome::saved);
    const auto original = temp.file ("Keep.polypreset").loadFileAsString();
    h.set ("l1_svf_cutoff", 300.0f);

    for (int step = 0; step < 4; ++step)
    {
        presets::WriteFaults faults;
        faults.create = step == 0;
        faults.writePartway = step == 1;
        faults.readBack = step == 2;
        faults.replace = step == 3;
        for (const char* name : { "Keep", "Fresh" })
        {
            const int messages = h.plugin->messageNumber();
            CHECK (h.plugin->savePreset (name, true, &faults) == SynthProcessor::SaveOutcome::failed);
            CHECK (h.plugin->messageNumber() > messages && h.plugin->loadMessage().startsWith ("Not saved"));
            CHECK (temp.file ("Keep.polypreset").loadFileAsString() == original);
            CHECK (temp.count() == 1);                     // no temporary file is left
            CHECK (h.plugin->presetName() == "Keep" && h.plugin->presetModified());
        }
    }
    // The target is a folder.
    temp.file ("Taken.polypreset").createDirectory();
    CHECK (h.plugin->savePreset ("Taken", true) == SynthProcessor::SaveOutcome::failed);
    CHECK (temp.file ("Taken.polypreset").isDirectory() && temp.count() == 2);
    CHECK (h.plugin->loadMessage().contains ("folder"));
    // The preset folder cannot be made: a file is in the way.
    h.plugin->setPresetFolder (temp.file ("Keep.polypreset").getChildFile ("below"));
    CHECK (h.plugin->savePreset ("Any", true) == SynthProcessor::SaveOutcome::failed);
    CHECK (temp.file ("Keep.polypreset").loadFileAsString() == original);
}

// ---------------------------------------------------------------- Q07

TEST_CASE (q07_names)
{
    const auto allowed = [] (const std::string& s) { return ui::presetNameProblem (s).empty(); };
    CHECK (allowed ("a"));
    CHECK (allowed ("  Warm pad 2  "));
    CHECK (allowed (std::string (64, 'x')));
    CHECK (allowed ("   " + std::string (64, 'x') + "   "));
    CHECK (allowed ("Bass \xc3\xa9\xc3\xb8 \xe2\x99\xaa"));
    CHECK (allowed ("CONSOLE") && allowed ("COM10") && allowed ("a.b") && allowed ("nul pad"));
    CHECK (! allowed (""));
    CHECK (! allowed ("    "));
    CHECK (! allowed (std::string (65, 'x')));
    for (const char c : std::string ("/\\:*?\"<>|"))
        CHECK (! allowed (std::string ("a") + c + "b"));
    CHECK (! allowed ("a\nb") && ! allowed ("a\tb") && ! allowed (std::string ("a\x7f")) && ! allowed ("a\xc2\x85" "b"));
    CHECK (! allowed (".hidden") && ! allowed ("end.") && ! allowed ("..") );
    for (const char* reserved : { "CON", "con", "PRN", "AUX", "nul", "COM1", "com9", "LPT1", "LPT9", "NUL.txt" })
        CHECK (! allowed (reserved));
    CHECK (! allowed ("\xff\xfe"));

    TempFolder temp;
    Host h;
    h.plugin->setPresetFolder (temp.folder);
    CHECK (h.plugin->savePreset ("../escape", true) == SynthProcessor::SaveOutcome::failed);
    CHECK (temp.count() == 0 && ! temp.folder.getSiblingFile ("escape.polypreset").exists());
    CHECK (h.plugin->savePreset ("  Trimmed  ", false) == SynthProcessor::SaveOutcome::saved);
    CHECK (temp.file ("Trimmed.polypreset").existsAsFile() && h.plugin->presetName() == "Trimmed");
    // Capitals only: the same preset.
    CHECK (h.plugin->savePreset ("TRIMMED", false) == SynthProcessor::SaveOutcome::needsConfirmation);
    CHECK (h.plugin->savePreset ("trimmed", true) == SynthProcessor::SaveOutcome::saved);
    CHECK (temp.count() == 1 && h.plugin->presetName() == "Trimmed");
}

TEST_CASE (q07_order_wrapping_and_skipping)
{
    TempFolder temp;
    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    CHECK (! plugin.stepPreset (1));                                    // empty folder
    CHECK (plugin.loadMessage().isNotEmpty());
    for (const char* name : { "cherry", "Pad 2", "apple", "Pad 10", "Banana" })
        CHECK (plugin.savePreset (name, false) == SynthProcessor::SaveOutcome::saved);
    writeText (temp.file (".hidden.polypreset"), "x");
    writeText (temp.file ("notes.txt"), "x");
    temp.file ("sub").createDirectory();
    writeText (temp.file ("sub").getChildFile ("deeper.polypreset"), "x");
    const auto listing = presets::list (temp.folder);
    CHECK (listing.names == juce::StringArray ({ "apple", "Banana", "cherry", "Pad 10", "Pad 2" }));
    CHECK (! listing.truncated);

    plugin.initPatch();
    CHECK (plugin.stepPreset (1) && plugin.presetName() == "apple");     // from Init
    CHECK (plugin.stepPreset (-1) && plugin.presetName() == "Pad 2");    // wraps back
    CHECK (plugin.stepPreset (1) && plugin.presetName() == "apple");     // wraps forward
    plugin.initPatch();
    CHECK (plugin.stepPreset (-1) && plugin.presetName() == "Pad 2");    // from Init
    // The current file is gone: continue from where its name would be.
    CHECK (plugin.loadPreset ("cherry"));
    temp.file ("cherry.polypreset").deleteFile();
    CHECK (plugin.stepPreset (1) && plugin.presetName() == "Pad 10");
    CHECK (plugin.savePreset ("cherry", false) == SynthProcessor::SaveOutcome::saved);
    temp.file ("cherry.polypreset").deleteFile();
    CHECK (plugin.stepPreset (-1) && plugin.presetName() == "Banana");

    // Bad and newer files are skipped, with their count.
    writeText (temp.file ("Cake.polypreset"), "rubbish");
    writeText (temp.file ("Date.polypreset"), preset (p ("l1_svf_cutoff", "500"), {}, "format=\"5\""));
    CHECK (plugin.stepPreset (1) && plugin.presetName() == "Pad 10");
    CHECK (plugin.loadMessage().contains ("Skipped 2"));
    // None can be loaded: nothing changes.
    TempFolder bad;
    plugin.setPresetFolder (bad.folder);
    writeText (bad.file ("a.polypreset"), "x");
    writeText (bad.file ("b.polypreset"), "y");
    const auto before = soundOf (plugin);
    CHECK (! plugin.stepPreset (1) && soundOf (plugin) == before && plugin.presetName() == "Pad 10");
    CHECK (plugin.loadMessage().contains ("None"));
}

TEST_CASE (q07_more_than_2000_files)
{
    TempFolder temp;
    const auto text = presets::toXmlText (defaultValues(), {});
    for (int i = 0; i < 2001; ++i)
        writeText (temp.file ("p" + juce::String (i).paddedLeft ('0', 4) + ".polypreset"), text.toStdString());
    const auto listing = presets::list (temp.folder);
    CHECK (listing.names.size() == 2000 && listing.truncated);
    CHECK (listing.names[0] == "p0000" && listing.names[1999] == "p1999");
    Host h;
    h.plugin->setPresetFolder (temp.folder);
    CHECK (h.plugin->stepPreset (-1) && h.plugin->presetName() == "p1999");
    // The one past the limit can still be loaded, and saving over it still finds it.
    CHECK (h.plugin->loadPreset ("p2000"));
    CHECK (h.plugin->savePreset ("P2000", false) == SynthProcessor::SaveOutcome::needsConfirmation);
}

// ---------------------------------------------------------------- Q19: .xml and .m1p as presets

namespace
{
    // A small hardware preset text with settings for synth 2 only.
    std::string hardwarePreset()
    {
        std::string text = "/p/version 14\n";
        const auto line = [&text] (const char* name, const char* value)
        { text += std::string ("/p/part/t/2/p/") + name + " " + value + "\n"; };
        line ("o1/po", "0.5");  line ("mix/o1/g", "0.6");  line ("e2/a", "0.62");  line ("e2/s", "0.53");
        return text;
    }
}

TEST_CASE (q19_the_three_preset_kinds_in_one_folder)
{
    TempFolder temp;
    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    // A complete preset under the .xml ending: it loads with nothing to report.
    auto complete = defaultValues();
    complete[static_cast<std::size_t> (indexOf ("l1_svf_cutoff"))] = 500.0f;
    const auto xmlText = presets::toXmlText (complete, {}).toStdString();
    writeText (temp.file ("Alpha.xml"), xmlText);
    writeText (temp.file ("Beta.M1P"), hardwarePreset());               // capitals in the ending
    writeText (temp.file ("Gamma.polypreset"), preset (p ("l1_svf_cutoff", "700")));
    writeText (temp.file ("Pad.polypreset"), preset (p ("l1_svf_cutoff", "800")));
    writeText (temp.file ("Pad.xml"), preset (p ("l1_svf_cutoff", "900")));
    writeText (temp.file ("pad.m1p"), hardwarePreset());
    writeText (temp.file ("readme.txt"), "x");
    writeText (temp.file (".xml"), "x");
    writeText (temp.file ("._Alpha.xml"), "x");

    const auto listing = presets::list (temp.folder);
    CHECK (listing.problem.isEmpty());
    CHECK (listing.names == juce::StringArray ({ "Alpha", "Beta", "Gamma", "Pad", "Pad (.xml)", "pad (.m1p)" }));
    for (int i = 0; i < listing.names.size(); ++i)
        CHECK (presets::find (listing, listing.names[i]) == i);

    const auto cutoff = [&] { return plugin.currentValues()[static_cast<std::size_t> (indexOf ("l1_svf_cutoff"))]; };
    CHECK (plugin.loadPreset ("Alpha") && std::abs (cutoff() - 500.0f) < 0.5f);
    CHECK (plugin.presetName() == "Alpha" && ! plugin.presetModified() && plugin.loadMessage().isEmpty());
    CHECK (plugin.loadPreset ("Pad") && std::abs (cutoff() - 800.0f) < 0.5f);          // .polypreset first
    CHECK (plugin.loadPreset ("Pad (.xml)") && std::abs (cutoff() - 900.0f) < 0.5f);
    CHECK (plugin.presetName() == "Pad");
    CHECK (plugin.loadPreset ("Beta", 2) && plugin.presetModified() && plugin.importSummary().contains ("synth 2"));
    CHECK (! plugin.importReport().empty());

    // Next walks every file once, even where two have the same preset name.
    plugin.initPatch();
    juce::StringArray visited;
    for (int i = 0; i < 7; ++i)
    {
        CHECK (plugin.stepPreset (1));
        visited.add (plugin.presetFile().getFileName());
    }
    CHECK (visited == juce::StringArray ({ "Alpha.xml", "Beta.M1P", "Gamma.polypreset", "Pad.polypreset", "Pad.xml",
                                           "pad.m1p", "Alpha.xml" }));
    for (int i = 0; i < 6; ++i)
    {
        CHECK (plugin.stepPreset (-1));
        CHECK (plugin.presetFile().getFileName() == visited[(6 - i - 1)]);
    }
    // A .m1p file with nothing for synth 1 is still reached, and the message says which synth.
    Host fresh;
    fresh.plugin->setPresetFolder (temp.folder);
    CHECK (fresh.plugin->loadPreset ("Alpha") && fresh.plugin->stepPreset (1));
    CHECK (fresh.plugin->presetName() == "Beta" && fresh.plugin->loadMessage().contains ("synth 2"));

    // Undo goes back to the file as well as the sound, so Next still carries on from it.
    CHECK (plugin.loadPreset ("Gamma") && plugin.loadPreset ("Pad (.xml)") && plugin.undo());
    CHECK (plugin.presetFile() == temp.file ("Gamma.polypreset"));
}

TEST_CASE (q19_saving_never_writes_over_xml_or_m1p_files)
{
    TempFolder temp;
    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    const auto xmlText = preset (p ("l1_svf_cutoff", "500"));
    writeText (temp.file ("Alpha.xml"), xmlText);
    writeText (temp.file ("Beta.m1p"), hardwarePreset());

    CHECK (plugin.loadPreset ("Alpha"));
    h.set ("l1_svf_cutoff", 4000.0f);
    CHECK (plugin.savePreset (plugin.presetName(), false) == SynthProcessor::SaveOutcome::saved);
    CHECK (temp.file ("Alpha.xml").loadFileAsString().toStdString() == xmlText);
    CHECK (temp.file ("Alpha.polypreset").existsAsFile() && plugin.presetFile() == temp.file ("Alpha.polypreset"));
    CHECK (plugin.loadMessage().contains ("was not changed"));

    CHECK (plugin.loadPreset ("Beta", 2));
    CHECK (plugin.savePreset (plugin.presetName(), false) == SynthProcessor::SaveOutcome::saved);
    CHECK (temp.file ("Beta.m1p").loadFileAsString().toStdString() == hardwarePreset());
    CHECK (temp.file ("Beta.polypreset").existsAsFile() && ! plugin.presetModified());
    // A typed ending is not doubled.
    CHECK (plugin.savePreset ("Typed.polypreset", false) == SynthProcessor::SaveOutcome::saved);
    CHECK (temp.file ("Typed.polypreset").existsAsFile() && plugin.presetName() == "Typed");
    CHECK (temp.count() == 5);
}

TEST_CASE (q19_bad_files_of_every_kind_change_nothing)
{
    TempFolder temp;
    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    h.set ("l1_svf_cutoff", 1234.0f);
    const auto start = soundOf (plugin);
    const auto undoBefore = plugin.undoName();

    struct Case { const char* name; std::string bytes; const char* says; };
    const std::vector<Case> cases = {
        { "empty.xml", "", "empty" },
        { "empty.m1p", "", "" },
        { "other.xml", "<?xml version=\"1.0\"?><plist><dict/></plist>", "another program" },
        { "state.xml", "<PolySynthState format=\"1\"/>", "project state" },
        { "binary.xml", std::string ("\x00\x01\x02", 3), "UTF-8" },
        { "binary.m1p", std::string ("\x00\x01\x02\xff", 4), "" },
        { "text.m1p", "just some words\n", "" },
        { "xmlasm1p.m1p", preset (p ("l1_svf_cutoff", "500")), "" },
        { "newer.xml", preset (p ("l1_svf_cutoff", "500"), {}, "format=\"99\""), "newer version" },
        { "large.xml", std::string (static_cast<std::size_t> (presets::maximumBytes) + 1, ' '), "larger than" },
        { "large.m1p", std::string (synth::m1p::maximumBytes + 1, ' '), "larger than" },
    };
    for (const auto& bad : cases)
    {
        writeText (temp.file (bad.name), bad.bytes);
        const int messages = plugin.messageNumber();
        const bool good = ! plugin.loadPresetFile (temp.file (bad.name), 2) && soundOf (plugin) == start
                          && plugin.undoName() == undoBefore && plugin.messageNumber() > messages
                          && plugin.loadMessage().contains ("Nothing was changed")
                          && plugin.loadMessage().contains (bad.says);
        if (! good) std::printf ("  %s: %s\n", bad.name, plugin.loadMessage().toRawUTF8());
        CHECK (good);
    }
    CHECK (! plugin.stepPreset (1) && soundOf (plugin) == start && plugin.loadMessage().contains ("None"));
    CHECK (presets::list (temp.folder).names.size() == static_cast<int> (cases.size()));

    // One good file among them is found from either direction.
    writeText (temp.file ("good.xml"), preset (p ("l1_svf_cutoff", "500")));
    CHECK (plugin.stepPreset (1) && plugin.presetName() == "good");
    plugin.initPatch();
    CHECK (plugin.stepPreset (-1) && plugin.presetName() == "good" && plugin.loadMessage().contains ("Skipped"));
}

TEST_CASE (q19_ten_thousand_damaged_hardware_files)
{
    std::mt19937 random (20261201);
    const std::string base = hardwarePreset();
    int loaded = 0, refused = 0, wrong = 0;
    for (int i = 0; i < 10000; ++i)
    {
        std::string text = base;
        const int edits = 1 + static_cast<int> (random() % 12);
        for (int e = 0; e < edits; ++e)
        {
            const std::size_t at = random() % (text.size() + 1);
            switch (random() % 4)
            {
                case 0:  text.insert (at, 1, static_cast<char> (random() % 256)); break;
                case 1:  if (at < text.size()) text[at] = static_cast<char> (random() % 256); break;
                case 2:  text.erase (at, 1 + random() % 40); break;
                default: text = text.substr (0, at); break;
            }
        }
        const auto r = presets::readM1pBytes (text.data(), text.size(), 1 + static_cast<int> (random() % 3));
        if (r.status == presets::Status::loaded)
        {
            ++loaded;
            for (std::size_t v = 0; v < r.values.size(); ++v)
            {
                const float position = params::toNormalised (params::table()[v], r.values[v]);
                if (! std::isfinite (r.values[v]) || position < -1.0e-6f || position > 1.000001f)
                    ++wrong;
            }
        }
        else
        {
            ++refused;
            if (r.reason.isEmpty()) ++wrong;
        }
    }
    std::printf ("  10000 damaged .m1p texts: %d loaded, %d refused, %d wrong results\n", loaded, refused, wrong);
    CHECK (wrong == 0 && loaded + refused == 10000 && loaded > 0 && refused > 0);
}

// ---------------------------------------------------------------- Q20: failures around the folder

TEST_CASE (q20_things_that_are_not_ordinary_files)
{
    TempFolder temp;
    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    const auto start = soundOf (plugin);
   #if ! JUCE_WINDOWS
    // Opening a pipe with no writer waits for ever: it must never be opened.
    for (const char* name : { "pipe.polypreset", "pipe.xml", "pipe.m1p" })
    {
        CHECK (mkfifo (temp.file (name).getFullPathName().toRawUTF8(), 0600) == 0);
        CHECK (! plugin.loadPresetFile (temp.file (name), 1) && soundOf (plugin) == start);
        CHECK (plugin.loadMessage().contains ("not an ordinary file"));
        CHECK (! plugin.importM1p (temp.file (name), 1) && soundOf (plugin) == start);
    }
    CHECK (! plugin.stepPreset (1) && soundOf (plugin) == start);
    CHECK (plugin.savePreset ("pipe", true) == SynthProcessor::SaveOutcome::failed);
    CHECK (plugin.loadMessage().startsWith ("Not saved"));
    for (const char* name : { "pipe.polypreset", "pipe.xml", "pipe.m1p" })
        temp.file (name).deleteFile();
    // A link that points nowhere.
    CHECK (symlink ("/nowhere/at/all", temp.file ("broken.xml").getFullPathName().toRawUTF8()) == 0);
    CHECK (! plugin.loadPresetFile (temp.file ("broken.xml")) && soundOf (plugin) == start);
    CHECK (! plugin.stepPreset (1) && soundOf (plugin) == start);
    temp.file ("broken.xml").deleteFile();
   #endif
    // A file where the preset folder should be.
    writeText (temp.file ("inTheWay"), "x");
    plugin.setPresetFolder (temp.file ("inTheWay"));
    CHECK (presets::list (plugin.presetFolder()).problem.contains ("file where"));
    CHECK (! plugin.stepPreset (1) && plugin.loadMessage().contains ("file where"));
    CHECK (! plugin.loadPreset ("anything") && soundOf (plugin) == start);
    // A folder that does not exist yet is simply empty, and saving makes it.
    plugin.setPresetFolder (temp.file ("later"));
    CHECK (presets::list (plugin.presetFolder()).problem.isEmpty());
    CHECK (plugin.savePreset ("first", false) == SynthProcessor::SaveOutcome::saved);
    CHECK (temp.file ("later").getChildFile ("first.polypreset").existsAsFile());
    // The folder disappears while a preset from it is in use.
    temp.file ("later").deleteRecursively();
    const auto kept = soundOf (plugin);
    CHECK (! plugin.stepPreset (1) && soundOf (plugin) == kept && plugin.presetName() == "first");
}

// ---------------------------------------------------------------- Q08

TEST_CASE (q08_init_from_random_sounds)
{
    PatchMaker make (3008);
    int wrong = 0;
    for (int trial = 0; trial < 100; ++trial)
    {
        Host h;
        load (*h.plugin, randomSession (make, 30));
        const auto before = sessionOf (*h.plugin);
        h.plugin->initPatch();
        const auto after = sessionOf (*h.plugin);
        const auto& table = params::table();
        for (std::size_t i = 0; i < table.size(); ++i)
            if (params::isInPreset (table[i]) && after.values[i] != table[i].defaultValue)
                ++wrong;
        wrong += after.routes == RouteTable {} ? 0 : 1;
        wrong += excludedUntouched (before, after) ? 0 : 1;
        wrong += h.plugin->presetName().isEmpty() && ! h.plugin->presetModified() ? 0 : 1;
    }
    std::printf ("  100 random sounds: %d wrong results\n", wrong);
    CHECK (wrong == 0);
}

// ---------------------------------------------------------------- Q11

TEST_CASE (q11_phase_2_sessions_keep_their_sound)
{
    const juce::File folder = juce::File (juce::String (SYNTH_FIXTURES)).getChildFile ("phase2");
    int different = 0, audioDifferent = 0, count = 0, notAtDefault = 0;
    const auto defaults = juce::parseXML (session::toXmlText (session::Data()));
    CHECK (defaults != nullptr);
    for (int n = 1; n <= 20; ++n)
    {
        const auto base = "phase2-" + juce::String (n).paddedLeft ('0', 2);
        juce::MemoryBlock bytes, audio;
        CHECK (folder.getChildFile (base + ".session").loadFileAsData (bytes));
        CHECK (folder.getChildFile (base + ".f32").loadFileAsData (audio));
        auto expected = folder.getChildFile (base + ".xml").loadFileAsString();
        if (bytes.isEmpty() || audio.getSize() != 2 * fixtures::length * sizeof (float))
            continue;
        ++count;
        Host h;
        h.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
        // The same settings. Left aside: the two Session attributes that Phase 3 adds, and
        // the settings added after format 1, which must all be at their defaults.
        auto text = session::toXmlText (sessionOf (*h.plugin));
        auto xml = juce::parseXML (text);
        CHECK (xml != nullptr);
        if (auto* settings = xml->getChildByName ("Session"))
        {
            settings->removeAttribute ("presetName");
            settings->removeAttribute ("presetModified");
        }
        const auto was = juce::parseXML (expected);
        CHECK (was != nullptr);
        if (was != nullptr)
            dropRetired (*was);
        different += was != nullptr && asFormat1 (*xml, *defaults, notAtDefault)
                                           == was->toString (juce::XmlElement::TextFormat().singleLine()) ? 0 : 1;
        fixtures::render (h);
        const auto* stored = static_cast<const float*> (audio.getData());
        audioDifferent += std::memcmp (h.left.data(), stored, fixtures::length * sizeof (float)) == 0
                          && std::memcmp (h.right.data(), stored + fixtures::length, fixtures::length * sizeof (float)) == 0 ? 0 : 1;
    }
    std::printf ("  %d Phase 2 sessions: %d with different settings", count, different);
   #ifdef SYNTH_COMPARE_FIXTURE_AUDIO
    std::printf (", %d with different audio\n", audioDifferent);
    CHECK (audioDifferent == 0);
   #else
    std::printf ("; audio comparison SKIPPED in this build (not the compiler and settings that recorded it)\n");
   #endif
    CHECK (count == 20);
    CHECK (different == 0);
    CHECK (notAtDefault == 0);
}

// ---------------------------------------------------------------- Q15

TEST_CASE (q15_preset_name_and_mark_survive_a_project)
{
    TempFolder temp;
    Host a;
    a.plugin->setPresetFolder (temp.folder);
    a.set ("l1_svf_cutoff", 800.0f);
    CHECK (a.plugin->savePreset ("Mine", false) == SynthProcessor::SaveOutcome::saved);
    const auto recall = [] (SynthProcessor& from, Host& into)
    {
        juce::MemoryBlock bytes;
        from.getStateInformation (bytes);
        into.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
    };
    {   // Unmodified, reopened without the preset file: the sound is the new comparison point.
        temp.file ("Mine.polypreset").deleteFile();
        Host b;
        b.plugin->editParameter (indexOf ("l1_svf_res"), 0.5f);
        CHECK (b.plugin->canUndo());
        recall (*a.plugin, b);
        CHECK (b.plugin->presetName() == "Mine" && ! b.plugin->presetModified());
        CHECK (! b.plugin->canUndo() && ! b.plugin->canRedo());        // history cleared
        CHECK (b.plugin->currentValues() == a.plugin->currentValues());
        const float was = b.param ("l1_svf_cutoff").getValue();
        b.set ("l1_svf_cutoff", 900.0f);
        CHECK (b.plugin->presetModified());
        b.position (indexOf ("l1_svf_cutoff"), was);
        CHECK (! b.plugin->presetModified());
        b.set ("global_output_level", -9.0f);                            // not part of a preset
        CHECK (! b.plugin->presetModified());
    }
    {   // Modified stays marked, whatever the value, until a load or a save.
        a.set ("l1_svf_cutoff", 900.0f);
        Host b;
        recall (*a.plugin, b);
        CHECK (b.plugin->presetName() == "Mine" && b.plugin->presetModified());
        b.set ("l1_svf_cutoff", 800.0f);
        CHECK (b.plugin->presetModified());
        b.plugin->setPresetFolder (temp.folder);
        CHECK (b.plugin->savePreset ("Mine", false) == SynthProcessor::SaveOutcome::saved && ! b.plugin->presetModified());
    }
    {   // A route change marks it too, and undoing it clears the mark.
        Host b;
        CHECK (! b.plugin->presetModified() && b.plugin->presetName().isEmpty());
        b.plugin->addRoute (0, { ModSource::lfo1, ModDest::pan, ModSource::none });
        CHECK (b.plugin->presetModified());
        b.plugin->undo();
        CHECK (! b.plugin->presetModified());
    }
    {   // A session from before Phase 3: Init, marked if the sound is not Init.
        for (bool changedSound : { false, true })
        {
            auto values = defaultValues();
            if (changedSound)
                values[static_cast<std::size_t> (indexOf ("l1_svf_cutoff"))] = 100.0f;
            juce::XmlElement root ("PolySynthState");
            root.setAttribute ("format", 1);
            root.setAttribute ("engine", 1);
            session::addSoundElements (root, values, {}, {}, false);
            root.createNewChildElement ("Session")->setAttribute ("voicePool", 8);
            juce::MemoryBlock bytes;
            juce::AudioProcessor::copyXmlToBinary (root, bytes);
            Host b;
            b.plugin->setPresetFolder (temp.folder);
            b.plugin->savePreset ("Other", true);
            b.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
            CHECK (b.plugin->presetName().isEmpty() && b.plugin->presetModified() == changedSound);
            CHECK (b.plugin->voicePool() == 8);
        }
    }
    {   // A newer engine number: treated as a newer format.
        juce::MemoryBlock bytes;
        a.plugin->getStateInformation (bytes);
        juce::String text = juce::String::fromUTF8 (static_cast<const char*> (bytes.getData()) + 8);
        CHECK (text.contains ("engine=\"1\""));
        const auto xml = juce::parseXML (text.replace ("engine=\"1\"", "engine=\"2\""));
        juce::MemoryBlock newer;
        juce::AudioProcessor::copyXmlToBinary (*xml, newer);
        Host b;
        const auto before = stateText (*b.plugin);
        b.plugin->setStateInformation (newer.getData(), static_cast<int> (newer.getSize()));
        CHECK (b.plugin->loadMessage().contains ("newer version"));
        juce::MemoryBlock kept;
        b.plugin->getStateInformation (kept);
        CHECK (kept == newer);                                          // handed back unchanged
        b.plugin->initPatch();
        CHECK (stateText (*b.plugin) != std::string (static_cast<const char*> (newer.getData()), newer.getSize()));
        CHECK (stateText (*b.plugin) == before);
    }
}

TEST_CASE (q15_what_the_host_is_told)
{
    TempFolder temp;
    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    h.set ("l1_svf_cutoff", 800.0f);
    h.set ("l1_ladder_res", 40.0f);
    plugin.savePreset ("Two", false);
    plugin.initPatch();
    Listener told;
    plugin.addListener (&told);
    const auto expect = [&] (const char* what, int values, int gestures, bool dirty)
    {
        const bool ok = told.values == values && told.gesturesBegun == gestures && told.gesturesEnded == gestures
                        && (told.projectChanged > 0) == dirty;
        if (! ok)
            std::printf ("  %s: %d values, %d and %d gestures, %d project messages\n",
                         what, told.values, told.gesturesBegun, told.gesturesEnded, told.projectChanged);
        CHECK (ok);
        told.clear();
    };
    plugin.loadPreset ("Two");                          expect ("preset load", 2, 0, true);
    plugin.initPatch();                                 expect ("Init", 2, 0, true);
    plugin.undo();                                      expect ("undo Init", 2, 0, true);
    plugin.redo();                                      expect ("redo Init", 2, 0, true);
    plugin.addRoute (0, { ModSource::lfo1, ModDest::pan, ModSource::none });
                                                        expect ("add route", 0, 0, true);
    plugin.editParameter (SynthProcessor::routeDepthParameter (0), 0.9f);  told.clear();
    plugin.changeRoute (0, { ModSource::lfo2, ModDest::pan, ModSource::none });
                                                        expect ("change route", 0, 0, true);
    plugin.removeRoute (0);                             expect ("remove route", 1, 1, true);
    plugin.undo();                                      expect ("undo remove", 1, 1, true);
    plugin.setVoicePool (8);                            expect ("voice pool", 0, 0, true);
    plugin.setVoicePool (8);                            expect ("same voice pool", 0, 0, false);
    plugin.setOfflineFourTimes (true);                  expect ("offline quality", 0, 0, true);
    plugin.savePreset ("Three", false);                 expect ("save", 0, 0, true);
    plugin.setScreenScale (1.5);                        expect ("window size", 0, 0, false);
    plugin.removeListener (&told);
}

// ---------------------------------------------------------------- M04

TEST_CASE (m04_import_undo_redo_save_reload)
{
    TempFolder temp;
    std::string text = "/p/version 14\n";
    const auto line = [&text] (const char* name, const char* value) { text += std::string ("/p/part/t/2/p/") + name + " " + value + "\n"; };
    line ("o1/po", "0.5");   line ("mix/o1/g", "0.6");  line ("mix/o1/plsbal", "0.9");  line ("fb/p", "70.5");
    line ("fb/r", "0.3");    line ("e2/a", "0.62");     line ("e2/s", "0.53");          line ("m/l1_p", "0.02");
    writeText (temp.file ("Lead.m1p"), text);

    Host h;
    auto& plugin = *h.plugin;
    plugin.setPresetFolder (temp.folder);
    h.set ("l1_svf_cutoff", 777.0f);
    h.set ("global_output_level", -7.0f);
    plugin.addRoute (9, { ModSource::velocity, ModDest::pan, ModSource::none });
    const auto before = soundOf (plugin);
    const juce::String nameBefore = plugin.presetName();

    // Refused files change nothing and add no undo step.
    const auto undoBefore = plugin.undoName();
    writeText (temp.file ("bad.m1p"), "not a preset\n");
    CHECK (! plugin.importM1p (temp.file ("bad.m1p"), 1));
    CHECK (! plugin.importM1p (temp.file ("missing.m1p"), 1));
    CHECK (! plugin.importM1p (temp.file ("Lead.m1p"), 1));          // nothing for synth 1
    writeText (temp.file ("big.m1p"), "/p/version 14\n" + std::string (synth::m1p::maximumBytes, ' '));
    CHECK (! plugin.importM1p (temp.file ("big.m1p"), 2));
    CHECK (soundOf (plugin) == before && plugin.undoName() == undoBefore);
    CHECK (plugin.loadMessage().contains ("Nothing was changed") && plugin.importReport().empty());

    CHECK (plugin.importM1p (temp.file ("Lead.m1p"), 2));
    const auto imported = soundOf (plugin);
    CHECK (! (imported == before));
    CHECK (plugin.presetName() == "Lead" && plugin.presetModified() && plugin.undoName() == "Import Lead");
    CHECK (plugin.importSummary().contains ("guessed") && ! plugin.importReport().empty());
    // Exactly what it was before the import.
    CHECK (plugin.currentValues()[static_cast<std::size_t> (indexOf ("global_output_level"))]
           == before.values[static_cast<std::size_t> (indexOf ("global_output_level"))]);
    CHECK (temp.file ("Lead.m1p").loadFileAsString().toStdString() == text);        // read only
    CHECK (! temp.file ("Lead.polypreset").exists());

    CHECK (plugin.undo());                                           // one step
    CHECK (soundOf (plugin) == before && plugin.presetName() == nameBefore);
    CHECK (plugin.redo());
    CHECK (soundOf (plugin) == imported && plugin.presetName() == "Lead" && plugin.presetModified());

    CHECK (plugin.savePreset (plugin.presetName(), false) == SynthProcessor::SaveOutcome::saved);
    CHECK (! plugin.presetModified());
    Host other;
    other.plugin->setPresetFolder (temp.folder);
    CHECK (other.plugin->loadPreset ("Lead"));
    CHECK (samePositions (other.plugin->currentValues(), imported.values, true) && routesOf (*other.plugin) == imported.routes);
    CHECK (! other.plugin->presetModified());
    other.prepare (48000.0);
    other.on (57);
    other.seconds (1.0);
    CHECK (peak (other.left, 0, other.left.size()) > 1.0e-3);
}

// ---------------------------------------------------------------- Format 1 presets kept for later

TEST_CASE (q11_format_1_presets_saved_by_phase_3_load_and_sound_the_same)
{
    const juce::File folder = juce::File (juce::String (SYNTH_FIXTURES)).getChildFile ("phase3");
    int textDifferent = 0, audioDifferent = 0, count = 0, notAtDefault = 0;
    const auto defaults = juce::parseXML (presets::toXmlText (defaultValues(), {}));
    CHECK (defaults != nullptr);
    for (int n = 1; n <= 20; ++n)
    {
        const auto base = "phase3-" + juce::String (n).paddedLeft ('0', 2);
        const auto file = folder.getChildFile (base + presets::extension);
        juce::MemoryBlock audio;
        if (! file.existsAsFile() || ! folder.getChildFile (base + ".f32").loadFileAsData (audio)
            || audio.getSize() != 2 * fixtures::length * sizeof (float))
            continue;
        ++count;
        Host h;
        CHECK (h.plugin->loadPresetFile (file));
        const auto now = juce::parseXML (presetText (*h.plugin));
        const auto was = juce::parseXML (file.loadFileAsString());
        CHECK (now != nullptr && was != nullptr);
        textDifferent += now != nullptr && was != nullptr
                         && asFormat1 (*now, *defaults, notAtDefault)
                                == was->toString (juce::XmlElement::TextFormat().singleLine()) ? 0 : 1;
        fixtures::render (h);
        const auto* stored = static_cast<const float*> (audio.getData());
        audioDifferent += std::memcmp (h.left.data(), stored, fixtures::length * sizeof (float)) == 0
                          && std::memcmp (h.right.data(), stored + fixtures::length, fixtures::length * sizeof (float)) == 0 ? 0 : 1;
    }
    std::printf ("  %d format 1 presets: %d with different text", count, textDifferent);
   #ifdef SYNTH_COMPARE_FIXTURE_AUDIO
    std::printf (", %d with different audio\n", audioDifferent);
    CHECK (audioDifferent == 0);
   #else
    std::printf ("; audio comparison SKIPPED in this build (not the compiler and settings that recorded it)\n");
   #endif
    CHECK (count == 20);
    CHECK (textDifferent == 0);
    CHECK (notAtDefault == 0);
}

namespace
{
    // Run by hand, once, to record the files above. Running it again replaces what they prove.
    int writeFixtures (const juce::File& folder)
    {
        folder.createDirectory();
        PatchMaker make (20261128);
        int made = 0;
        for (int tried = 0; made < 20 && tried < 2000; ++tried)
        {
            auto data = randomSession (make, 12);
            for (int r = 0; r < 4; ++r)
                data.routes[0][static_cast<std::size_t> (r)] = {
                    static_cast<ModSource> (1 + make.pick (numModSources - 1)),
                    static_cast<ModDest> (1 + make.pick (numModDests - 1)), ModSource::none };
            for (const char* id : { "l1_env1_delay", "l1_env1_hold" })
                data.values[static_cast<std::size_t> (indexOf (id))] = 0.0f;
            const auto text = [&data]
            {
                Host source;
                load (*source.plugin, data);
                return presetText (*source.plugin);
            }();
            const auto base = "phase3-" + juce::String (made + 1).paddedLeft ('0', 2);
            const auto file = folder.getChildFile (base + presets::extension);
            CHECK (presets::writeSafely (file, text).isEmpty());
            Host first, again;
            CHECK (first.plugin->loadPresetFile (file));
            CHECK (again.plugin->loadPresetFile (file));
            fixtures::render (first);
            fixtures::render (again);
            float peak = 0.0f;
            for (float v : first.left) peak = std::max (peak, std::abs (v));
            if (peak < 0.01f)
            {
                file.deleteFile();                                  // too quiet to prove anything
                continue;
            }
            if (! sameBits (first.left, again.left) || ! sameBits (first.right, again.right))
                return 1;
            std::ofstream audio (folder.getChildFile (base + ".f32").getFullPathName().toStdString(), std::ios::binary);
            audio.write (reinterpret_cast<const char*> (first.left.data()),
                         static_cast<std::streamsize> (first.left.size() * sizeof (float)));
            audio.write (reinterpret_cast<const char*> (first.right.data()),
                         static_cast<std::streamsize> (first.right.size() * sizeof (float)));
            std::printf ("%s peak %.3f routes %d\n", base.toRawUTF8(), peak, first.plugin->routeCount());
            ++made;
        }
        return made == 20 && testing_::failures() == 0 ? 0 : 1;
    }
}

namespace
{
    // A 64-bit FNV-1a fingerprint of rendered audio: any changed bit changes it.
    juce::String fingerprint (const Host& h)
    {
        std::uint64_t hash = 1469598103934665603ull;
        for (const auto* channel : { &h.left, &h.right })
            for (const float v : *channel)
            {
                std::uint32_t bits = 0;
                std::memcpy (&bits, &v, sizeof (bits));
                for (int b = 0; b < 4; ++b)
                    hash = (hash ^ ((bits >> (8 * b)) & 0xffu)) * 1099511628211ull;
            }
        return juce::String::toHexString (static_cast<juce::int64> (hash));
    }

    // Run by hand, ONCE, with the Phase 21 build: 20 projects and 20 presets in format 2,
    // their settings as text and a fingerprint of how each sounds.
    int writePhase21Fixtures (const juce::File& folder)
    {
        folder.createDirectory();
        PatchMaker make (20261127);
        juce::String sums;
        int made = 0;
        for (int tried = 0; made < 20 && tried < 4000; ++tried)
        {
            auto data = randomSession (make, 16);
            data.screenScale = 1.0;
            for (const char* id : { "l1_env1_delay", "l1_env1_hold" })
                data.values[static_cast<std::size_t> (indexOf (id))] = 0.0f;
            Host source;
            load (*source.plugin, data);
            juce::MemoryBlock bytes;
            source.plugin->getStateInformation (bytes);
            const auto text = presetText (*source.plugin);

            const auto base = "phase21-" + juce::String (made + 1).paddedLeft ('0', 2);
            const auto presetFile = folder.getChildFile (base + presets::extension);
            CHECK (presets::writeSafely (presetFile, text).isEmpty());
            Host project, again, preset;
            project.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
            again.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
            CHECK (preset.plugin->loadPresetFile (presetFile));
            const auto settings = session::toXmlText (sessionOf (*project.plugin));
            fixtures::render (project);
            fixtures::render (again);
            fixtures::render (preset);
            float peak = 0.0f;
            for (const auto* channel : { &project.left, &preset.left })
                for (float v : *channel) peak = std::max (peak, std::abs (v));
            if (peak < 0.01f || fingerprint (project) != fingerprint (again))
            {
                presetFile.deleteFile();                              // too quiet to prove anything
                continue;
            }
            CHECK (folder.getChildFile (base + ".session").replaceWithData (bytes.getData(), bytes.getSize()));
            CHECK (folder.getChildFile (base + ".xml").replaceWithText (settings, false, false, "\n"));
            sums << base << " " << fingerprint (project) << " " << fingerprint (preset) << "\n";
            std::printf ("%s peak %.3f\n", base.toRawUTF8(), peak);
            ++made;
        }
        CHECK (folder.getChildFile ("audio.txt").replaceWithText (sums, false, false, "\n"));
        return made == 20 && testing_::failures() == 0 ? 0 : 1;
    }

    // Run by hand, ONCE, with the Phase 24 build (before the tube stage): 20 projects and
    // 20 presets in format 3, with random pad positions and, in every second one, two
    // controller mappings.
    int writePhase24Fixtures (const juce::File& folder)
    {
        folder.createDirectory();
        PatchMaker make (20261127241ull);
        juce::String sums;
        int made = 0;
        for (int tried = 0; made < 20 && tried < 4000; ++tried)
        {
            auto data = randomSession (make, 16);
            data.screenScale = 1.0;
            for (const char* id : { "l1_env1_delay", "l1_env1_hold" })
                data.values[static_cast<std::size_t> (indexOf (id))] = 0.0f;
            if (made % 2 == 1)
            {
                data.controls.add ({ 1, 74, indexOf ("l1_ladder_cutoff") });
                data.controls.add ({ 2, 71, indexOf ("global_xy_x") });
            }
            Host source;
            load (*source.plugin, data);
            juce::MemoryBlock bytes;
            source.plugin->getStateInformation (bytes);
            const auto text = presetText (*source.plugin);

            const auto base = "phase24-" + juce::String (made + 1).paddedLeft ('0', 2);
            const auto presetFile = folder.getChildFile (base + presets::extension);
            CHECK (presets::writeSafely (presetFile, text).isEmpty());
            Host project, again, preset;
            project.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
            again.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
            CHECK (preset.plugin->loadPresetFile (presetFile));
            const auto settings = session::toXmlText (sessionOf (*project.plugin));
            fixtures::render (project);
            fixtures::render (again);
            fixtures::render (preset);
            float peak = 0.0f;
            for (const auto* channel : { &project.left, &preset.left })
                for (float v : *channel) peak = std::max (peak, std::abs (v));
            if (peak < 0.01f || fingerprint (project) != fingerprint (again))
            {
                presetFile.deleteFile();                              // too quiet to prove anything
                continue;
            }
            CHECK (folder.getChildFile (base + ".session").replaceWithData (bytes.getData(), bytes.getSize()));
            CHECK (folder.getChildFile (base + ".xml").replaceWithText (settings, false, false, "\n"));
            sums << base << " " << fingerprint (project) << " " << fingerprint (preset) << "\n";
            std::printf ("%s peak %.3f mappings %d\n", base.toRawUTF8(), peak, project.plugin->controllerMappings().count);
            ++made;
        }
        CHECK (folder.getChildFile ("audio.txt").replaceWithText (sums, false, false, "\n"));
        return made == 20 && testing_::failures() == 0 ? 0 : 1;
    }
}

// ---------------------------------------------------------------- M21

namespace
{
    // What is written now, turned back into an older format: the number, and without the
    // controls that later formats added, which must be at their defaults.
    juce::String asOlderFormat (const juce::String& text, int older, int& notAtDefault)
    {
        const auto xml = juce::parseXML (text);
        if (xml == nullptr || xml->getStringAttribute ("format") != "4")
            return "not format 4";
        xml->setAttribute ("format", older);
        auto* list = xml->getChildByName ("Parameters");
        std::vector<std::pair<juce::String, juce::String>> added;
        if (older < 3)
            added = { { "global_xy_x", "0" }, { "global_xy_y", "0" } };
        for (const char* layer : { "l1_tube_", "l2_tube_", "l3_tube_" })
        {
            added.push_back ({ juce::String (layer) + "type", "off" });
            added.push_back ({ juce::String (layer) + "saturation", "100" });
            added.push_back ({ juce::String (layer) + "warmth", "0" });
            added.push_back ({ juce::String (layer) + "colour", "0" });
        }
        // The output multiband (version 5) is in no older file: it must be at its defaults.
        if (list != nullptr)
            for (int i = list->getNumChildElements(); --i >= 0;)
            {
                auto* entry = list->getChildElement (i);
                const auto id = entry->getStringAttribute ("id");
                if (! id.startsWith ("global_mb_"))
                    continue;
                const auto& info = params::table()[static_cast<std::size_t> (params::indexOf (id.toStdString()))];
                const auto value = entry->getStringAttribute ("value");
                const bool atDefault = info.isChoice()
                    ? value == info.choices[static_cast<std::size_t> (info.defaultValue)].stored
                    : std::abs (value.getDoubleValue() - info.defaultValue) <= 1.0e-6 * std::max (1.0, std::abs (static_cast<double> (info.defaultValue)));
                notAtDefault += atDefault ? 0 : 1;
                list->removeChildElement (entry, true);
            }
        std::size_t removed = 0;
        for (const auto& [id, value] : added)
            if (auto* found = list != nullptr ? list->getChildByAttribute ("id", id) : nullptr)
            {
                notAtDefault += found->getStringAttribute ("value") == value ? 0 : 1;
                list->removeChildElement (found, true);
                ++removed;
            }
        if (removed != added.size() || (older < 3 && xml->getChildByName ("Controllers") != nullptr))
            return "unexpected contents";
        return xml->toString (juce::XmlElement::TextFormat().singleLine());
    }

    // Projects and presets recorded by an earlier build: the same settings, no repairs,
    // and the same audio, bit for bit.
    void olderFilesKeepTheirSound (const char* folderName, int older, bool withMappings)
    {
        const juce::File folder = juce::File (juce::String (SYNTH_FIXTURES)).getChildFile (folderName);
        juce::StringArray lines;
        lines.addLines (folder.getChildFile ("audio.txt").loadFileAsString());
        lines.removeEmptyStrings();
        const auto tidy = [] (const juce::String& text) -> juce::String
        {
            const auto xml = juce::parseXML (text);
            return xml != nullptr ? xml->toString (juce::XmlElement::TextFormat().singleLine()) : juce::String ("unreadable");
        };

        int count = 0, projectText = 0, presetTextDifferent = 0, projectAudio = 0, presetAudio = 0;
        int notAtDefault = 0, mapped = 0, messages = 0;
        for (const auto& line : lines)
        {
            juce::StringArray parts;
            parts.addTokens (line, " ", {});
            if (parts.size() != 3)
                continue;
            juce::MemoryBlock bytes;
            const auto presetFile = folder.getChildFile (parts[0] + presets::extension);
            if (! folder.getChildFile (parts[0] + ".session").loadFileAsData (bytes) || ! presetFile.existsAsFile())
                continue;
            ++count;
            Host project, preset;
            project.plugin->setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
            CHECK (project.plugin->loadMessage().isEmpty());
            const int mappings = project.plugin->controllerMappings().count;
            if (! withMappings)
                CHECK (mappings == 0);
            mapped += mappings;
            CHECK (preset.plugin->loadPresetFile (presetFile));
            messages += preset.plugin->loadMessage().containsIgnoreCase ("repair") ? 1 : 0;
            CHECK (presets::readFile (presetFile, 1).repaired == 0);
            projectText += asOlderFormat (session::toXmlText (sessionOf (*project.plugin)), older, notAtDefault)
                               == withoutRetired (tidy (folder.getChildFile (parts[0] + ".xml").loadFileAsString())) ? 0 : 1;
            presetTextDifferent += asOlderFormat (presetText (*preset.plugin), older, notAtDefault)
                                       == withoutRetired (tidy (presetFile.loadFileAsString())) ? 0 : 1;
            fixtures::render (project);
            fixtures::render (preset);
            projectAudio += fingerprint (project) == parts[1] ? 0 : 1;
            presetAudio += fingerprint (preset) == parts[2] ? 0 : 1;
        }
        std::printf ("  %d projects and presets from %s: %d projects and %d presets with different settings", count,
                     folderName, projectText, presetTextDifferent);
       #ifdef SYNTH_COMPARE_FIXTURE_AUDIO
        std::printf (", %d projects and %d presets with different audio\n", projectAudio, presetAudio);
        CHECK (projectAudio == 0);
        CHECK (presetAudio == 0);
       #else
        std::printf ("; audio comparison SKIPPED in this build (not the compiler and settings that recorded it)\n");
       #endif
        CHECK (count == 20);
        CHECK (projectText == 0);
        CHECK (presetTextDifferent == 0);
        CHECK (notAtDefault == 0);
        CHECK (messages == 0);
        CHECK (! withMappings || mapped == 20);
    }
}

TEST_CASE (m21_format_2_projects_and_presets_from_phase_21_keep_their_sound)
{
    olderFilesKeepTheirSound ("phase21", 2, false);
}

TEST_CASE (m24_format_3_projects_and_presets_from_phase_24_keep_their_sound)
{
    olderFilesKeepTheirSound ("phase24", 3, true);
}

int main (int argc, char** argv)
{
    if (argc == 3 && std::string (argv[1]) == "--write-fixtures-phase24")
    {
        const juce::ScopedJuceInitialiser_GUI juceInit;
        return writePhase24Fixtures (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2])));
    }
    if (argc == 3 && std::string (argv[1]) == "--write-fixtures-phase21")
    {
        const juce::ScopedJuceInitialiser_GUI juceInit;
        return writePhase21Fixtures (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2])));
    }
    if (argc == 3 && std::string (argv[1]) == "--write-fixtures")
        return writeFixtures (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2])));
    return testing_::runAll();
}
