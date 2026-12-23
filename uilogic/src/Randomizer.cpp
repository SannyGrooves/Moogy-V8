#include "ui/Randomizer.h"

#include "synth/Parameters.h"
#include "ui/Layout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace ui
{
using synth::ModDest;
using synth::ModSource;
using synth::params::Field;
using synth::params::Info;

namespace
{
    // The list of section 3 of the plan. Everything not here is left alone.
    bool mayChange (Field f) noexcept
    {
        switch (f)
        {
            case Field::oscShape:          case Field::oscWidth:        case Field::oscPosition:  case Field::oscFm:
            case Field::mixerDrive:
            case Field::filterCutoff:      case Field::filterResonance: case Field::filterKeyTracking:
            case Field::filterEnvelope:    case Field::filterFm:
            case Field::envHold:           case Field::envAttack:       case Field::envDecay:
            case Field::envSustain:        case Field::envRelease:
            case Field::lfoRate:           case Field::lfoVariation:    case Field::detune:       case Field::routeDepth:
            case Field::saturationDrive:   case Field::saturationMix:
            case Field::lowPassCutoff:     case Field::lowPassResonance:
            case Field::ringFrequency:     case Field::ringMix:
            case Field::phaserRate:        case Field::phaserDepth:     case Field::phaserFeedback: case Field::phaserMix:
            case Field::delayTime:         case Field::delayFeedback:   case Field::delayMix:
            case Field::delay2Time:        case Field::delay2Feedback:  case Field::delay2Mix:   case Field::delay2ModDepth:
            case Field::chorusRate:        case Field::chorusDepth:     case Field::chorusFeedback: case Field::chorusMix:
            case Field::tubeSaturation:    case Field::tubeWarmth:      case Field::tubeColour:
            case Field::reverbDecay:       case Field::reverbMix:
                return true;
            default:
                return false;
        }
    }

    bool isPitchLevelOrPan (ModDest d) noexcept
    {
        return d == ModDest::osc1Pitch || d == ModDest::osc2Pitch || d == ModDest::osc3Pitch || d == ModDest::osc1Level
               || d == ModDest::osc2Level || d == ModDest::osc3Level || d == ModDest::noiseLevel
               || d == ModDest::ampLevel || d == ModDest::pan;
    }
    bool isCutoff (ModDest d) noexcept  { return d == ModDest::svfCutoff || d == ModDest::ladderCutoff; }

    // The values of one press's starting sound, looked up by name.
    struct Sound
    {
        const synth::ParameterValues& v;
        const synth::RouteTable& routes;

        float of (int layer, const std::string& name) const
        {
            const std::string id = layer < 0 ? "global_" + name : "l" + std::to_string (layer + 1) + "_" + name;
            const int at = synth::params::indexOf (id);
            return at < 0 ? 0.0f : v[static_cast<std::size_t> (at)];
        }

        // A route that does something: wired, and with a depth other than zero.
        template <typename Wanted>
        bool anyRoute (int layer, Wanted wanted) const
        {
            for (int r = 0; r < synth::numRoutes; ++r)
            {
                const auto& route = routes[static_cast<std::size_t> (layer)][static_cast<std::size_t> (r)];
                const std::string number = (r + 1 < 10 ? "route0" : "route") + std::to_string (r + 1) + "_depth";
                if (route.isUsed() && wanted (route) && of (layer, number) != 0.0f)
                    return true;
            }
            return false;
        }

        bool layerHeard (int layer) const
        {
            bool anySolo = false;
            for (int l = 0; l < synth::numLayers; ++l)
                anySolo = anySolo || (of (l, "on") >= 0.5f && of (l, "solo") >= 0.5f);
            return of (layer, "on") >= 0.5f && of (layer, "mute") < 0.5f && (! anySolo || of (layer, "solo") >= 0.5f);
        }
    };

    bool mayTurn (const Info& info, int parameter, const Sound& s)
    {
        if (! mayChange (info.field) || info.isStepped() || ! synth::params::isInPreset (info))
            return false;
        if (! inactiveReason (parameter, s.v).empty())
            return false;
        const int layer = info.layer;
        if (layer < 0)
            return true;                                           // the reverb; inactiveReason covered "off"
        if (! s.layerHeard (layer))
            return false;
        switch (info.field)
        {
            case Field::routeDepth:
            {
                const auto& route = s.routes[static_cast<std::size_t> (layer)][static_cast<std::size_t> (info.index)];
                return route.isUsed() && ! isPitchLevelOrPan (route.dest)
                       && s.v[static_cast<std::size_t> (parameter)] != 0.0f;
            }
            case Field::oscShape:
            case Field::oscWidth:
            case Field::oscPosition:
            case Field::oscFm:
            {
                // An oscillator nobody can hear: zero level, and no route raises it.
                const auto level = static_cast<ModDest> (static_cast<int> (ModDest::osc1Level) + info.index);
                return s.of (layer, "osc" + std::to_string (info.index + 1) + "_level") > 0.0f
                       || s.anyRoute (layer, [level] (const synth::RouteIdentity& r) { return r.dest == level; });
            }
            case Field::envHold:
            case Field::envAttack:
            case Field::envDecay:
            case Field::envSustain:
            case Field::envRelease:
            {
                if (info.index == 0)
                    return true;
                const auto source = static_cast<ModSource> (static_cast<int> (ModSource::envelope1) + info.index);
                const bool routed = s.anyRoute (layer, [source] (const synth::RouteIdentity& r)
                                                       { return r.source == source || r.via == source; });
                if (info.index == 1)                               // wired to both cutoffs by its amount knobs
                    return routed || s.of (layer, "svf_on") >= 0.5f || s.of (layer, "ladder_on") >= 0.5f;
                return routed;
            }
            case Field::lfoRate:
            case Field::lfoVariation:
            {
                const auto source = static_cast<ModSource> (static_cast<int> (ModSource::lfo1) + info.index);
                return s.anyRoute (layer, [source] (const synth::RouteIdentity& r)
                                          { return r.source == source || r.via == source; });
            }
            default:
                return true;
        }
    }

    // Section 4 of the plan: how far a press may push a control, in plain values.
    void safeRange (const Info& info, const Sound& s, float& low, float& high)
    {
        low = info.minimum;
        high = info.maximum;
        switch (info.field)
        {
            case Field::filterCutoff:
            {
                if (info.index == 1)
                {
                    low = 200.0f;
                    break;
                }
                const int mode = static_cast<int> (s.of (info.layer, "svf_mode"));      // LP, HP, BP, notch
                if (mode == 1) high = 1000.0f;
                else low = 200.0f;
                if (mode == 2) high = 4000.0f;
                break;
            }
            case Field::lowPassCutoff:     low = 500.0f; break;
            case Field::filterResonance:
            case Field::lowPassResonance:  high = 85.0f; break;
            case Field::filterEnvelope:    low = -5.0f; break;
            case Field::envHold:
            case Field::envAttack:         high = info.index == 0 ? 2.0f : 4.0f; break;
            case Field::envDecay:          if (info.index == 0) low = 0.1f; break;
            case Field::envRelease:        high = info.index == 0 ? 4.0f : 8.0f; break;
            case Field::routeDepth:
                if (isCutoff (s.routes[static_cast<std::size_t> (info.layer)][static_cast<std::size_t> (info.index)].dest))
                {
                    low = -60.0f;
                    high = 60.0f;
                }
                break;
            case Field::delayFeedback:
            case Field::delay2Feedback:
            case Field::phaserFeedback:
            case Field::chorusFeedback:    low = std::max (info.minimum, -70.0f); high = 70.0f; break;
            case Field::delayMix:
            case Field::delay2Mix:         high = 70.0f; break;
            case Field::ringMix:           high = 75.0f; break;
            case Field::reverbDecay:       high = 8.0f; break;
            case Field::reverbMix:         high = 60.0f; break;
            default:                       break;
        }
    }
}

double limitRandomAmount (double amount) noexcept
{
    if (! std::isfinite (amount))
        return defaultRandomAmount;
    return amount < minRandomAmount ? minRandomAmount : (amount > maxRandomAmount ? maxRandomAmount : amount);
}

double randomAmountAt (double position) noexcept
{
    if (! std::isfinite (position))
        return defaultRandomAmount;
    if (position <= 0.0) return minRandomAmount;
    if (position >= 1.0) return maxRandomAmount;
    return limitRandomAmount (minRandomAmount * std::pow (maxRandomAmount / minRandomAmount, position));
}

double randomPositionOf (double amount) noexcept
{
    const double a = limitRandomAmount (amount);
    return std::log (a / minRandomAmount) / std::log (maxRandomAmount / minRandomAmount);
}

std::string formatRandomAmount (double amount)
{
    char text[32];
    std::snprintf (text, sizeof (text), "%.1f%%", 100.0 * limitRandomAmount (amount));
    for (char* c = text; *c != 0; ++c)
        if (*c == ',')
            *c = '.';
    return text;
}

bool parseRandomAmount (const std::string& typed, double& amount)
{
    double value = 0.0, place = 0.1;
    std::size_t i = 0;
    const auto spaces = [&] { while (i < typed.size() && typed[i] == ' ') ++i; };
    if (typed.size() > 40)
        return false;
    spaces();
    int digits = 0;
    for (; i < typed.size() && typed[i] >= '0' && typed[i] <= '9'; ++i, ++digits)
        value = value * 10.0 + (typed[i] - '0');
    if (i < typed.size() && (typed[i] == '.' || typed[i] == ','))
        for (++i; i < typed.size() && typed[i] >= '0' && typed[i] <= '9'; ++i, ++digits, place *= 0.1)
            value += (typed[i] - '0') * place;
    spaces();
    if (i < typed.size() && typed[i] == '%')
        ++i;
    spaces();
    if (digits == 0 || i != typed.size() || ! std::isfinite (value))
        return false;
    amount = limitRandomAmount (value / 100.0);
    return true;
}

bool randomizerMayTurn (int parameter, const synth::ParameterValues& values, const synth::RouteTable& routes)
{
    if (parameter < 0 || parameter >= synth::params::count)
        return false;
    return mayTurn (synth::params::table()[static_cast<std::size_t> (parameter)], parameter, { values, routes });
}

std::vector<std::pair<int, float>> randomize (const synth::ParameterValues& values, const synth::RouteTable& routes,
                                              double amount, std::uint32_t seed)
{
    namespace params = synth::params;
    const double furthest = limitRandomAmount (amount);
    const Sound sound { values, routes };
    // mt19937 gives the same numbers everywhere; the standard distributions do not.
    std::mt19937 chance (seed);
    std::vector<std::pair<int, float>> changes;
    const auto& table = params::table();
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        const auto& info = table[i];
        if (! mayTurn (info, static_cast<int> (i), sound))
            continue;
        const float before = values[i];
        const double from = params::toNormalised (info, before);
        const double unit = static_cast<double> (chance()) / 4294967295.0;          // 0..1
        double to = from + (2.0 * unit - 1.0) * furthest;
        if (to < 0.0) to = -to;                                                     // bounce off the ends
        if (to > 1.0) to = 2.0 - to;

        float low = 0.0f, high = 0.0f;
        safeRange (info, sound, low, high);
        float next = params::limit (info, params::fromNormalised (info, static_cast<float> (to)));
        // A safe limit never moves a control that is already past it.
        next = std::max (next, std::min (low, before));
        next = std::min (next, std::max (high, before));

        // Rounding must not carry a control past the amount: step back towards the start
        // until the knob's own position is within it.
        for (int tries = 0; tries < 40 && std::abs (static_cast<double> (params::toNormalised (info, next)) - from) > furthest;
             ++tries)
            next = before + (next - before) * (tries < 30 ? 0.999f : 0.5f);
        if (std::abs (static_cast<double> (params::toNormalised (info, next)) - from) > furthest)
            next = before;
        if (next != before)
            changes.emplace_back (static_cast<int> (i), next);
    }
    return changes;
}
} // namespace ui
