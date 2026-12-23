#pragma once
// Reads one synth of a .m1p preset file into this synth's one layer (docs/M1P_IMPORT_PLAN.md).
// Read only. The format knowledge comes from one preset described in the owner's report:
// nothing here has been checked against a real file or against the hardware.
// Not for the audio thread: it allocates.
#include "synth/Session.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace synth::m1p
{
constexpr std::size_t maximumBytes = 2 * 1024 * 1024;
constexpr int maximumLines = 20000, maximumLineLength = 65536, maximumListDepth = 4, expectedVersion = 14;

struct Value
{
    enum class Type { text, boolean, number, list, null };
    Type type = Type::null;
    std::string text;
    bool flag = false;
    double number = 0.0;
    std::vector<Value> items;
};

struct File
{
    std::map<std::string, Value> values;          // path to value; a repeated path keeps the last
    int lines = 0, skipped = 0, raw = 0, repeated = 0;
};

// Returns an empty string, or why the whole text was refused (then `file` is not usable).
std::string parse (const char* data, std::size_t size, File& file);

// How a report entry came about.
//   imported:    the owner's report supports the rule ("Likely", so approximate)
//   guessed:     a guessed rule (guessed constants: none of them judged by ear)
//   limited:     the value was outside this synth's range
//   notImported: left at Init
enum class Note { imported, guessed, limited, notImported };

struct Entry
{
    Note note;
    std::string text;      // our own words and numbers only, never text from the file
};

struct Result
{
    ParameterValues values = defaultValues();
    RouteTable routes {};
    std::vector<Entry> report;
    int count (Note) const noexcept;
};

// `synthNumber` is 1, 2 or 3. Returns an empty string, or why nothing can be imported.
std::string convert (const File& file, int synthNumber, Result& result);
} // namespace synth::m1p
