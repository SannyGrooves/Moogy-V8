#include "ui/ValueText.h"

#include <cmath>
#include <cstdio>

namespace ui
{
using synth::params::Info;
using synth::params::Unit;

namespace
{
    // printf uses the current locale's decimal mark; always show a dot.
    std::string number (const char* format, double v)
    {
        char buffer[48];
        std::snprintf (buffer, sizeof (buffer), format, v);
        std::string s (buffer);
        for (char& c : s)
            if (c == ',')
                c = '.';
        if (s.size() > 1 && s[0] == '-' && s.find_first_not_of ("-0.") == std::string::npos)
            s.erase (0, 1);                              // no "-0"
        return s;
    }

    std::string lower (std::string s)
    {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char> (c - 'A' + 'a');
        return s;
    }

    std::string trimmed (const std::string& s)
    {
        const auto from = s.find_first_not_of (" \t\r\n");
        if (from == std::string::npos)
            return {};
        return s.substr (from, s.find_last_not_of (" \t\r\n") - from + 1);
    }

    // Reads [+-]digits[.digits] from the start of s. `used` is the number of characters read.
    bool readNumber (const std::string& s, double& out, std::size_t& used)
    {
        std::size_t i = 0;
        bool negative = false;
        if (i < s.size() && (s[i] == '+' || s[i] == '-'))
            negative = s[i++] == '-';
        double v = 0.0, place = 0.1;
        int digits = 0;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i, ++digits)
            v = v * 10.0 + (s[i] - '0');
        if (i < s.size() && (s[i] == '.' || s[i] == ','))
            for (++i; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i, ++digits, place *= 0.1)
                v += (s[i] - '0') * place;
        if (digits == 0 || ! std::isfinite (v))
            return false;
        out = negative ? -v : v;
        used = i;
        return true;
    }
}

std::string shownUnit (const Info& info, float value)
{
    switch (info.unit)
    {
        case Unit::percent:
        case Unit::lean:         return "%";
        case Unit::semitones:    return "st";
        case Unit::hertz:        return value < 999.5f ? "Hz" : "kHz";
        case Unit::seconds:      return value < 0.9995f ? "ms" : "s";
        case Unit::cents:        return "ct";
        case Unit::decibels:     return "dB";
        case Unit::ceilingDb:    return "dBFS";
        case Unit::milliseconds: return "ms";
        case Unit::bpm:          return "BPM";
        case Unit::ratio:        return ":1";
        case Unit::note:
        case Unit::voices:
        case Unit::none:         break;
    }
    return {};
}

std::string formatValue (const Info& info, float raw)
{
    const float v = synth::params::limit (info, raw);
    if (info.isChoice())
        return info.choices[static_cast<std::size_t> (v)].label;

    const std::string unit = shownUnit (info, v);
    switch (info.unit)
    {
        case Unit::percent:
            return number (std::abs (v - std::round (v)) < 0.05f ? "%.0f" : "%.1f", v) + "%";
        case Unit::semitones:
            if (info.isStepped()) return number ("%.0f", v) + " st";
            if (std::abs (v) < 0.005f) return "0.00 st";
            return number ("%+.2f", v) + " st";
        case Unit::hertz:
            if (unit == "kHz") return number (v < 9995.0f ? "%.2f" : "%.1f", v / 1000.0) + " kHz";
            return number (v < 9.995f ? "%.2f" : (v < 99.95f ? "%.1f" : "%.0f"), v) + " Hz";
        case Unit::seconds:
            // Anything that would read "0.0 ms" is shown as "0 ms", the same as zero itself.
            if (unit == "ms") return number (v < 0.00005f || v >= 0.00995f ? "%.0f" : "%.1f", v * 1000.0) + " ms";
            return number (v < 9.995f ? "%.2f" : "%.1f", v) + " s";
        case Unit::cents:
            return number ("%.1f", v) + " ct";
        case Unit::lean:
            if (std::abs (v) < 0.5f) return "Flat";
            return std::string (v < 0.0f ? "LO " : "HI ") + number ("%.0f", std::abs (v)) + "%";
        case Unit::decibels:
            if (v <= -59.95f) return "Off";
            return (std::abs (v) < 0.05f ? std::string ("0.0") : number ("%+.1f", v)) + " dB";
        case Unit::ceilingDb:
            return number ("%.1f", v) + " dBFS";
        case Unit::milliseconds:
            return number ("%.0f", v) + " ms";
        case Unit::bpm:
            return number (std::abs (v - std::round (v)) < 0.05f ? "%.0f" : "%.1f", v) + " BPM";
        case Unit::ratio:
            return number ("%.1f", v) + ":1";
        case Unit::note:
        {
            // MIDI note 60 is shown as C4. Hosts differ; the number is shown too.
            static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int n = static_cast<int> (v);
            return std::string (names[n % 12]) + std::to_string (n / 12 - 1) + " (" + std::to_string (n) + ")";
        }
        case Unit::voices:
        case Unit::none:
            break;
    }
    return number ("%.0f", v);
}

bool parseValue (const Info& info, const std::string& typed, float currentValue, float& result)
{
    const std::string text = lower (trimmed (typed));
    if (text.empty() || text.size() > 40)
        return false;

    if (info.isChoice())
    {
        for (std::size_t i = 0; i < info.choices.size(); ++i)
            if (text == lower (info.choices[i].label) || text == info.choices[i].stored)
            {
                result = static_cast<float> (i);
                return true;
            }
        return false;
    }
    if (info.unit == Unit::lean)
    {
        // "Flat", "LO 40%", "HI 25%", or a plain number from -100 to 100.
        if (text == "flat")
        {
            result = 0.0f;
            return true;
        }
        const std::string side = text.substr (0, 2);
        if (side == "lo" || side == "hi")
        {
            double amount = 0.0;
            std::size_t read = 0;
            const std::string rest = trimmed (text.substr (2));
            if (! readNumber (rest, amount, read) || amount < 0.0)
                return false;
            const std::string after = trimmed (rest.substr (read));
            if (! after.empty() && after != "%")
                return false;
            amount = amount > 1.0e12 ? 1.0e12 : amount;
            result = synth::params::limit (info, static_cast<float> (side == "lo" ? -amount : amount));
            return true;
        }
    }
    if (info.unit == Unit::decibels && text == "off")
    {
        result = info.minimum;
        return true;
    }

    if (info.unit == Unit::note)
    {
        // The shown text ("c4 (60)"), a note name or a plain number.
        for (int n = 0; n <= 127; ++n)
        {
            const std::string shown = lower (formatValue (info, static_cast<float> (n)));
            if (text == shown || text == shown.substr (0, shown.find (' ')))
            {
                result = static_cast<float> (n);
                return true;
            }
        }
    }

    double v = 0.0;
    std::size_t used = 0;
    if (! readNumber (text, v, used))
        return false;
    const std::string unit = trimmed (text.substr (used));
    const std::string shown = lower (shownUnit (info, currentValue));
    const std::string effective = unit.empty() ? shown : unit;

    switch (info.unit)
    {
        case Unit::percent:
        case Unit::lean:
            if (effective != "%") return false;
            break;
        case Unit::semitones:
            if (effective != "st") return false;
            break;
        case Unit::hertz:
            if (effective == "khz" || effective == "k") v *= 1000.0;
            else if (effective != "hz") return false;
            break;
        case Unit::seconds:
            if (effective == "ms") v /= 1000.0;
            else if (effective != "s") return false;
            break;
        case Unit::cents:
            if (effective != "ct" && effective != "cents") return false;
            break;
        case Unit::decibels:
        case Unit::ceilingDb:
            if (effective != "db" && effective != "dbfs") return false;
            break;
        case Unit::milliseconds:
            if (effective == "s") v *= 1000.0;
            else if (effective != "ms") return false;
            break;
        case Unit::bpm:
            if (! unit.empty() && unit != "bpm") return false;
            break;
        case Unit::ratio:
            if (! unit.empty() && unit != ":1") return false;
            break;
        case Unit::note:
        case Unit::voices:
        case Unit::none:
            if (! unit.empty()) return false;
            break;
    }
    // A huge finite number is out of range, so it is limited like any other.
    v = v < -1.0e12 ? -1.0e12 : (v > 1.0e12 ? 1.0e12 : v);
    result = synth::params::limit (info, static_cast<float> (v));
    return true;
}
} // namespace ui
