// Phase 2 saved sessions: P05 (T07 part 1), P06 and P07. Run P06 also with AddressSanitizer
// and UndefinedBehaviorSanitizer, and P07 with ThreadSanitizer (docs/BUILD_AND_TEST.md).
//
//   state_tests            all three
//   state_tests load       only P07 (for the ThreadSanitizer build)
//   state_tests files      all but P07
#include "PluginRig.h"
#include "TestHarness.h"

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>

using namespace testutil;
using namespace synth;

namespace
{
    juce::MemoryBlock save (SynthProcessor& p)
    {
        juce::MemoryBlock b;
        p.getStateInformation (b);
        return b;
    }

    std::string textOf (const juce::MemoryBlock& b)
    {
        if (b.getSize() < 9) return {};
        return std::string (static_cast<const char*> (b.getData()) + 8, b.getSize() - 9);
    }

    // Puts any text into the binary wrapper, with a correct length.
    juce::MemoryBlock wrap (const std::string& text)
    {
        juce::MemoryBlock b;
        juce::MemoryOutputStream out (b, false);
        out.writeInt (0x21324356);
        out.writeInt (static_cast<int> (text.size()));
        out.write (text.data(), text.size());
        out.writeByte (0);
        out.flush();
        return b;
    }

    void give (SynthProcessor& p, const juce::MemoryBlock& b)
    {
        // An exact-sized heap copy, so that AddressSanitizer sees any read past the end.
        std::vector<char> exact (static_cast<const char*> (b.getData()),
                                 static_cast<const char*> (b.getData()) + b.getSize());
        p.setStateInformation (exact.empty() ? nullptr : exact.data(), static_cast<int> (exact.size()));
    }

    std::string replaced (std::string s, const std::string& from, const std::string& to)
    {
        const auto at = s.find (from);
        if (at == std::string::npos) { std::printf ("not found: %s\n", from.c_str()); std::abort(); }
        return s.replace (at, from.size(), to);
    }

    // The text of one parameter's value, replaced.
    std::string withValue (const std::string& xml, const std::string& id, const std::string& value)
    {
        const std::string start = "<P id=\"" + id + "\" value=\"";
        const auto at = xml.find (start);
        if (at == std::string::npos) { std::printf ("no parameter %s\n", id.c_str()); std::abort(); }
        const auto from = at + start.size();
        std::string s = xml;
        return s.replace (from, s.find ('"', from) - from, value);
    }

    bool everythingInRange (const SynthProcessor& p)
    {
        const auto d = p.currentSession();
        for (std::size_t i = 0; i < d.values.size(); ++i)
        {
            const auto& info = params::table()[i];
            const float v = d.values[i];
            if (! std::isfinite (v) || v < info.minimum || v > info.maximum || params::limit (info, v) != v)
                return false;
        }
        for (const auto& layer : d.routes)
            for (const auto& r : layer)
            {
                const int s = static_cast<int> (r.source), t = static_cast<int> (r.dest), via = static_cast<int> (r.via);
                if (s < 0 || s >= numModSources || t < 0 || t >= numModDests || via < 0 || via >= numModSources)
                    return false;
            }
        return (d.voicePool == 8 || d.voicePool == 16 || d.voicePool == 32)
               && d.screenScale >= 0.75 && d.screenScale <= 2.0;
    }

    bool sameSession (const session::Data& a, const session::Data& b)
    {
        return a.values == b.values && a.routes == b.routes && a.sound == b.sound && a.voicePool == b.voicePool
               && a.offlineFourTimes == b.offlineFourTimes && a.screenScale == b.screenScale;
    }

    // A processor holding a session that is not the default, to see whether it changes.
    std::unique_ptr<SynthProcessor> loadedProcessor (std::uint64_t seed = 99)
    {
        PatchMaker make (seed);
        auto p = std::make_unique<SynthProcessor>();
        load (*p, randomSession (make));
        return p;
    }

    float valueOf (const SynthProcessor& p, const std::string& id)
    {
        return p.currentValues()[static_cast<std::size_t> (indexOf (id))];
    }
    float defaultOf (const std::string& id)
    {
        return params::table()[static_cast<std::size_t> (indexOf (id))].defaultValue;
    }
}

TEST_CASE (p05_one_thousand_sessions_survive_save_load_and_save)
{
    PatchMaker make (5);
    int textDiffers = 0, positionOff = 0, settingsDiffer = 0, notAsGiven = 0, audioDiffers = 0, audible = 0;
    double worstPosition = 0.0;
    long routes = 0;
    for (int n = 0; n < 1000; ++n)
    {
        auto data = randomSession (make, 64);
        SynthProcessor a;
        load (a, data);
        notAsGiven += sameSession (a.currentSession(), data) ? 0 : 1;
        // Then move controls the way a host does, by position, including very small ones.
        for (int i = 0; i < params::count; ++i)
            if (make.chance (50))
                a.parameter (i).setValueNotifyingHost (make.chance (10) ? make.between (0.0f, 0.004f)
                                                                        : make.between (0.0f, 1.0f));
        // In the sessions that are also compared by ear, the controls that can silence
        // everything are usually put back, so that there is sound to compare.
        if (n % 10 == 0)
        {
            auto sounding = soundingPositions();
            sounding.insert (sounding.end(), { { "l1_env1_delay", 0.0f }, { "l1_env1_hold", 0.0f },
                                               { "l1_env1_attack", 0.01f } });
            for (const auto& [id, value] : sounding)
                if (make.chance (90))
                {
                    auto& control = a.parameter (indexOf (id));
                    control.setValueNotifyingHost (params::toNormalised (control.details(), value));
                }
        }
        const auto first = save (a);
        SynthProcessor b;
        give (b, first);
        const auto second = save (b);
        textDiffers += textOf (first) == textOf (second) && ! textOf (first).empty() ? 0 : 1;
        for (int i = 0; i < params::count; ++i)
        {
            const double off = std::abs (static_cast<double> (a.parameter (i).getValue()) - b.parameter (i).getValue());
            worstPosition = std::max (worstPosition, off);
            positionOff += off <= 1.0e-6 ? 0 : 1;
        }
        const auto da = a.currentSession(), db = b.currentSession();
        settingsDiffer += sameSession (da, db) && b.loadMessage().isEmpty() ? 0 : 1;
        for (const auto& layer : da.routes)
            for (const auto& r : layer)
                routes += r.isUsed() ? 1 : 0;

        if (n % 10 == 0)                                       // 100 pairs, one second of audio each
        {
            const auto play = [] (SynthProcessor& p)
            {
                p.setRateAndBufferSizeDetails (48000.0, 512);
                p.prepareToPlay (48000.0, 512);
                std::vector<float> out;
                for (int block = 0; block < 94; ++block)
                {
                    juce::AudioBuffer<float> audio (2, 512);
                    juce::MidiBuffer midi;
                    if (block == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 45, (juce::uint8) 110), 0);
                    if (block == 10) midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 70), 100);
                    if (block == 60) midi.addEvent (juce::MidiMessage::noteOff (1, 45), 7);
                    p.processBlock (audio, midi);
                    for (int c = 0; c < 2; ++c)
                        out.insert (out.end(), audio.getReadPointer (c), audio.getReadPointer (c) + 512);
                }
                return out;
            };
            const auto outA = play (a), outB = play (b);
            audioDiffers += sameBits (outA, outB) ? 0 : 1;
            audible += peak (outA, 0, outA.size()) > 1.0e-4 ? 1 : 0;
        }
    }
    std::printf ("  1000 sessions (%ld routes): %d differ from what was loaded, %d XML texts differ, "
                 "%d positions off by more than 1e-6 (worst %.2g), %d sessions differ\n",
                 routes, notAsGiven, textDiffers, positionOff, worstPosition, settingsDiffer);
    std::printf ("  100 audio pairs (%d audible): %d differ\n", audible, audioDiffers);
    CHECK (notAsGiven == 0);
    CHECK (textDiffers == 0);
    CHECK (positionOff == 0);
    CHECK (settingsDiffer == 0);
    CHECK (audioDiffers == 0);
    CHECK (audible >= 50);
}

// ---------------------------------------------------------------- P06: the loading table

namespace
{
    void expectRejected (const juce::MemoryBlock& bad, const char* what)
    {
        auto p = loadedProcessor();
        const auto before = save (*p);
        give (*p, bad);
        const bool ok = save (*p) == before && p->loadMessage().startsWith ("Could not load");
        if (! ok) std::printf ("  not rejected cleanly: %s\n", what);
        CHECK (ok);
    }
}

TEST_CASE (p06_row_empty_cut_off_foreign_or_too_large_changes_nothing)
{
    const auto good = save (*loadedProcessor (7));
    const std::string xml = textOf (good);

    expectRejected ({}, "empty");
    {
        auto p = loadedProcessor();
        const auto before = save (*p);
        p->setStateInformation (nullptr, 100);
        p->setStateInformation (good.getData(), -1);
        p->setStateInformation (good.getData(), 0);
        CHECK (save (*p) == before);
        CHECK (p->loadMessage().isNotEmpty());
    }
    // Every possible cut of a real session. The last byte is the closing zero, which the
    // reader does not need, so the longest cut that must fail is two bytes short.
    int accepted = 0;
    for (std::size_t n = 0; n + 1 < good.getSize(); ++n)
    {
        SynthProcessor p;
        const auto before = p.currentValues();
        juce::MemoryBlock cut (good.getData(), n);
        give (p, cut);
        accepted += p.currentValues() == before && p.loadMessage().isNotEmpty() ? 0 : 1;
    }
    std::printf ("  %zu cut-off lengths: %d accepted or changed something\n", good.getSize() - 1, accepted);
    CHECK (accepted == 0);
    for (std::size_t n : { xml.size() / 3, xml.size() / 2, xml.size() - 1, xml.size() - 17 })
        expectRejected (wrap (xml.substr (0, n)), "cut text with a matching length");

    expectRejected (juce::MemoryBlock (xml.data(), xml.size()), "no wrapper");
    expectRejected (wrap ("<Other format=\"1\"/>"), "another root");
    expectRejected (wrap ("hello"), "not XML");
    expectRejected (wrap ("<PolySynthState/>"), "no format");
    expectRejected (wrap ("<PolySynthState format=\"one\"/>"), "format is text");
    expectRejected (wrap ("<PolySynthState format=\"0\"/>"), "format zero");
    expectRejected (wrap ("<PolySynthState format=\"-2\"/>"), "negative format");
    expectRejected (wrap ("<!DOCTYPE x [<!ENTITY a \"1\">]><PolySynthState format=\"1\">&a;</PolySynthState>"), "DTD");
    expectRejected (wrap ("<PolySynthState format=\"1\"><!-- x --></PolySynthState>"), "comment");
    std::string deep = "<PolySynthState format=\"1\">";
    for (int i = 0; i < 50000; ++i) deep += "<a>";
    for (int i = 0; i < 50000; ++i) deep += "</a>";
    expectRejected (wrap (deep + "</PolySynthState>"), "50,000 levels deep");

    // The case above would be refused even without a depth limit, because it holds no
    // settings. These two are complete sessions with one extra branch, so only the limit
    // (16 elements, root included) can tell them apart.
    const auto withBranch = [&xml] (int levels)
    {
        std::string branch;
        for (int i = 0; i < levels; ++i) branch += "<x>";
        for (int i = 0; i < levels; ++i) branch += "</x>";
        return replaced (xml, "</PolySynthState>", branch + "</PolySynthState>");
    };
    expectRejected (wrap (withBranch (16)), "a complete session nested one level too deep");
    {
        SynthProcessor p;
        give (p, wrap (withBranch (15)));
        CHECK (p.loadMessage().isEmpty());
        CHECK (textOf (save (p)) == xml);
    }
    std::string open = "<PolySynthState format=\"1\">";
    for (int i = 0; i < 200000; ++i) open += "<a>";
    expectRejected (wrap (open), "200,000 unclosed tags");
    expectRejected (wrap (std::string ("<PolySynthState format=\"1\">\xff\xfe</PolySynthState>")), "bad UTF-8");
    expectRejected (wrap (std::string ("<PolySynthState format=\"1\">\0</PolySynthState>", 45)), "a zero byte");
    const std::string big = replaced (xml, "<PolySynthState ", "<PolySynthState pad=\""
                                      + std::string (session::maximumBytes, 'x') + "\" ");
    expectRejected (wrap (big), "over the size limit");
    auto longHeader = good;
    static_cast<juce::uint8*> (longHeader.getData())[6] = 0x7f;       // claims a huge length
    expectRejected (longHeader, "a length longer than the data");
}

TEST_CASE (p06_row_newer_format_is_kept_and_saved_back_until_a_control_changes)
{
    const std::string xml = textOf (save (*loadedProcessor (8)));
    const auto newer = wrap (replaced (replaced (xml, "format=\"4\"", "format=\"5\""), "<Parameters>",
                                       "<Future thing=\"1\"/><Parameters>"));
    auto p = loadedProcessor();
    const auto before = p->currentSession();
    give (*p, newer);
    CHECK (sameSession (p->currentSession(), before));
    CHECK (p->loadMessage().contains ("newer version"));
    CHECK (save (*p) == newer);
    CHECK (save (*p) == newer);

    // A host writing back what it read is not a change; nor is the window size.
    for (int i = 0; i < params::count; ++i)
        p->parameter (i).setValueNotifyingHost (p->parameter (i).getValue());
    p->setScreenScale (1.5);
    p->setVoicePool (p->voicePool());
    CHECK (save (*p) == newer);

    // Damaged data afterwards changes nothing, so the kept bytes stay.
    give (*p, wrap ("junk"));
    CHECK (save (*p) == newer);

    give (*p, newer);
    auto& cutoff = p->parameter (indexOf ("l1_svf_cutoff"));
    const float old = cutoff.getValue();
    cutoff.setValueNotifyingHost (old < 0.5f ? 0.75f : 0.25f);
    CHECK (textOf (save (*p)).find ("format=\"4\"") != std::string::npos);
    cutoff.setValueNotifyingHost (old);                              // changing back does not bring them back
    CHECK (save (*p) != newer);

    give (*p, newer);
    p->setVoicePool (p->voicePool() == 8 ? 16 : 8);
    CHECK (save (*p) != newer);
    give (*p, newer);
    p->setOfflineFourTimes (! p->offlineFourTimes());
    CHECK (save (*p) != newer);
    give (*p, newer);
    give (*p, wrap (xml));                                           // a good load replaces them
    CHECK (textOf (save (*p)) == xml);
    CHECK (p->loadMessage().isEmpty());
    for (const char* format : { "5", "10", "99999999999999999999" })
    {
        give (*p, wrap (std::string ("<PolySynthState format=\"") + format + "\"/>"));
        CHECK (p->loadMessage().contains ("newer version"));
    }
    CHECK (textOf (save (*p)).find ("format=\"99999999999999999999\"") != std::string::npos);
}

TEST_CASE (p06_rows_for_bad_values_ids_routes_and_repeats)
{
    const auto source = loadedProcessor (9);
    std::string xml = textOf (save (*source));
    const auto loadText = [] (const std::string& text)
    {
        auto p = loadedProcessor();
        give (*p, wrap (text));
        CHECK (p->loadMessage().isEmpty());
        CHECK (everythingInRange (*p));
        return p;
    };
    CHECK (sameSession (loadText (xml)->currentSession(), source->currentSession()));

    // Missing parameter: its default, even though the processor had something else.
    {
        const auto from = xml.find ("<P id=\"l1_svf_cutoff\"");
        std::string without = xml;
        without.erase (from, without.find ("/>", from) + 2 - from);
        CHECK (valueOf (*loadText (without), "l1_svf_cutoff") == defaultOf ("l1_svf_cutoff"));
    }
    // Unreadable or non-finite: the default.
    for (const char* bad : { "", "abc", "12abc", "nan", "NaN", "inf", "-inf", "1e999", " 5", "5 ", "0x10", "1,5", "--1" })
    {
        const bool ok = valueOf (*loadText (withValue (xml, "l1_svf_cutoff", bad)), "l1_svf_cutoff")
                        == defaultOf ("l1_svf_cutoff");
        if (! ok) std::printf ("  not defaulted: '%s'\n", bad);
        CHECK (ok);
    }
    // Out of range: limited.
    CHECK (valueOf (*loadText (withValue (xml, "l1_svf_cutoff", "1e30")), "l1_svf_cutoff") == 20000.0f);
    CHECK (valueOf (*loadText (withValue (xml, "l1_svf_cutoff", "-1e300")), "l1_svf_cutoff") == 20.0f);
    CHECK (valueOf (*loadText (withValue (xml, "l1_unison", "99")), "l1_unison") == 8.0f);
    CHECK (valueOf (*loadText (withValue (xml, "global_output_level", "40")), "global_output_level") == 6.0f);
    // Unknown choice name: the default. A number is not a choice name.
    for (const char* bad : { "supersaw", "1", "Saw" })
        CHECK (valueOf (*loadText (withValue (xml, "l1_osc1_wave", bad)), "l1_osc1_wave") == defaultOf ("l1_osc1_wave"));
    // Unknown parameter ID: ignored.
    CHECK (sameSession (loadText (replaced (xml, "<Parameters>", "<Parameters><P id=\"l9_new\" value=\"1\"/>"))
                            ->currentSession(), source->currentSession()));
    // The limiter's two IDs, removed in 1.3: older sessions that have them load as if absent.
    CHECK (sameSession (loadText (replaced (xml, "<Parameters>",
                                            "<Parameters><P id=\"global_limiter_ceiling\" value=\"-6\"/>"
                                            "<P id=\"global_limiter_release\" value=\"50\"/>"))
                            ->currentSession(), source->currentSession()));
    // So do the pattern filter's and tracking oscillator's, removed in 1.3 (D069).
    CHECK (sameSession (loadText (replaced (xml, "<Parameters>",
                                            "<Parameters><P id=\"l1_pattern_on\" value=\"on\"/>"
                                            "<P id=\"l2_pattern_type\" value=\"scatter\"/>"
                                            "<P id=\"l3_pattern_depth\" value=\"40\"/>"
                                            "<P id=\"l1_tracker_on\" value=\"on\"/>"
                                            "<P id=\"l1_tracker_interval\" value=\"-5\"/>"))
                            ->currentSession(), source->currentSession()));
    // The same item twice: the last one counts.
    CHECK (valueOf (*loadText (replaced (xml, "</Parameters>",
                    "<P id=\"l1_svf_cutoff\" value=\"123\"/><P id=\"l1_svf_cutoff\" value=\"456\"/></Parameters>")),
                    "l1_svf_cutoff") == 456.0f);

    // Routes.
    const auto routesOf = [&] (const std::string& list)
    {
        const auto from = xml.find ("<Routes");
        const auto to = xml.find ("<Session");
        return loadText (xml.substr (0, from) + "<Routes>" + list + "</Routes>" + xml.substr (to))->currentSession().routes;
    };
    const auto route = [] (const char* layer, const char* slot, const char* s, const char* d, const char* via)
    {
        return std::string ("<Route layer=\"") + layer + "\" slot=\"" + slot + "\" source=\"" + s
               + "\" dest=\"" + d + "\" via=\"" + via + "\"/>";
    };
    const auto used = [] (const RouteTable& t)
    {
        int n = 0;
        for (const auto& layer : t) for (const auto& r : layer) n += r.isUsed() ? 1 : 0;
        return n;
    };
    const auto one = routesOf (route ("1", "1", "lfo1", "svfcutoff", "none"));
    CHECK (used (one) == 1);
    CHECK ((one[0][0] == RouteIdentity { ModSource::lfo1, ModDest::svfCutoff, ModSource::none }));
    CHECK (used (routesOf (route ("3", "64", "env3", "pan", "modwheel"))) == 1);
    const std::string badRoutes =
        route ("0", "1", "lfo1", "pan", "none") + route ("4", "1", "lfo1", "pan", "none")
        + route ("1", "0", "lfo1", "pan", "none") + route ("1", "65", "lfo1", "pan", "none")
        + route ("1.5", "1", "lfo1", "pan", "none") + route ("x", "1", "lfo1", "pan", "none")
        + route ("1", "2", "lfo9", "pan", "none") + route ("1", "3", "lfo1", "volume", "none")
        + route ("1", "4", "lfo1", "pan", "wheel") + route ("1", "5", "none", "pan", "none")
        + route ("1", "6", "lfo1", "none", "none") + "<Route layer=\"1\" slot=\"7\"/>";
    CHECK (used (routesOf (badRoutes)) == 0);
    CHECK (used (routesOf (badRoutes + route ("1", "9", "velocity", "pan", "none"))) == 1);
    const auto twice = routesOf (route ("1", "8", "lfo1", "pan", "none") + route ("1", "8", "env2", "mixerdrive", "key"));
    CHECK (used (twice) == 1);
    CHECK ((twice[0][7] == RouteIdentity { ModSource::envelope2, ModDest::mixerDrive, ModSource::key }));

    // Session settings that cannot be read fall back.
    const auto settings = loadText (xml.substr (0, xml.find ("<Session"))
        + "<Session voicePool=\"12\" offlineQuality=\"8x\" screenScale=\"99\"/></PolySynthState>");
    CHECK (settings->voicePool() == 16);
    CHECK (! settings->offlineFourTimes());
    CHECK (settings->screenScale() == 2.0);
    const auto none = loadText ("<PolySynthState format=\"1\"/>");
    CHECK (sameSession (none->currentSession(), session::Data()));
}

TEST_CASE (p06_ten_thousand_damaged_inputs)
{
    PatchMaker make (6);
    std::vector<juce::MemoryBlock> originals;
    for (int i = 0; i < 20; ++i)
    {
        SynthProcessor p;
        load (p, randomSession (make, 64));
        originals.push_back (save (p));
    }
    static const char* const nasty[] = {
        "<", ">", "\"", "'", "&", "&amp;", "&#0;", "&#xFFFFFFFF;", "&nope;", "/>", "</", "<!", "<?", "]]>",
        "<![CDATA[", "<!--", "<!DOCTYPE a [<!ENTITY b \"&b;\">]>", "nan", "-inf", "1e99999", "-0", "format=\"2\"",
        "<Routes>", "</Parameters>", "<P id=\"l1_unison\" value=\"-5\"/>", "\xc3", "\xf4\x90\x80\x80",
        "<Route layer=\"-1\" slot=\"2147483648\" source=\"lfo1\" dest=\"pan\" via=\"none\"/>",
        "999999999999999999999999999999", " ", "=", "<a b=\"<\">" };

    auto p = std::make_unique<SynthProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 256);
    p->prepareToPlay (48000.0, 256);
    int loaded = 0, rejected = 0, newer = 0, bad = 0, changedByRejected = 0, nonFinite = 0;
    for (int n = 0; n < 10000; ++n)
    {
        const auto& original = originals[static_cast<std::size_t> (make.pick (static_cast<int> (originals.size())))];
        std::string text = textOf (original);
        juce::MemoryBlock input;
        const bool rawBytes = make.chance (25);
        std::string raw (static_cast<const char*> (original.getData()), original.getSize());
        std::string& target = rawBytes ? raw : text;
        // A quarter keep the structure and damage only what is inside quotes, so that the
        // value, ID and route handling is reached, not only the first checks.
        const bool insideQuotes = ! rawBytes && make.chance (34);
        static const char* const badValues[] = {
            "", "abc", "nan", "-inf", "1e99999", "-0", "999999999999999999999999999999", " ", "=", "-1", "65",
            "&amp;", "&#0;", "&nope;", "&#xFFFFFFFF;", "\xc3\xa9", "lfo1", "pan", "4x", "1.5", "7" };
        if (insideQuotes)
            for (int edits = 1 + make.pick (30); edits > 0; --edits)
            {
                auto from = target.find ("=\"", static_cast<std::size_t> (make.pick (static_cast<int> (target.size()))));
                if (from == std::string::npos)
                    continue;
                from += 2;
                const auto to = target.find ('"', from);
                target.replace (from, to - from, badValues[make.pick (static_cast<int> (std::size (badValues)))]);
            }
        for (int edits = insideQuotes ? 0 : 1 + make.pick (make.chance (70) ? 3 : 40); edits > 0 && ! target.empty(); --edits)
        {
            const auto at = static_cast<std::size_t> (make.pick (static_cast<int> (target.size())));
            switch (make.pick (6))
            {
                case 0: target[at] = static_cast<char> (make.pick (256)); break;
                case 1: target.insert (at, nasty[make.pick (static_cast<int> (std::size (nasty)))]); break;
                case 2: target.erase (at, static_cast<std::size_t> (1 + make.pick (60))); break;
                case 3: target.insert (at, target.substr (at, static_cast<std::size_t> (1 + make.pick (400)))); break;
                case 4: target.resize (at); break;
                default:                                           // damage a value in place
                {
                    const auto q = target.find ("value=\"", at);
                    if (q != std::string::npos)
                        target.insert (q + 7, nasty[make.pick (static_cast<int> (std::size (nasty)))]);
                    break;
                }
            }
        }
        if (n % 100 == 0)                                           // and pure noise
        {
            raw.assign (static_cast<std::size_t> (make.pick (3000)), 0);
            for (char& c : raw) c = static_cast<char> (make.pick (256));
        }
        input = (rawBytes || n % 100 == 0) ? juce::MemoryBlock (raw.data(), raw.size()) : wrap (text);

        const auto before = p->currentSession();
        const auto reply = session::read (input.getData(), static_cast<int> (input.getSize()));
        give (*p, input);
        bad += everythingInRange (*p) ? 0 : 1;
        if (reply.status == session::Status::loaded) ++loaded;
        else
        {
            reply.status == session::Status::rejected ? ++rejected : ++newer;
            changedByRejected += sameSession (p->currentSession(), before) ? 0 : 1;
        }
        const auto again = save (*p);                                // whatever it holds can be saved and read
        bad += session::read (again.getData(), static_cast<int> (again.getSize())).status
                   == session::Status::rejected ? 1 : 0;
        if (n % 20 == 0)
        {
            juce::AudioBuffer<float> audio (2, 256);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 40 + make.pick (40), (juce::uint8) 100), 0);
            p->processBlock (audio, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i)
                    nonFinite += std::isfinite (audio.getSample (c, i)) ? 0 : 1;
        }
    }
    std::printf ("  10000 inputs: %d loaded, %d rejected, %d newer; %d out of range or unsaveable, "
                 "%d changed something while refused, %d non-finite samples\n",
                 loaded, rejected, newer, bad, changedByRejected, nonFinite);
    CHECK (bad == 0);
    CHECK (changedByRejected == 0);
    CHECK (nonFinite == 0);
    CHECK (loaded > 1000);                   // enough get through to test what comes after
    CHECK (rejected > 1000);
}

// ---------------------------------------------------------------- P07

namespace
{
    // Two sessions that agree with themselves everywhere: values near the start, middle and
    // end of the parameter list, a route and the voice pool all carry the same marker.
    session::Data markerSession (bool second)
    {
        session::Data d;
        const auto put = [&d] (const char* id, float v) { d.values[static_cast<std::size_t> (indexOf (id))] = v; };
        put ("l1_osc1_level", second ? 40.0f : 20.0f);
        put ("l1_svf_cutoff", second ? 5000.0f : 500.0f);
        put ("l1_env1_release", second ? 0.5f : 0.25f);
        put ("l1_lfo4_rate", second ? 8.0f : 4.0f);
        put ("l1_route01_depth", second ? 50.0f : 25.0f);
        put ("l1_route64_depth", second ? 60.0f : 30.0f);
        put ("global_bend_range", second ? 12.0f : 5.0f);
        put ("global_mb_release", second ? 0.2f : 0.05f);
        d.routes[0][0] = { second ? ModSource::lfo2 : ModSource::lfo1, second ? ModDest::pan : ModDest::svfCutoff, ModSource::none };
        d.routes[0][63] = { second ? ModSource::envelope3 : ModSource::velocity, ModDest::mixerDrive, ModSource::none };
        d.voicePool = second ? 32 : 8;
        return d;
    }

    // 0 or 1 if every marker in the patch agrees, -1 otherwise.
    int whichSession (const Patch& p)
    {
        const auto& l = p.layer[0];
        const auto matches = [&] (bool second)
        {
            const auto near = [] (float a, float b) { return std::abs (a - b) <= 1.0e-5f * std::max (1.0f, std::abs (b)); };
            return near (l.osc[0].level, second ? 0.4f : 0.2f)
                && near (l.svf.cutoffHz, second ? 5000.0f : 500.0f)
                && near (l.env[0].release, second ? 0.5f : 0.25f)
                && near (l.lfo[3].rateHz, second ? 8.0f : 4.0f)
                && near (l.routes[0].depth, second ? 0.5f : 0.25f)
                && near (l.routes[63].depth, second ? 0.6f : 0.3f)
                && near (p.bendRange, second ? 12.0f : 5.0f)
                && near (p.multiband.releaseMs, second ? 200.0f : 50.0f)
                && l.routes[0].source == (second ? ModSource::lfo2 : ModSource::lfo1)
                && l.routes[0].dest == (second ? ModDest::pan : ModDest::svfCutoff)
                && l.routes[63].source == (second ? ModSource::envelope3 : ModSource::velocity)
                && p.voicePool == (second ? 32 : 8);
        };
        return matches (false) ? 0 : (matches (true) ? 1 : -1);
    }
}

TEST_CASE (p07_loading_while_playing_never_gives_half_a_session)
{
    juce::MemoryBlock blocks[2];
    session::write (markerSession (false), blocks[0]);
    session::write (markerSession (true), blocks[1]);
    SynthProcessor p;
    give (p, blocks[0]);
    p.setRateAndBufferSizeDetails (48000.0, 32);
    p.prepareToPlay (48000.0, 32);
    CHECK (whichSession (p.engineForTests().patch()) == 0);

    constexpr int loads = 2000;
    std::atomic<bool> done { false };
    std::atomic<long> audioBlocks { 0 };
    std::thread loader ([&]
    {
        PatchMaker pause (77);
        for (int i = 1; i <= loads; ++i)
        {
            // Wait for the audio side to get a turn, so that loads and blocks overlap.
            const long seen = audioBlocks.load();
            while (audioBlocks.load() == seen)
                std::this_thread::yield();
            for (int spin = pause.pick (200); spin > 0; --spin)
                std::this_thread::yield();
            p.setStateInformation (blocks[i % 2].getData(), static_cast<int> (blocks[i % 2].getSize()));
        }
        done = true;
    });

    long mixed = 0, switches = 0, bad = 0;
    int last = 0;
    juce::AudioBuffer<float> audio (2, 32);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 45, (juce::uint8) 100), 0);
    midi.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0);
    const auto block = [&]
    {
        p.processBlock (audio, midi);                       // processBlock empties the MIDI buffer
        const int now = whichSession (p.engineForTests().patch());
        if (now < 0) ++mixed;
        else { switches += now != last ? 1 : 0; last = now; }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 32; ++i)
                bad += std::isfinite (audio.getSample (c, i)) ? 0 : 1;
        audioBlocks.fetch_add (1);
    };
    while (! done.load())
        block();
    loader.join();
    block();
    std::printf ("  %d loads during %ld audio blocks: audio saw %ld changes of session; "
                 "%ld mixed snapshots, %ld non-finite samples\n", loads, audioBlocks.load(), switches, mixed, bad);
    CHECK (mixed == 0);
    CHECK (bad == 0);
    CHECK (switches > loads / 10);
    CHECK (last == 0);                                      // the 2000th load is the first session
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI init;
    const std::string which = argc > 1 ? argv[1] : "";
    auto& all = testing_::cases();
    if (! which.empty())
    {
        std::vector<testing_::Case> keep;
        for (const auto& c : all)
            if ((std::string (c.name).rfind ("p07", 0) == 0) == (which == "load"))
                keep.push_back (c);
        all = keep;
    }
    return testing_::runAll();
}
