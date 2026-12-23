#include "SessionState.h"

#include "ui/PresetNames.h"

#include <cmath>
#include <locale>
#include <sstream>

namespace session
{
using namespace synth;

namespace
{
    constexpr juce::uint32 wrapperMagic = 0x21324356;    // JUCE's copyXmlToBinary
    constexpr int maximumDepth = 16;                     // we write 3 levels

    // Numbers always use a dot, whatever the computer's language is set to.
    // 9 digits give back the same float; 17 give back the same double.
    juce::String writeNumber (double v, int digits = 9)
    {
        std::ostringstream out;
        out.imbue (std::locale::classic());
        out.precision (digits);
        out << v;
        return juce::String (out.str());
    }

    bool readNumber (const juce::String& text, double& result)
    {
        if (text.isEmpty() || text.length() > 64)
            return false;
        std::istringstream in (text.toStdString());
        in.imbue (std::locale::classic());
        double v = 0.0;
        if (! (in >> std::noskipws >> v) || in.peek() != std::char_traits<char>::eof() || ! std::isfinite (v))
            return false;
        result = v;
        return true;
    }

    bool isDigits (const juce::String& text)
    {
        return text.isNotEmpty() && text.containsOnly ("0123456789");
    }

    ReadResult reject (const char* reason)
    {
        ReadResult r;
        r.reason = reason;
        return r;
    }
}

// JUCE's XML reader calls itself for every nested element and expands entities from a
// DTD, so hostile text is turned away before it gets there. We never write comments,
// CDATA or a DTD, and XML forbids a raw '<' inside an attribute value.
bool isSafeToParse (const char* text, std::size_t size)
{
    int depth = 0;
    std::size_t i = 0;
    while (i < size && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n'))
        ++i;
    if (i + 1 < size && text[i] == '<' && text[i + 1] == '?')        // the XML declaration
    {
        while (i + 1 < size && ! (text[i] == '?' && text[i + 1] == '>'))
            if (text[++i] == '<')
                return false;
        i += 2;
    }
    while (i < size)
    {
        if (text[i] != '<') { ++i; continue; }
        if (i + 1 >= size || text[i + 1] == '!' || text[i + 1] == '?')
            return false;
        const bool closing = text[i + 1] == '/';
        char quote = 0;
        std::size_t j = i + 1;
        for (; j < size; ++j)
        {
            const char c = text[j];
            if (c == '<') return false;
            if (quote != 0) { if (c == quote) quote = 0; }
            else if (c == '"' || c == '\'') quote = c;
            else if (c == '>') break;
        }
        if (j >= size)
            return false;                                           // cut off
        if (closing) --depth;
        else if (text[j - 1] != '/' && ++depth > maximumDepth)
            return false;
        i = j + 1;
    }
    return depth == 0;
}

float readParameterValue (const params::Info& info, const juce::String& text, bool& repaired)
{
    repaired = false;
    if (info.isChoice())
    {
        for (std::size_t i = 0; i < info.choices.size(); ++i)
            if (text == info.choices[i].stored)
                return static_cast<float> (i);
        repaired = true;
        return info.defaultValue;
    }
    double v = 0.0;
    if (! readNumber (text, v))
    {
        repaired = true;
        return info.defaultValue;
    }
    // Limit as a double first: a huge number must not become infinity as a float.
    const double inRange = v < info.minimum ? info.minimum : (v > info.maximum ? info.maximum : v);
    const float result = params::limit (info, static_cast<float> (inRange));
    repaired = std::abs (static_cast<double> (result) - v) > 1.0e-5 * (1.0 + std::abs (v));
    return result;
}

bool readRouteElement (const juce::XmlElement& e, RouteTable& routes)
{
    double layer = 0.0, slot = 0.0;
    if (! readNumber (e.getStringAttribute ("layer"), layer) || ! readNumber (e.getStringAttribute ("slot"), slot))
        return false;
    if (layer != std::floor (layer) || slot != std::floor (slot)
        || layer < 1.0 || layer > numLayers || slot < 1.0 || slot > numRoutes)
        return false;
    const int source = nameIndex (modSourceNames, e.getStringAttribute ("source").toRawUTF8());
    const int dest = nameIndex (modDestNames, e.getStringAttribute ("dest").toRawUTF8());
    const int via = nameIndex (modSourceNames, e.getStringAttribute ("via").toRawUTF8());
    if (source < 0 || dest < 0 || via < 0)
        return false;
    RouteIdentity route { static_cast<ModSource> (source), static_cast<ModDest> (dest), static_cast<ModSource> (via) };
    if (! route.isUsed())
        return false;
    routes[static_cast<std::size_t> (layer) - 1][static_cast<std::size_t> (slot) - 1] = route;
    return true;
}

Version readVersion (const juce::XmlElement& root, int newest)
{
    const juce::String text = root.getStringAttribute ("format");
    const juce::String digits = text.trimCharactersAtStart ("0");
    if (! isDigits (text) || digits.isEmpty())
        return Version::invalid;
    if (digits.length() > 6 || digits.getIntValue() > newest)
        return Version::newer;
    const juce::String engine = root.getStringAttribute ("engine");
    if (isDigits (engine) && (engine.trimCharactersAtStart ("0").length() > 6 || engine.getIntValue() > engineNumber))
        return Version::newer;
    return Version::current;
}

// A wave is stored as base64 of its 16-bit samples, low byte first.
int readWaveElements (const juce::XmlElement& container, SoundData& sound)
{
    int skipped = 0;
    for (const auto* e : container.getChildWithTagNameIterator ("Wave"))
    {
        double layer = 0.0, osc = 0.0, frames = 0.0;
        if (! readNumber (e->getStringAttribute ("layer"), layer) || ! readNumber (e->getStringAttribute ("osc"), osc)
            || ! readNumber (e->getStringAttribute ("frames"), frames)
            || layer != std::floor (layer) || osc != std::floor (osc) || frames != std::floor (frames)
            || layer < 1.0 || layer > numLayers || osc < 1.0 || osc > numOscillators
            || frames < 1.0 || frames > maxWaveFrames)
        {
            ++skipped;
            continue;
        }
        const auto samples = static_cast<std::size_t> (frames) * waveFrameSize;
        const juce::String text = e->getStringAttribute ("data");
        // The length is checked before anything is decoded.
        juce::MemoryOutputStream bytes;
        if (static_cast<std::size_t> (text.length()) != (samples * 2 + 2) / 3 * 4
            || ! juce::Base64::convertFromBase64 (bytes, text) || bytes.getDataSize() != samples * 2)
        {
            ++skipped;
            continue;
        }
        auto wave = std::make_shared<WaveData>();
        wave->samples.resize (samples);
        const auto* from = static_cast<const juce::uint8*> (bytes.getData());
        for (std::size_t i = 0; i < samples; ++i)
            wave->samples[i] = static_cast<std::int16_t> (juce::ByteOrder::littleEndianShort (from + 2 * i));
        sound.waves[static_cast<std::size_t> (waveSlot (static_cast<int> (layer) - 1, static_cast<int> (osc) - 1))]
            = std::move (wave);
    }
    return skipped;
}

int readSnapshotElements (const juce::XmlElement& container, SoundData& sound)
{
    int skipped = 0;
    for (const auto* e : container.getChildWithTagNameIterator ("Snapshot"))
    {
        double slot = 0.0;
        if (! readNumber (e->getStringAttribute ("slot"), slot) || slot != std::floor (slot)
            || slot < 1.0 || slot > numSnapshots)
        {
            ++skipped;
            continue;
        }
        Snapshot snapshot;
        std::array<bool, numLayers> found {};
        for (const auto* l : e->getChildWithTagNameIterator ("Layer"))
        {
            double layer = 0.0;
            if (! readNumber (l->getStringAttribute ("layer"), layer) || layer != std::floor (layer)
                || layer < 1.0 || layer > numLayers)
                continue;
            juce::StringArray parts;
            parts.addTokens (l->getStringAttribute ("values"), " ", {});
            if (parts.size() != numSnapshotValues)
                continue;
            const auto li = static_cast<std::size_t> (layer) - 1;
            bool all = true;
            for (int i = 0; i < numSnapshotValues; ++i)
            {
                double v = 0.0;
                all = all && readNumber (parts[i], v) && std::abs (v) <= 1.0e9;
                snapshot.value[li][static_cast<std::size_t> (i)] = all ? static_cast<float> (v) : 0.0f;
            }
            found[li] = all;
        }
        if (! (found[0] && found[1] && found[2]))
        {
            ++skipped;                                 // half a snapshot is no snapshot
            continue;
        }
        snapshot.captured = true;
        sound.snapshots[static_cast<std::size_t> (slot) - 1] = snapshot;
    }
    return skipped;
}

void addSoundElements (juce::XmlElement& root, const ParameterValues& values, const RouteTable& table64,
                       const SoundData& sound, bool presetOnly)
{
    const auto& table = params::table();
    auto* parameters = root.createNewChildElement ("Parameters");
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        const auto& info = table[i];
        if (presetOnly && ! params::isInPreset (info))
            continue;
        auto* p = parameters->createNewChildElement ("P");
        p->setAttribute ("id", juce::String (info.id));
        const float v = params::limit (info, values[i]);
        p->setAttribute ("value", info.isChoice() ? juce::String (info.choices[static_cast<std::size_t> (v)].stored)
                                                  : writeNumber (v));
    }

    auto* routes = root.createNewChildElement ("Routes");
    for (int l = 0; l < numLayers; ++l)
        for (int r = 0; r < numRoutes; ++r)
        {
            const auto& route = table64[static_cast<std::size_t> (l)][static_cast<std::size_t> (r)];
            if (! route.isUsed())
                continue;
            auto* e = routes->createNewChildElement ("Route");
            e->setAttribute ("layer", l + 1);
            e->setAttribute ("slot", r + 1);
            e->setAttribute ("source", modSourceNames[static_cast<int> (route.source)]);
            e->setAttribute ("dest", modDestNames[static_cast<int> (route.dest)]);
            e->setAttribute ("via", modSourceNames[static_cast<int> (route.via)]);
        }

    juce::XmlElement* waves = nullptr;
    for (int l = 0; l < numLayers; ++l)
        for (int o = 0; o < numOscillators; ++o)
        {
            const auto& wave = sound.waves[static_cast<std::size_t> (waveSlot (l, o))];
            if (wave == nullptr || ! wave->isValid())
                continue;
            if (waves == nullptr)
                waves = root.createNewChildElement ("Waves");
            std::vector<juce::uint8> bytes (wave->samples.size() * 2);
            for (std::size_t i = 0; i < wave->samples.size(); ++i)
            {
                const auto u = static_cast<std::uint16_t> (wave->samples[i]);
                bytes[2 * i] = static_cast<juce::uint8> (u & 0xff);
                bytes[2 * i + 1] = static_cast<juce::uint8> (u >> 8);
            }
            auto* e = waves->createNewChildElement ("Wave");
            e->setAttribute ("layer", l + 1);
            e->setAttribute ("osc", o + 1);
            e->setAttribute ("frames", wave->frames());
            e->setAttribute ("data", juce::Base64::toBase64 (bytes.data(), bytes.size()));
        }

    juce::XmlElement* snapshots = nullptr;
    for (int n = 0; n < numSnapshots; ++n)
    {
        const auto& snapshot = sound.snapshots[static_cast<std::size_t> (n)];
        if (! snapshot.captured)
            continue;
        if (snapshots == nullptr)
            snapshots = root.createNewChildElement ("Snapshots");
        auto* e = snapshots->createNewChildElement ("Snapshot");
        e->setAttribute ("slot", n + 1);
        for (int l = 0; l < numLayers; ++l)
        {
            juce::StringArray parts;
            for (float v : snapshot.value[static_cast<std::size_t> (l)])
                parts.add (writeNumber (std::isfinite (v) ? v : 0.0f));
            auto* layer = e->createNewChildElement ("Layer");
            layer->setAttribute ("layer", l + 1);
            layer->setAttribute ("values", parts.joinIntoString (" "));
        }
    }
}

namespace
{
    // A whole number written in digits only.
    bool readCount (const juce::String& text, int& value)
    {
        if (text.isEmpty() || text.length() > 3 || ! text.containsOnly ("0123456789"))
            return false;
        value = text.getIntValue();
        return true;
    }

    // One <Map>. False if it is not used: damaged, reserved, unknown, a repeat of a
    // controller or a control already mapped, or one too many.
    bool readMappingElement (const juce::XmlElement& e, synth::controllers::Table& table)
    {
        synth::controllers::Mapping mapping;
        if (! e.hasTagName ("Map") || ! readCount (e.getStringAttribute ("channel"), mapping.channel)
            || ! readCount (e.getStringAttribute ("cc"), mapping.controller))
            return false;
        mapping.parameter = params::indexOf (e.getStringAttribute ("param").toStdString());
        if (! mapping.isValid() || table.indexOf (mapping.channel, mapping.controller) >= 0
            || table.indexOfParameter (mapping.parameter) >= 0)
            return false;
        return table.add (mapping).outcome == synth::controllers::AddOutcome::added;
    }
}

juce::String toXmlText (const Data& data)
{
    juce::XmlElement root ("PolySynthState");
    root.setAttribute ("format", formatNumber);
    root.setAttribute ("engine", engineNumber);
    addSoundElements (root, data.values, data.routes, data.sound, false);

    if (data.controls.count > 0)
    {
        auto* list = root.createNewChildElement ("Controllers");
        for (int i = 0; i < data.controls.count; ++i)
        {
            const auto& mapping = data.controls.items[static_cast<std::size_t> (i)];
            if (! mapping.isValid())
                continue;
            auto* e = list->createNewChildElement ("Map");
            e->setAttribute ("channel", mapping.channel);
            e->setAttribute ("cc", mapping.controller);
            e->setAttribute ("param", juce::String (params::table()[static_cast<std::size_t> (mapping.parameter)].id));
        }
    }

    auto* settings = root.createNewChildElement ("Session");
    settings->setAttribute ("voicePool", data.voicePool);
    settings->setAttribute ("offlineQuality", data.offlineFourTimes ? "4x" : "same");
    settings->setAttribute ("screenScale", writeNumber (data.screenScale, 17));
    settings->setAttribute ("presetName", juce::String::fromUTF8 (data.presetName.c_str()));
    settings->setAttribute ("presetModified", data.presetModified ? "yes" : "no");
    return root.toString (juce::XmlElement::TextFormat().singleLine());
}

void write (const Data& data, juce::MemoryBlock& destination)
{
    const juce::String text = toXmlText (data);
    const auto length = text.getNumBytesAsUTF8();
    destination.reset();
    juce::MemoryOutputStream out (destination, false);
    out.writeInt (static_cast<int> (wrapperMagic));
    out.writeInt (static_cast<int> (length));
    out.write (text.toRawUTF8(), length);
    out.writeByte (0);
}

ReadResult read (const void* bytes, int size)
{
    if (bytes == nullptr || size <= 0)
        return reject ("the saved data is empty");
    if (size > maximumBytes)
        return reject ("the saved data is larger than 32 MB");
    if (size <= 8 || juce::ByteOrder::littleEndianInt (bytes) != wrapperMagic)
        return reject ("the data is not a saved session of this synth");
    const auto* start = static_cast<const char*> (bytes) + 8;
    const auto length = juce::ByteOrder::littleEndianInt (static_cast<const char*> (bytes) + 4);
    if (length == 0 || length > static_cast<juce::uint32> (size - 8))
        return reject ("the saved data is cut off");
    for (juce::uint32 i = 0; i < length; ++i)
        if (start[i] == 0)
            return reject ("the saved data is damaged");
    if (! juce::CharPointer_UTF8::isValidString (start, static_cast<int> (length)))
        return reject ("the saved data is damaged");
    if (! isSafeToParse (start, length))
        return reject ("the saved data is damaged or cut off");

    const auto xml = juce::parseXML (juce::String::fromUTF8 (start, static_cast<int> (length)));
    if (xml == nullptr || ! xml->hasTagName ("PolySynthState"))
        return reject ("the data is not a saved session of this synth");
    const Version version = readVersion (*xml, formatNumber);
    if (version == Version::invalid)
        return reject ("the data is not a saved session of this synth");
    if (version == Version::newer)
    {
        ReadResult r;
        r.status = Status::newerFormat;
        r.reason = "it was saved by a newer version";
        return r;
    }

    const auto& table = params::table();
    ReadResult result;
    result.status = Status::loaded;
    Data& data = result.data;
    data.hasPresetFields = false;
    for (const auto* container : xml->getChildIterator())
    {
        if (container->hasTagName ("Parameters"))
        {
            for (const auto* p : container->getChildWithTagNameIterator ("P"))
            {
                const int index = params::indexOf (p->getStringAttribute ("id").toStdString());
                if (index < 0)
                    continue;                                  // unknown ID: ignored
                const auto i = static_cast<std::size_t> (index);
                bool repaired = false;
                data.values[i] = readParameterValue (table[i], p->getStringAttribute ("value"), repaired);
            }
        }
        else if (container->hasTagName ("Routes"))
        {
            for (const auto* e : container->getChildWithTagNameIterator ("Route"))
                readRouteElement (*e, data.routes);
        }
        else if (container->hasTagName ("Waves"))
            readWaveElements (*container, data.sound);
        else if (container->hasTagName ("Snapshots"))
            readSnapshotElements (*container, data.sound);
        else if (container->hasTagName ("Controllers"))
        {
            for (const auto* e : container->getChildIterator())
                result.skippedMappings += readMappingElement (*e, data.controls) ? 0 : 1;
        }
        else if (container->hasTagName ("Session"))
        {
            double v = 0.0;
            data.voicePool = 16;
            if (readNumber (container->getStringAttribute ("voicePool"), v) && (v == 8.0 || v == 16.0 || v == 32.0))
                data.voicePool = static_cast<int> (v);
            data.offlineFourTimes = container->getStringAttribute ("offlineQuality") == "4x";
            data.screenScale = 1.0;
            if (readNumber (container->getStringAttribute ("screenScale"), v))
                data.screenScale = v < 0.75 ? 0.75 : (v > 2.0 ? 2.0 : v);
            const std::string name = container->getStringAttribute ("presetName").toStdString();
            data.presetName = ui::presetNameProblem (name).empty() ? ui::trimmedName (name) : std::string();
            data.presetModified = container->getStringAttribute ("presetModified") == "yes";
            data.hasPresetFields = container->hasAttribute ("presetModified");
        }
    }
    return result;
}
} // namespace session
