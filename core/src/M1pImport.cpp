#include "synth/M1pImport.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <locale>
#include <set>
#include <sstream>

namespace synth::m1p
{
namespace
{
    // A decimal number that fills the whole text. Never depends on the system's locale.
    bool parseNumber (const std::string& s, double& out)
    {
        if (s.empty() || s.size() > 64)
            return false;
        for (const char c : s)
            if (! ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E'))
                return false;
        std::istringstream in (s);
        in.imbue (std::locale::classic());
        in >> out;
        return ! in.fail() && in.peek() == std::char_traits<char>::eof() && std::isfinite (out);
    }

    std::string trimmed (const std::string& s)
    {
        std::size_t a = 0, b = s.size();
        while (a < b && s[a] == ' ') ++a;
        while (b > a && s[b - 1] == ' ') --b;
        return s.substr (a, b - a);
    }

    bool parseValue (const std::string& s, Value& v, int depth)
    {
        if (s.empty())
            return false;
        if (s.front() == '"')
        {
            if (s.size() < 2 || s.back() != '"')
                return false;
            v.type = Value::Type::text;
            v.text = s.substr (1, s.size() - 2);       // escapes are unknown: kept as written
            return true;
        }
        if (s == "true" || s == "false")
        {
            v.type = Value::Type::boolean;
            v.flag = s == "true";
            return true;
        }
        if (s == "null")
        {
            v.type = Value::Type::null;
            return true;
        }
        if (s.front() == '[')
        {
            if (s.back() != ']' || depth >= maximumListDepth)
                return false;
            v.type = Value::Type::list;
            const std::string inside = s.substr (1, s.size() - 2);
            if (trimmed (inside).empty())
                return true;
            int nested = 0;
            bool quoted = false;
            std::size_t start = 0;
            for (std::size_t i = 0; i <= inside.size(); ++i)
            {
                if (i < inside.size())
                {
                    const char c = inside[i];
                    if (c == '"') quoted = ! quoted;
                    else if (! quoted && c == '[') ++nested;
                    else if (! quoted && c == ']') --nested;
                    if (nested < 0)
                        return false;
                    if (c != ',' || quoted || nested != 0)
                        continue;
                }
                else if (quoted || nested != 0)
                    return false;
                Value item;
                if (! parseValue (trimmed (inside.substr (start, i - start)), item, depth + 1))
                    return false;
                v.items.push_back (std::move (item));
                start = i + 1;
            }
            return true;
        }
        v.type = Value::Type::number;
        return parseNumber (s, v.number);
    }

    std::string show (double v)
    {
        std::ostringstream out;
        out.imbue (std::locale::classic());
        out.precision (5);
        out << v;
        return out.str();
    }

    std::string lowerCase (std::string s)
    {
        for (char& c : s)
            c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
        return s;
    }

    class Converter
    {
    public:
        Converter (const File& f, int synth, Result& r)
            : file (f), result (r), prefix ("/p/part/t/" + std::to_string (synth) + "/") {}

        // `name` is the path under /p/part/t/N/, such as "p/o1/po".
        const Value* find (const std::string& name)
        {
            const auto it = file.values.find (prefix + name);
            return it == file.values.end() ? nullptr : &it->second;
        }

        void note (Note kind, std::string text)    { result.report.push_back ({ kind, std::move (text) }); }
        void used (const std::string& name)        { read.insert (prefix + name); }

        void missing (const std::string& what, const std::string& why)
        {
            note (Note::notImported, what + ": " + why + ". Left at Init");
        }

        bool number (const std::string& name, const std::string& what, double& out)
        {
            const Value* v = find (name);
            if (v == nullptr)                       { missing (what, "not found (" + name + ")"); return false; }
            used (name);
            if (v->type != Value::Type::number)     { missing (what, "not a number (" + name + ")"); return false; }
            out = v->number;
            return true;
        }

        bool boolean (const std::string& name, bool& out)
        {
            const Value* v = find (name);
            if (v == nullptr || v->type != Value::Type::boolean)
                return false;
            used (name);
            out = v->flag;
            return true;
        }

        static int parameter (const std::string& id)    { return params::indexOf (id); }

        // Sets one parameter from a plain value, limiting it to this synth's range.
        void set (const std::string& id, double value, Note kind, const std::string& from)
        {
            const int index = parameter (id);
            const auto& info = params::table()[static_cast<std::size_t> (index)];
            const double clipped = std::min<double> (info.maximum, std::max<double> (info.minimum, value));
            const float stored = params::limit (info, static_cast<float> (clipped));
            result.values[static_cast<std::size_t> (index)] = stored;
            const std::string shown = info.isChoice()
                ? std::string (info.choices[static_cast<std::size_t> (stored)].label)
                : show (stored);
            note (kind, info.name + " = " + shown + " (from " + from + ")");
            // A float cannot hold every limit exactly, so allow its own rounding.
            if (std::abs (clipped - value) > 1.0e-6 * std::max (1.0, std::abs (value)))
                note (Note::limited, info.name + ": " + show (value) + " is outside " + show (info.minimum)
                                     + " to " + show (info.maximum));
        }

        // A guessed rule for a number expected in [low, high]. Anything else is not guessed.
        bool scaled (const std::string& name, const std::string& id, double low, double high, double factor)
        {
            const auto& info = params::table()[static_cast<std::size_t> (parameter (id))];
            double v = 0.0;
            if (! number (name, info.name, v))
                return false;
            if (v < low || v > high)
            {
                missing (info.name, name + " is " + show (v) + ", outside the guessed " + show (low) + " to " + show (high));
                return false;
            }
            set (id, v * factor, Note::guessed, name);
            return true;
        }

        // The lowest free slot. A route with depth 0 would do nothing, so none is added.
        void route (ModSource source, ModDest dest, ModSource via, double depthPercent, const std::string& from)
        {
            if (depthPercent == 0.0)
                return;
            auto& layer = result.routes[0];
            int slot = 0;
            while (slot < numRoutes && layer[static_cast<std::size_t> (slot)].isUsed())
                ++slot;
            if (slot == numRoutes)
            {
                note (Note::notImported, "A route from " + from + ": all 64 route slots are used");
                return;
            }
            layer[static_cast<std::size_t> (slot)] = { source, dest, via };
            char id[32];
            std::snprintf (id, sizeof (id), "l1_route%02d_depth", slot + 1);
            const std::string text = std::string (modSourceNames[static_cast<int> (source)]) + " to "
                                     + modDestNames[static_cast<int> (dest)]
                                     + (via == ModSource::none ? std::string()
                                                               : std::string (" through ") + modSourceNames[static_cast<int> (via)]);
            set (id, depthPercent, Note::guessed, from + ", route " + text);
        }

        const File& file;
        Result& result;
        const std::string prefix;
        std::set<std::string> read;
    };

    const char* const oscNames[] = { "o1", "o2", "o3" };

    void oscillators (Converter& c)
    {
        for (int o = 0; o < numOscillators; ++o)
        {
            const std::string n = std::to_string (o + 1);
            const std::string base = std::string ("p/") + oscNames[o] + "/";
            const std::string id = "l1_osc" + n + "_";
            double v = 0.0;

            // Supported by the report: the tune is in semitones.
            if (c.number (base + "po", "L1 Osc " + n + " Frequency", v))
                c.set (id + "freq", v, Note::imported, base + "po");

            if (c.number (base + "oct", "L1 Osc " + n + " Octave", v))
            {
                const bool whole = v == std::floor (v);
                int choice = -1;
                if (whole && v >= -2.0 && v <= 2.0)       choice = 2 + static_cast<int> (v);   // steps from 8'
                else if (v == 4.0)                        choice = 3;                          // feet
                else if (v == 8.0)                        choice = 2;
                else if (v == 16.0)                       choice = 1;
                else if (v == 32.0)                       choice = 0;
                if (choice >= 0)
                    c.set (id + "octave", choice, Note::guessed, base + "oct");
                else
                    c.missing ("L1 Osc " + n + " Octave", "the value " + show (v) + " does not fit the guess");
            }

            const std::string balance = std::string ("p/mix/") + oscNames[o] + "/plsbal";
            if (c.number (balance, "L1 Osc " + n + " Wave", v))
            {
                if (v >= 0.0 && v <= 1.0)
                    c.set (id + "wave", v > 0.5 ? 2.0 : 0.0, Note::guessed, balance);
                else
                    c.missing ("L1 Osc " + n + " Wave", "the balance " + show (v) + " is outside the guessed 0 to 1");
            }
            c.scaled (base + "d", id + "shape", 0.0, 1.0, 100.0);
            c.scaled ("p/p" + n + "/d", id + "width", 0.0, 1.0, 100.0);

            if (o > 0)
            {
                bool first = false, second = false;
                const bool hasFirst = c.boolean (base + "sync1", first);
                const bool hasSecond = o == 2 && c.boolean (base + "sync2", second);
                if (hasFirst || hasSecond)
                    c.set (id + "sync", first || second ? 1.0 : 0.0, Note::guessed, base + "sync1 and sync2");
                else
                    c.missing ("L1 Osc " + n + " Sync", "no sync switch found");
            }
        }
    }

    void mixerAndRouting (Converter& c)
    {
        const char* const source[] = { "o1", "o2", "o3", "n" };
        const char* const levelId[] = { "l1_osc1_level", "l1_osc2_level", "l1_osc3_level", "l1_noise_level" };
        bool flagsComplete = true, anySvf = false, anyLadder = false;
        for (int s = 0; s < 4; ++s)
        {
            const std::string base = std::string ("p/mix/") + source[s] + "/";
            const bool hasLevel = c.scaled (base + "g", levelId[s], 0.0, 1.0, 100.0);
            bool toSvf = false, toLadder = false;
            const bool hasA = c.boolean (base + "fa", toSvf);
            const bool hasB = c.boolean (base + "fb", toLadder);
            const int index = Converter::parameter (levelId[s]);
            const bool silent = hasLevel && c.result.values[static_cast<std::size_t> (index)] == 0.0f;
            if (! (hasA && hasB))
            {
                if (! silent)
                    flagsComplete = false;
                continue;
            }
            if (! toSvf && ! toLadder)
            {
                // Sent to neither filter. There is no way past the filters here.
                c.set (levelId[s], 0.0, Note::imported, base + "fa and fb, both off");
                continue;
            }
            if (! silent)
            {
                anySvf = anySvf || toSvf;
                anyLadder = anyLadder || toLadder;
            }
        }
        if (! flagsComplete)
            c.missing ("Filter switches", "the filter sends are incomplete");
        else if (anySvf || anyLadder)
        {
            c.set ("l1_svf_on", anySvf ? 1.0 : 0.0, Note::imported, "the mixer's filter sends");
            c.set ("l1_ladder_on", anyLadder ? 1.0 : 0.0, Note::imported, "the mixer's filter sends");
            if (anySvf && anyLadder)
                c.set ("l1_filter_routing", 1.0, Note::imported, "both filters in use: parallel");
        }
    }

    // The word for a choice, if `v` is text naming one of them. Numbers are never guessed.
    int namedChoice (const Value& v, std::initializer_list<std::pair<const char*, int>> words)
    {
        if (v.type != Value::Type::text)
            return -1;
        const std::string s = lowerCase (v.text);
        for (const auto& w : words)
            if (s == w.first)
                return w.second;
        return -1;
    }

    void filters (Converter& c)
    {
        const char* const path[] = { "p/fa/", "p/fb/" };
        const char* const id[] = { "l1_svf_", "l1_ladder_" };
        const char* const name[] = { "SVF", "Ladder" };
        for (int f = 0; f < 2; ++f)
        {
            double v = 0.0;
            if (c.number (std::string (path[f]) + "p", std::string ("L1 ") + name[f] + " Cutoff", v))
                c.set (std::string (id[f]) + "cutoff", 440.0 * std::exp2 ((std::min (std::max (v, -200.0), 300.0) - 69.0) / 12.0),
                       Note::imported, std::string (path[f]) + "p");
            c.scaled (std::string (path[f]) + "r", std::string (id[f]) + "res", 0.0, 1.0, 100.0);
            c.scaled (std::string (path[f]) + "eg_p", std::string (id[f]) + "env2", -1.0, 1.0, 100.0);
        }
        if (const Value* mode = c.find ("p/fa/1"))
        {
            c.used ("p/fa/1");
            const int choice = namedChoice (*mode, { { "lp", 0 }, { "lowpass", 0 }, { "low-pass", 0 }, { "low pass", 0 },
                                                     { "hp", 1 }, { "highpass", 1 }, { "high-pass", 1 }, { "high pass", 1 },
                                                     { "bp", 2 }, { "bandpass", 2 }, { "band-pass", 2 }, { "band pass", 2 },
                                                     { "notch", 3 } });
            if (choice >= 0)
                c.set ("l1_svf_mode", choice, Note::guessed, "p/fa/1");
            else
                c.missing ("L1 SVF Mode", "p/fa/1 is a code with no known meaning");
        }
        else
            c.missing ("L1 SVF Mode", "not found (p/fa/1)");
    }

    void envelopes (Converter& c)
    {
        // Which envelope is which is an open question in the report: e1 filter, e2 loudness,
        // e3 modulation is its "likely order".
        const int ours[] = { 2, 1, 3 };
        for (int e = 0; e < 3; ++e)
        {
            const std::string base = "p/e" + std::to_string (e + 1) + "/";
            const std::string id = "l1_env" + std::to_string (ours[e]) + "_";
            const std::string label = "L1 Env " + std::to_string (ours[e]) + " ";
            const std::pair<const char*, const char*> times[] = {
                { "delay", "delay" }, { "a", "attack" }, { "h", "hold" }, { "d", "decay" }, { "r", "release" } };
            for (const auto& [theirs, mine] : times)
            {
                double v = 0.0;
                std::string title = label + mine;
                if (c.number (base + theirs, title, v))
                    // The report does not spell out the delay's path name, so that one is a guess.
                    c.set (id + mine, v, std::strcmp (theirs, "delay") == 0 ? Note::guessed : Note::imported, base + theirs);
            }
            c.scaled (base + "s", id + "sustain", 0.0, 1.0, 100.0);
        }
    }

    void lfos (Converter& c)
    {
        for (int l = 0; l < numLfos; ++l)
        {
            const std::string base = "p/l" + std::to_string (l + 1) + "/";
            const std::string id = "l1_lfo" + std::to_string (l + 1) + "_";
            const std::string label = "L1 LFO " + std::to_string (l + 1) + " ";
            if (const Value* w = c.find (base + "w"))
            {
                c.used (base + "w");
                const int choice = namedChoice (*w, { { "sine", 0 }, { "sin", 0 }, { "triangle", 1 }, { "tri", 1 },
                                                      { "saw", 2 }, { "sawtooth", 2 }, { "ramp", 3 },
                                                      { "square", 4 }, { "sqr", 4 }, { "s&h", 5 }, { "sample and hold", 5 } });
                if (choice >= 0)
                    c.set (id + "wave", choice, Note::guessed, base + "w");
                else
                    c.missing (label + "Wave", base + "w is a code with no known meaning");
            }
            else
                c.missing (label + "Wave", "not found (" + base + "w)");

            double rate = 0.0, factor = 1.0;
            if (c.number (base + "f", label + "Rate", rate))
            {
                const Value* m = c.find (base + "fmul");
                if (m != nullptr && m->type == Value::Type::number)
                {
                    c.used (base + "fmul");
                    factor = m->number;
                }
                const double product = rate * factor;
                if (product > 0.0 && std::isfinite (product))
                {
                    c.set (id + "rate", product, Note::guessed,
                           factor == 1.0 ? base + "f" : base + "f times fmul; f alone would be " + show (rate) + " Hz");
                }
                else
                    c.missing (label + "Rate", "the speed is not above zero");
            }
        }
    }

    void fixedModulation (Converter& c)
    {
        struct Fixed { const char* name; ModSource source; ModDest first; };
        const Fixed fixed[] = { { "p/m/l1_p", ModSource::lfo1, ModDest::osc1Pitch },
                                { "p/m/e3_p", ModSource::envelope3, ModDest::osc1Pitch },
                                { "p/m/l3_od", ModSource::lfo3, ModDest::osc1Shape },
                                { "p/m/l3_pd", ModSource::lfo3, ModDest::osc1Width } };
        for (const auto& f : fixed)
        {
            const Value* v = c.find (f.name);
            if (v == nullptr)
            {
                c.missing (std::string ("Fixed modulation ") + f.name, "not found");
                continue;
            }
            c.used (f.name);
            if (v->type != Value::Type::number || v->number < -1.0 || v->number > 1.0)
            {
                c.missing (std::string ("Fixed modulation ") + f.name, "not a number from -1 to 1, as guessed");
                continue;
            }
            for (int o = 0; o < numOscillators; ++o)
                c.route (f.source, static_cast<ModDest> (static_cast<int> (f.first) + o), ModSource::none,
                         v->number * 100.0, f.name);
        }
    }

    void flatten (const Value& v, std::vector<const Value*>& out)
    {
        if (v.type != Value::Type::list)
            out.push_back (&v);
        else
            for (const auto& item : v.items)
                flatten (item, out);
    }

    void matrix (Converter& c)
    {
        const std::string wanted = "matrix_expression_slots";
        const Value* list = nullptr;
        std::string name;
        for (auto it = c.file.values.lower_bound (c.prefix); it != c.file.values.end(); ++it)
        {
            if (it->first.compare (0, c.prefix.size(), c.prefix) != 0)
                break;
            if (it->first.size() >= wanted.size()
                && it->first.compare (it->first.size() - wanted.size(), wanted.size(), wanted) == 0
                && it->second.type == Value::Type::list)
            {
                list = &it->second;
                name = it->first.substr (c.prefix.size());
                break;
            }
        }
        if (list == nullptr)
        {
            c.missing ("Mod matrix", "no matrix_expression_slots list found");
            return;
        }
        c.used (name);
        std::vector<const Value*> flat;
        flatten (*list, flat);
        if (flat.empty() || flat.size() % 7 != 0)
        {
            c.missing ("Mod matrix", "the list is not in groups of seven");
            return;
        }

        const auto source = [] (double code) -> ModSource
        {
            if (code == 6.0)  return ModSource::modWheel;
            if (code == 18.0) return ModSource::lfo1;
            if (code == 19.0) return ModSource::lfo2;
            return ModSource::none;
        };
        // Order: source, source amount, controller, controller amount, transform,
        // transform amount, destination.
        int unknown = 0, unused = 0;
        for (std::size_t at = 0; at < flat.size(); at += 7)
        {
            bool numbers = true;
            for (std::size_t k = 0; k < 7; ++k)
                numbers = numbers && flat[at + k]->type == Value::Type::number;
            if (! numbers) { ++unknown; continue; }
            const double sourceCode = flat[at]->number, amount = flat[at + 1]->number;
            const double viaCode = flat[at + 2]->number, transform = flat[at + 4]->number;
            const double destCode = flat[at + 6]->number;
            if (sourceCode == 48.0 || amount == 0.0) { ++unused; continue; }
            const ModDest dest = destCode == 61.0 ? ModDest::osc1Shape
                               : destCode == 74.0 ? ModDest::osc2Width : ModDest::none;
            const ModSource from = source (sourceCode);
            const bool viaKnown = viaCode == 48.0 || viaCode == 6.0;
            if (from == ModSource::none || dest == ModDest::none || ! viaKnown || transform != 43.0
                || amount < -1.0 || amount > 1.0)
            {
                ++unknown;
                continue;
            }
            c.route (from, dest, viaCode == 6.0 ? ModSource::modWheel : ModSource::none, amount * 100.0, "the mod matrix");
        }
        if (unknown > 0)
            c.note (Note::notImported, "Mod matrix: " + std::to_string (unknown)
                    + " routes use a code, destination or amount with no known meaning");
        if (unused > 0)
            c.note (Note::notImported, "Mod matrix: " + std::to_string (unused) + " slots are empty or have no amount");
    }

    void voice (Converter& c)
    {
        bool mono = false;
        if (c.boolean ("a/mono", mono))
            c.set ("l1_voice_mode", mono ? 1.0 : 0.0, Note::guessed, "a/mono");
        else
            c.missing ("L1 Voice Mode", "no a/mono switch found");
    }

    // What was in the chosen synth and was not used, counted by branch.
    void leftovers (Converter& c)
    {
        struct Group { const char* start; const char* name; int count = 0; };
        Group groups[] = { { "p/seq/", "sequencer" }, { "p/arp/", "arpeggiator" }, { "p/fx/", "effects" },
                           { "p/modmatrix/", "other mod matrix entries" }, { "", "other settings of this synth" } };
        for (auto it = c.file.values.lower_bound (c.prefix); it != c.file.values.end(); ++it)
        {
            if (it->first.compare (0, c.prefix.size(), c.prefix) != 0)
                break;
            if (c.read.count (it->first) != 0)
                continue;
            const std::string name = it->first.substr (c.prefix.size());
            for (auto& g : groups)
                if (name.compare (0, std::strlen (g.start), g.start) == 0)
                {
                    ++g.count;
                    break;
                }
        }
        for (const auto& g : groups)
            if (g.count > 0)
                c.note (Note::notImported, std::to_string (g.count) + " lines: " + g.name + ", not read");
    }
} // namespace

std::string parse (const char* data, std::size_t size, File& file)
{
    file = File {};
    if (data == nullptr || size == 0)
        return "the file is empty";
    if (size > maximumBytes)
        return "the file is larger than 2 MB";
    if (std::memchr (data, 0, size) != nullptr)
        return "it is not a text file";

    std::size_t start = 0;
    while (start < size)
    {
        const void* at = std::memchr (data + start, '\n', size - start);
        const std::size_t end = at == nullptr ? size : static_cast<std::size_t> (static_cast<const char*> (at) - data);
        std::size_t length = end - start;
        if (length > 0 && data[start + length - 1] == '\r')
            --length;
        const std::size_t from = start;
        start = end + 1;
        if (++file.lines > maximumLines)
            return "the file has more than 20,000 lines";
        if (length == 0)
            continue;
        if (length > static_cast<std::size_t> (maximumLineLength))
        {
            ++file.skipped;
            continue;
        }
        const std::string line (data + from, length);
        const std::size_t space = line.find (' ');
        if (line[0] != '/' || space == std::string::npos)
        {
            ++file.skipped;
            continue;
        }
        std::string rest = trimmed (line.substr (space + 1));
        bool raw = false;
        if (rest.size() > 5 && rest.compare (rest.size() - 5, 5, " #raw") == 0)
        {
            raw = true;
            rest = trimmed (rest.substr (0, rest.size() - 5));
        }
        Value value;
        if (! parseValue (rest, value, 0))
        {
            ++file.skipped;
            continue;
        }
        if (raw)
            ++file.raw;
        const auto inserted = file.values.insert_or_assign (line.substr (0, space), std::move (value));
        if (! inserted.second)
            ++file.repeated;
    }
    if (file.values.find ("/p/version") == file.values.end())
        return "it has no /p/version line, so it is not a .m1p preset";
    return {};
}

int Result::count (Note note) const noexcept
{
    return static_cast<int> (std::count_if (report.begin(), report.end(), [note] (const Entry& e) { return e.note == note; }));
}

std::string convert (const File& file, int synthNumber, Result& result)
{
    result = Result {};
    if (synthNumber < 1 || synthNumber > 3)
        return "choose synth 1, 2 or 3";
    Converter c (file, synthNumber, result);
    const std::string layer = c.prefix + "p/";
    const auto first = file.values.lower_bound (layer);
    if (first == file.values.end() || first->first.compare (0, layer.size(), layer) != 0)
        return "the file has no settings for synth " + std::to_string (synthNumber);

    const auto version = file.values.find ("/p/version");
    if (version == file.values.end() || version->second.type != Value::Type::number
        || version->second.number != static_cast<double> (expectedVersion))
        c.note (Note::notImported, "Warning: the file's version is not 14, the only one described so far");

    oscillators (c);
    mixerAndRouting (c);
    filters (c);
    envelopes (c);
    lfos (c);
    fixedModulation (c);
    matrix (c);
    voice (c);
    leftovers (c);
    if (file.skipped > 0)
        c.note (Note::notImported, std::to_string (file.skipped) + " lines of the file could not be read");
    return {};
}
} // namespace synth::m1p
