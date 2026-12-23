// M01, M02, M03 and M05 of docs/M1P_IMPORT_PLAN.md. Every file here except M05's is one
// written for the test from the owner's report. These tests show that the reader follows
// the document, not that it reads real exports.
#include "TestHarness.h"
#include "synth/M1pImport.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

using namespace synth;

namespace
{
    std::string parseText (const std::string& text, m1p::File& file)  { return m1p::parse (text.data(), text.size(), file); }

    m1p::Result importText (const std::string& body, int synthNumber = 1)
    {
        m1p::File file;
        const auto refused = parseText ("/p/version 14\n" + body, file);
        CHECK (refused.empty());
        m1p::Result result;
        CHECK (m1p::convert (file, synthNumber, result).empty());
        return result;
    }

    // Lines of synth 1; `name` is the path under /p/part/t/1/.
    std::string at (const std::string& name, const std::string& value, int synthNumber = 1)
    {
        return "/p/part/t/" + std::to_string (synthNumber) + "/" + name + " " + value + "\n";
    }

    float valueOf (const m1p::Result& r, const char* id)  { return r.values[static_cast<std::size_t> (params::indexOf (id))]; }

    bool near (double a, double b, double tolerance)  { return std::abs (a - b) <= tolerance; }

    bool reportHas (const m1p::Result& r, m1p::Note note, const std::string& part)
    {
        for (const auto& e : r.report)
            if (e.note == note && e.text.find (part) != std::string::npos)
                return true;
        return false;
    }

    int routesUsed (const m1p::Result& r)
    {
        int n = 0;
        for (const auto& layer : r.routes)
            for (const auto& route : layer)
                n += route.isUsed() ? 1 : 0;
        return n;
    }

    // A file in the shape the report shows, with all three synths.
    std::string sample()
    {
        std::string s = "/p/version 14\n/meta/name \"TEST\"\n/meta/mood \"DARK\"\n/p/clk/rate 108.0\n";
        for (int t = 1; t <= 3; ++t)
        {
            for (int o = 1; o <= 3; ++o)
            {
                const std::string n = std::to_string (o);
                s += at ("p/o" + n + "/po", "-0.17", t) + at ("p/o" + n + "/oct", "-1", t) + at ("p/o" + n + "/d", "0.25", t)
                   + at ("p/p" + n + "/d", "0.5", t) + at ("p/mix/o" + n + "/g", "0.8", t)
                   + at ("p/mix/o" + n + "/plsbal", "0.2", t) + at ("p/mix/o" + n + "/fa", "false", t)
                   + at ("p/mix/o" + n + "/fb", "true", t);
            }
            s += at ("p/mix/n/g", "0.3", t) + at ("p/mix/n/fa", "false", t) + at ("p/mix/n/fb", "false", t);
            s += at ("p/fa/p", "69", t) + at ("p/fb/p", "81.0", t) + at ("p/fb/r", "0.4", t);
            for (int e = 1; e <= 3; ++e)
            {
                const std::string n = std::to_string (e);
                s += at ("p/e" + n + "/a", "0.01", t) + at ("p/e" + n + "/d", std::to_string (e) + ".5", t)
                   + at ("p/e" + n + "/s", "0.53", t) + at ("p/e" + n + "/r", "1.679418563842773", t);
            }
            s += at ("p/l1/f", "3.95 #raw", t) + at ("p/l1/fmul", "0.1", t) + at ("p/l1/w", "17", t);
            s += at ("p/fm/route", "[3, 1]", t);
            s += at ("p/modmatrix/matrix_expression_slots",
                     "[18, 0.5, 6, 1.0, 43, 0, 61, 19, -0.25, 48, 0, 43, 0, 74, 48, 0, 48, 0, 43, 0, 48]", t);
            s += at ("p/seq/p/rate", "4", t) + at ("p/arp/p/on", "true", t);
        }
        return s;
    }
}

TEST_CASE (m01_every_value_type_and_odd_line)
{
    const std::string text =
        "/p/version 14\n"
        "/a \"DARK\"\n"
        "/b true\n"
        "/c false\r\n"
        "/d 3\n"
        "/e -1.5e-3\n"
        "/f [3, 1]\n"
        "/g null\n"
        "/h 0.25 #raw\n"
        "/i [1, [2, \"x, y\"], []]\n"
        "/j 1\n/j 2\n"                    // repeated: the last counts
        "\n"
        "/k \"with two  spaces\"\n"
        "no slash 1\n"                    // skipped 1
        "/novalue\n"                      // skipped 2
        "/l nan\n"                        // skipped 3
        "/m 1e999\n"                      // skipped 4
        "/n [1, 2\n"                      // skipped 5
        "/o \"open\n"                     // skipped 6
        "/p 1,5\n"                        // skipped 7
        "/q [[[[[1]]]]]\n"                // skipped 8: nested too deep
        "/r 12px\n";                      // skipped 9
    m1p::File f;
    CHECK (parseText (text, f).empty());
    CHECK (f.skipped == 9);
    CHECK (f.repeated == 1);
    CHECK (f.raw == 1);
    CHECK (f.lines == 23);
    CHECK (f.values.size() == 12);        // version, a to k
    CHECK (f.values.at ("/a").text == "DARK");
    CHECK (f.values.at ("/b").flag);
    CHECK (f.values.at ("/c").type == m1p::Value::Type::boolean && ! f.values.at ("/c").flag);
    CHECK (f.values.at ("/d").number == 3.0);
    CHECK (near (f.values.at ("/e").number, -0.0015, 1.0e-12));
    CHECK (f.values.at ("/f").items.size() == 2 && f.values.at ("/f").items[0].number == 3.0);
    CHECK (f.values.at ("/g").type == m1p::Value::Type::null);
    CHECK (f.values.at ("/h").number == 0.25);
    CHECK (f.values.at ("/i").items.size() == 3 && f.values.at ("/i").items[1].items[1].text == "x, y");
    CHECK (f.values.at ("/j").number == 2.0);
    CHECK (f.values.at ("/k").text == "with two  spaces");
}

TEST_CASE (m01_refused_files)
{
    m1p::File f;
    CHECK (! parseText ("", f).empty());
    CHECK (! parseText ("/p/clk/rate 1\n", f).empty());                       // no version
    CHECK (! parseText (std::string ("/p/version 14\n\0", 15), f).empty());   // zero byte
    CHECK (! parseText ("/p/version 14\n" + std::string (m1p::maximumBytes, 'x'), f).empty());
    std::string many = "/p/version 14\n";
    for (int i = 0; i < m1p::maximumLines; ++i)
        many += "/x 1\n";
    CHECK (! parseText (many, f).empty());
    // Exactly the line limit is read.
    many = "/p/version 14\n";
    for (int i = 1; i < m1p::maximumLines; ++i)
        many += "/x 1\n";
    CHECK (parseText (many, f).empty());
    CHECK (f.lines == m1p::maximumLines);
    // A line that is too long is skipped, not fatal.
    CHECK (parseText ("/p/version 14\n/x \"" + std::string (m1p::maximumLineLength, 'a') + "\"\n", f).empty());
    CHECK (f.skipped == 1);

    CHECK (parseText ("/p/version 14\n" + at ("p/o1/po", "1"), f).empty());
    m1p::Result r;
    CHECK (! m1p::convert (f, 2, r).empty());      // nothing for synth 2
    CHECK (! m1p::convert (f, 0, r).empty());
    CHECK (! m1p::convert (f, 4, r).empty());
    CHECK (m1p::convert (f, 1, r).empty());
}

TEST_CASE (m03_supported_rules)
{
    const auto r = importText (at ("p/o1/po", "-0.17") + at ("p/o2/po", "9.0")
                               + at ("p/fa/p", "135.076") + at ("p/fb/p", "69")
                               + at ("p/e1/a", "0.0002") + at ("p/e1/d", "0.11") + at ("p/e1/r", "2.5") + at ("p/e1/h", "0.5")
                               + at ("p/e2/a", "0.62") + at ("p/e2/d", "0.76") + at ("p/e2/r", "1.68")
                               + at ("p/e3/d", "30"));
    CHECK (near (valueOf (r, "l1_osc1_freq"), -0.17, 1.0e-6));
    CHECK (near (valueOf (r, "l1_osc2_freq"), 7.0, 1.0e-6));           // limited
    CHECK (reportHas (r, m1p::Note::limited, "Osc 2 Frequency"));
    CHECK (near (valueOf (r, "l1_svf_cutoff"), 19999.7, 0.1));
    CHECK (near (valueOf (r, "l1_ladder_cutoff"), 440.0, 0.001));
    // e1 is the filter envelope (our Env 2), e2 loudness (our Env 1), e3 Env 3.
    CHECK (near (valueOf (r, "l1_env2_attack"), 0.001, 1.0e-7));       // 0.2 ms, limited to 1 ms
    CHECK (reportHas (r, m1p::Note::limited, "Env 2 Attack"));
    CHECK (near (valueOf (r, "l1_env2_decay"), 0.11, 1.0e-6));
    CHECK (near (valueOf (r, "l1_env2_release"), 2.5, 1.0e-6));
    CHECK (near (valueOf (r, "l1_env2_hold"), 0.5, 1.0e-6));
    CHECK (near (valueOf (r, "l1_env1_attack"), 0.62, 1.0e-6));
    CHECK (near (valueOf (r, "l1_env1_decay"), 0.76, 1.0e-6));
    CHECK (near (valueOf (r, "l1_env1_release"), 1.68, 1.0e-6));
    CHECK (near (valueOf (r, "l1_env3_decay"), 20.0, 1.0e-6));
    // Everything else is Init.
    CHECK (valueOf (r, "l1_osc1_level") == 70.0f);
    CHECK (valueOf (r, "global_output_level") == 0.0f);
    CHECK (routesUsed (r) == 0);
    CHECK (r.count (m1p::Note::notImported) > 0);
}

TEST_CASE (m03_filter_sends)
{
    const auto flags = [] (const char* source, bool a, bool b)
    {
        return at (std::string ("p/mix/") + source + "/fa", a ? "true" : "false")
             + at (std::string ("p/mix/") + source + "/fb", b ? "true" : "false");
    };
    const auto sources = [&] (bool a, bool b)
    {
        std::string s;
        for (const char* n : { "o1", "o2", "o3", "n" })
            s += at (std::string ("p/mix/") + n + "/g", "0.5") + flags (n, a, b);
        return s;
    };
    auto r = importText (sources (false, true));
    CHECK (valueOf (r, "l1_svf_on") == 0.0f && valueOf (r, "l1_ladder_on") == 1.0f);
    CHECK (valueOf (r, "l1_osc2_level") == 50.0f);
    r = importText (sources (true, false));
    CHECK (valueOf (r, "l1_svf_on") == 1.0f && valueOf (r, "l1_ladder_on") == 0.0f);
    r = importText (sources (true, true));
    CHECK (valueOf (r, "l1_svf_on") == 1.0f && valueOf (r, "l1_ladder_on") == 1.0f);
    CHECK (valueOf (r, "l1_filter_routing") == 1.0f);
    r = importText (sources (false, false));
    CHECK (valueOf (r, "l1_osc1_level") == 0.0f && valueOf (r, "l1_noise_level") == 0.0f);
    CHECK (valueOf (r, "l1_svf_on") == 1.0f && valueOf (r, "l1_ladder_on") == 1.0f);      // Init
    CHECK (reportHas (r, m1p::Note::imported, "L1 Noise Level"));
    r = importText (at ("p/mix/o1/g", "0.5") + flags ("o1", false, true));     // incomplete
    CHECK (reportHas (r, m1p::Note::notImported, "filter sends are incomplete"));
    CHECK (valueOf (r, "l1_svf_on") == 1.0f);
}

TEST_CASE (m03_guessed_rules)
{
    const auto octave = [] (const char* v) { return valueOf (importText (at ("p/o1/oct", v)), "l1_osc1_octave"); };
    CHECK (octave ("-2") == 0.0f);   CHECK (octave ("-1") == 1.0f);   CHECK (octave ("0") == 2.0f);
    CHECK (octave ("1") == 3.0f);    CHECK (octave ("2") == 4.0f);    CHECK (octave ("4") == 3.0f);
    CHECK (octave ("8") == 2.0f);    CHECK (octave ("16") == 1.0f);   CHECK (octave ("32") == 0.0f);
    CHECK (octave ("5") == 2.0f);    CHECK (octave ("0.5") == 2.0f);       // does not fit: Init
    CHECK (reportHas (importText (at ("p/o1/oct", "5")), m1p::Note::notImported, "does not fit"));

    CHECK (valueOf (importText (at ("p/mix/o1/plsbal", "0.9")), "l1_osc1_wave") == 2.0f);
    CHECK (valueOf (importText (at ("p/mix/o1/plsbal", "0.5")), "l1_osc1_wave") == 0.0f);
    CHECK (valueOf (importText (at ("p/mix/o1/plsbal", "-1")), "l1_osc1_wave") == 1.0f);   // Init: saw

    const auto r = importText (at ("p/o1/d", "0.25") + at ("p/p2/d", "0.99") + at ("p/mix/o2/g", "0.4")
                               + at ("p/mix/n/g", "1.0") + at ("p/fa/r", "0.2") + at ("p/fb/r", "7.5")
                               + at ("p/fa/eg_p", "0.137") + at ("p/fb/eg_p", "-0.5") + at ("p/e2/s", "0.53")
                               + at ("p/o2/sync1", "true") + at ("p/o3/sync1", "false") + at ("p/o3/sync2", "true")
                               + at ("p/fa/1", "\"HP\"") + at ("p/l2/w", "\"Square\"") + at ("p/l3/w", "4")
                               + at ("p/l1/f", "3.95") + at ("p/l1/fmul", "0.1") + at ("p/l3/f", "6.0")
                               + at ("a/mono", "true") + at ("p/e1/delay", "0.25"));
    CHECK (valueOf (r, "l1_osc1_shape") == 25.0f);
    CHECK (valueOf (r, "l1_osc2_width") == 95.0f);                    // 99 limited to 95
    CHECK (reportHas (r, m1p::Note::limited, "Osc 2 Pulse Width"));
    CHECK (near (valueOf (r, "l1_osc2_level"), 40.0, 1.0e-5));
    CHECK (valueOf (r, "l1_noise_level") == 100.0f);
    CHECK (near (valueOf (r, "l1_svf_res"), 20.0, 1.0e-5));
    CHECK (valueOf (r, "l1_ladder_res") == 0.0f);                     // 7.5 does not fit
    CHECK (reportHas (r, m1p::Note::notImported, "Ladder Resonance"));
    CHECK (near (valueOf (r, "l1_svf_env2"), 13.7, 1.0e-4));
    CHECK (valueOf (r, "l1_ladder_env2") == -50.0f);
    CHECK (near (valueOf (r, "l1_env1_sustain"), 53.0, 1.0e-5));
    CHECK (valueOf (r, "l1_osc2_sync") == 1.0f && valueOf (r, "l1_osc3_sync") == 1.0f);
    CHECK (valueOf (r, "l1_svf_mode") == 1.0f);
    CHECK (valueOf (r, "l1_lfo2_wave") == 4.0f);
    CHECK (valueOf (r, "l1_lfo3_wave") == 0.0f);                      // a number is not guessed
    CHECK (reportHas (r, m1p::Note::notImported, "L1 LFO 3 Wave"));
    CHECK (near (valueOf (r, "l1_lfo1_rate"), 0.395, 1.0e-6));
    CHECK (reportHas (r, m1p::Note::guessed, "f alone would be 3.95"));
    CHECK (valueOf (r, "l1_lfo3_rate") == 6.0f);
    CHECK (valueOf (r, "l1_voice_mode") == 1.0f);
    CHECK (near (valueOf (r, "l1_env2_delay"), 0.25, 1.0e-6));
    CHECK (reportHas (r, m1p::Note::guessed, "L1 Env 2 Delay"));
}

TEST_CASE (m03_fixed_and_matrix_routes)
{
    auto r = importText (at ("p/m/l1_p", "0.1") + at ("p/m/e3_p", "0") + at ("p/m/l3_od", "-0.2") + at ("p/m/l3_pd", "5"));
    CHECK (routesUsed (r) == 6);        // l1_p and l3_od, three oscillators each
    for (int o = 0; o < 3; ++o)
    {
        const auto& pitch = r.routes[0][static_cast<std::size_t> (o)];
        CHECK (pitch.source == ModSource::lfo1 && static_cast<int> (pitch.dest) == static_cast<int> (ModDest::osc1Pitch) + o);
        const auto& shape = r.routes[0][static_cast<std::size_t> (o + 3)];
        CHECK (shape.source == ModSource::lfo3 && static_cast<int> (shape.dest) == static_cast<int> (ModDest::osc1Shape) + o);
    }
    CHECK (near (valueOf (r, "l1_route01_depth"), 10.0, 1.0e-5));
    CHECK (near (valueOf (r, "l1_route04_depth"), -20.0, 1.0e-5));
    CHECK (reportHas (r, m1p::Note::notImported, "p/m/l3_pd"));

    // Groups of seven: source, amount, controller, amount, transform, amount, destination.
    const std::string slots = "[18, 0.5, 6, 1.0, 43, 0, 61, "      // LFO 1 to osc 1 shape through the wheel
                              "19, -0.25, 48, 0, 43, 0, 74, "      // LFO 2 to osc 2 width
                              "6, 1.0, 48, 0, 43, 0, 61, "         // wheel to osc 1 shape
                              "48, 0, 48, 0, 43, 0, 48, "          // empty
                              "18, 0.5, 48, 0, 43, 0, 52, "        // destination with no equivalent
                              "22, 0.5, 48, 0, 43, 0, 61, "        // unknown source
                              "18, 0.5, 48, 0, 12, 0, 61, "        // unknown transform
                              "18, 4.0, 48, 0, 43, 0, 61]";        // amount does not fit
    r = importText (at ("p/modmatrix/matrix_expression_slots", slots));
    CHECK (routesUsed (r) == 3);
    CHECK ((r.routes[0][0] == RouteIdentity { ModSource::lfo1, ModDest::osc1Shape, ModSource::modWheel }));
    CHECK ((r.routes[0][1] == RouteIdentity { ModSource::lfo2, ModDest::osc2Width, ModSource::none }));
    CHECK ((r.routes[0][2] == RouteIdentity { ModSource::modWheel, ModDest::osc1Shape, ModSource::none }));
    CHECK (valueOf (r, "l1_route02_depth") == -25.0f);
    CHECK (reportHas (r, m1p::Note::notImported, "4 routes use a code"));
    CHECK (reportHas (r, m1p::Note::notImported, "1 slots are empty"));

    CHECK (reportHas (importText (at ("p/modmatrix/matrix_expression_slots", "[18, 1, 48]")),
                      m1p::Note::notImported, "groups of seven"));

    // More routes than slots: the first 64 are kept and the rest are reported.
    std::string lots = "[";
    for (int i = 0; i < 70; ++i)
        lots += std::string (i == 0 ? "" : ", ") + "18, 0.5, 48, 0, 43, 0, 61";
    r = importText (at ("p/modmatrix/matrix_expression_slots", lots + "]"));
    CHECK (routesUsed (r) == numRoutes);
    CHECK (reportHas (r, m1p::Note::notImported, "all 64 route slots"));
}

TEST_CASE (m03_one_synth_only_and_report)
{
    std::string text = sample() + at ("p/o1/po", "3", 2);        // only synth 2 differs
    m1p::File f;
    CHECK (parseText (text, f).empty());
    CHECK (f.raw == 3);
    m1p::Result one, two;
    CHECK (m1p::convert (f, 1, one).empty());
    CHECK (m1p::convert (f, 2, two).empty());
    CHECK (near (valueOf (one, "l1_osc1_freq"), -0.17, 1.0e-6));
    CHECK (near (valueOf (two, "l1_osc1_freq"), 3.0, 1.0e-6));
    CHECK (routesUsed (one) == 2);
    CHECK (valueOf (one, "l1_noise_level") == 0.0f);             // sent to neither filter
    CHECK (valueOf (one, "l1_svf_on") == 0.0f && valueOf (one, "l1_ladder_on") == 1.0f);
    CHECK (reportHas (one, m1p::Note::notImported, "sequencer"));
    CHECK (reportHas (one, m1p::Note::notImported, "arpeggiator"));
    CHECK (one.count (m1p::Note::imported) > 0 && one.count (m1p::Note::guessed) > 0);
    // The report never repeats text from the file.
    for (const auto& e : one.report)
        CHECK (e.text.find ("DARK") == std::string::npos && e.text.find ("TEST") == std::string::npos);
    m1p::Result other;
    CHECK (parseText ("/p/version 15\n" + at ("p/o1/po", "1"), f).empty());
    CHECK (m1p::convert (f, 1, other).empty());
    CHECK (reportHas (other, m1p::Note::notImported, "version is not 14"));
}

TEST_CASE (m02_damaged_and_random_files)
{
    std::mt19937 random (20261127);
    const auto pick = [&random] (int n) { return static_cast<int> (random() % static_cast<unsigned> (n)); };
    const std::string good = sample();
    const char* const pieces[] = { "[", "]", "\"", ",", " ", "\n", "#raw", "true", "null", "-", "e", "999999999999", "1e308",
                                   "/p/part/t/1/p/", "matrix_expression_slots", "[[[[[[[[[[", "\r", "." };
    int refused = 0, converted = 0, bad = 0;
    for (int n = 0; n < 10000; ++n)
    {
        std::string text = good;
        if (n % 5 == 0)             // wholly random bytes
        {
            text.assign (static_cast<std::size_t> (pick (2000)), ' ');
            for (auto& ch : text) ch = static_cast<char> (pick (256));
            if (n % 10 == 0) text = "/p/version 14\n/p/part/t/1/p/x " + text;
        }
        else
            for (int change = 0, changes = 1 + pick (40); change < changes && ! text.empty(); ++change)
            {
                const auto where = static_cast<std::size_t> (pick (static_cast<int> (text.size())));
                switch (pick (5))
                {
                    case 0:  text[where] = static_cast<char> (pick (256)); break;
                    case 1:  text.erase (where, static_cast<std::size_t> (1 + pick (200))); break;
                    case 2:  text.insert (where, pieces[pick (18)]); break;
                    case 3:  if (pick (8) == 0) text.resize (where); break;
                    default: text.insert (where, text.substr (static_cast<std::size_t> (pick (static_cast<int> (text.size()))), 100));
                }
            }
        m1p::File f;
        if (! parseText (text, f).empty()) { ++refused; continue; }
        m1p::Result r;
        if (! m1p::convert (f, 1 + pick (3), r).empty()) { ++refused; continue; }
        ++converted;
        // Whatever came in, the sound that comes out is valid.
        for (std::size_t i = 0; i < r.values.size(); ++i)
        {
            const auto& info = params::table()[i];
            if (! std::isfinite (r.values[i]) || r.values[i] < info.minimum || r.values[i] > info.maximum
                || params::limit (info, r.values[i]) != r.values[i])
                ++bad;
        }
        for (const auto& layer : r.routes)
            for (const auto& route : layer)
                if (static_cast<int> (route.source) < 0 || static_cast<int> (route.source) >= numModSources
                    || static_cast<int> (route.dest) < 0 || static_cast<int> (route.dest) >= numModDests
                    || static_cast<int> (route.via) < 0 || static_cast<int> (route.via) >= numModSources)
                    ++bad;
    }
    std::printf ("    m02: 10000 files: %d converted, %d refused, %d invalid values\n", converted, refused, bad);
    CHECK (bad == 0);
    CHECK (converted > 1000);
    CHECK (refused > 500);
}

// The only check against a real file. Set MOOGY_M1P_FILE to NICO 1 to run it.
TEST_CASE (m05_real_file)
{
    const char* path = std::getenv ("MOOGY_M1P_FILE");
    if (path == nullptr)
    {
        std::printf ("    m05: NOT RUN. No real .m1p file is available (MOOGY_M1P_FILE is not set).\n");
        return;
    }
    std::ifstream in (path, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    m1p::File f;
    CHECK (parseText (buffer.str(), f).empty());
    CHECK (f.lines == 4814);
    CHECK (f.skipped == 0);
    int compared = 0;
    for (int t = 1; t <= 3; ++t)
        for (int e = 1; e <= 3; ++e)
            for (const char* name : { "d", "r" })
            {
                const std::string base = "/p/part/t/" + std::to_string (t) + "/p/e" + std::to_string (e) + "/";
                const auto stored = f.values.find (base + name);
                const auto knob = f.values.find (base + "knobs/" + name);
                if (stored == f.values.end() || knob == f.values.end())
                    continue;
                ++compared;
                const double expected = 0.001 * std::pow (10000.0, knob->second.number);
                CHECK (near (stored->second.number, expected, expected * 0.0001));
            }
    CHECK (compared == 18);
}

int main()  { return testing_::runAll(); }
