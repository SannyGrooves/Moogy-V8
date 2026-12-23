#include "ui/PresetNames.h"

#include <cstdint>

namespace ui
{
namespace
{
    // Reads one UTF-8 character. False if the bytes are not valid UTF-8.
    bool nextCharacter (const std::string& s, std::size_t& i, std::uint32_t& code)
    {
        const auto first = static_cast<unsigned char> (s[i]);
        int extra = 0;
        std::uint32_t smallest = 0;
        if (first < 0x80)                { code = first; }
        else if ((first & 0xE0) == 0xC0) { code = first & 0x1Fu; extra = 1; smallest = 0x80; }
        else if ((first & 0xF0) == 0xE0) { code = first & 0x0Fu; extra = 2; smallest = 0x800; }
        else if ((first & 0xF8) == 0xF0) { code = first & 0x07u; extra = 3; smallest = 0x10000; }
        else return false;
        if (i + static_cast<std::size_t> (extra) >= s.size())
            return false;
        for (int k = 1; k <= extra; ++k)
        {
            const auto b = static_cast<unsigned char> (s[i + static_cast<std::size_t> (k)]);
            if ((b & 0xC0) != 0x80)
                return false;
            code = (code << 6) | (b & 0x3Fu);
        }
        i += static_cast<std::size_t> (extra) + 1;
        return code >= smallest && code <= 0x10FFFF && ! (code >= 0xD800 && code <= 0xDFFF);
    }

    // CON, NUL, COM1 and so on, with or without something after a dot.
    bool isReservedByWindows (const std::string& name)
    {
        std::string stem = name.substr (0, name.find ('.'));
        while (! stem.empty() && stem.back() == ' ')
            stem.pop_back();
        for (auto& c : stem)
            if (c >= 'a' && c <= 'z')
                c = static_cast<char> (c - 'a' + 'A');
        for (const char* reserved : { "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$" })
            if (stem == reserved)
                return true;
        if (stem.size() >= 4 && (stem.compare (0, 3, "COM") == 0 || stem.compare (0, 3, "LPT") == 0))
        {
            const std::string number = stem.substr (3);
            if (number.size() == 1 && number[0] >= '0' && number[0] <= '9')
                return true;
            // Superscript one, two and three count too.
            if (number == "\xC2\xB9" || number == "\xC2\xB2" || number == "\xC2\xB3")
                return true;
        }
        return false;
    }
}

std::string trimmedName (const std::string& s)
{
    const auto from = s.find_first_not_of (" \t");
    if (from == std::string::npos)
        return {};
    return s.substr (from, s.find_last_not_of (" \t") - from + 1);
}

std::string presetNameProblem (const std::string& utf8)
{
    const std::string name = trimmedName (utf8);
    if (name.empty())
        return "Type a name";
    int length = 0;
    for (std::size_t i = 0; i < name.size(); ++length)
    {
        std::uint32_t c = 0;
        if (! nextCharacter (name, i, c))
            return "The name has characters that cannot be read";
        if (c < 0x20 || (c >= 0x7F && c <= 0x9F))
            return "The name has a control character";
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            return "A name cannot contain / \\ : * ? \" < > or |";
    }
    if (length > maxPresetNameLength)
        return "A name can have at most " + std::to_string (maxPresetNameLength) + " characters";
    if (name.front() == '.' || name.back() == '.')
        return "A name cannot start or end with a dot";
    if (isReservedByWindows (name))
        return "Windows reserves this name";
    return {};
}
} // namespace ui
