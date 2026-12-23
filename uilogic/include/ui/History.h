#pragma once
// Undo and redo (docs/PHASE_3_PLAN.md section 3). No JUCE, so it can be tested alone.
//
// A step remembers ONLY what it changed, with the old and new values. Undo puts the old
// values of those items back and leaves everything else as it is now. This class never
// touches the sound: it hands the step back and the caller applies it.
// Not thread-safe: the caller guards it.
#include "synth/Session.h"

#include <string>
#include <utility>
#include <vector>

namespace ui
{
constexpr int historyLimit = 100;                  // steps kept (a guess)
constexpr double mergeWindowSeconds = 0.5;         // wheel and arrow keys (a guess)

// The preset name and the sound it is compared with for the "modified" mark.
struct PresetMark
{
    std::string name;                              // empty: Init
    std::string file;                              // full path it was loaded from or saved to, or empty
    bool hasReference = true;                      // false: counts as modified until a load or save
    synth::ParameterValues values = synth::defaultValues();
    synth::RouteTable routes {};
    synth::SoundData sound;

    bool operator== (const PresetMark& o) const noexcept
    {
        if (name != o.name || file != o.file || hasReference != o.hasReference)
            return false;
        return ! hasReference || (values == o.values && routes == o.routes && sound == o.sound);
    }
    bool operator!= (const PresetMark& o) const noexcept { return ! (*this == o); }
};

struct ParameterChange
{
    int index = 0;
    float before = 0.0f, after = 0.0f;
};

struct RouteChange
{
    int layer = 0, slot = 0;
    synth::RouteIdentity before {}, after {};
};

struct WaveChange
{
    int slot = 0;                                  // synth::waveSlot
    std::shared_ptr<const synth::WaveData> before, after;
};

struct SnapshotChange
{
    int index = 0;                                 // 0..3
    synth::Snapshot before {}, after {};
};

struct Step
{
    std::string name;                              // for the tooltips
    std::vector<ParameterChange> parameters;
    std::vector<RouteChange> routes;
    std::vector<WaveChange> waves;
    std::vector<SnapshotChange> snapshots;
    bool markChanged = false;
    PresetMark markBefore, markAfter;
    bool soundSwitch = false;                      // preset load or Init: undo switches too

    bool isEmpty() const noexcept
    {
        return parameters.empty() && routes.empty() && waves.empty() && snapshots.empty() && ! markChanged;
    }
};

class History
{
public:
    // Adds a step and drops the redo steps. A step that changed nothing is ignored.
    void push (Step step)
    {
        if (step.isEmpty())
            return;
        undone.clear();
        done.push_back (std::move (step));
        if (static_cast<int> (done.size()) > historyLimit)
            done.erase (done.begin());
        mergeParameter = -1;
    }

    // A wheel notch or arrow key on one parameter. Joins the previous such step on the
    // same parameter when less than the merge window has passed. If the joined step ends
    // where it began, it disappears.
    void pushMergeable (const std::string& name, ParameterChange change, double seconds)
    {
        const bool changes = change.before != change.after;
        if (mergeParameter == change.index && undone.empty() && ! done.empty()
            && seconds - mergeTime < mergeWindowSeconds && seconds >= mergeTime)
        {
            mergeTime = seconds;
            if (! changes)
                return;
            auto& top = done.back().parameters.front();
            top.after = change.after;
            if (top.after == top.before)
            {
                done.pop_back();
                mergeParameter = -1;
            }
            return;
        }
        if (! changes)
            return;
        Step step;
        step.name = name;
        step.parameters.push_back (change);
        push (std::move (step));
        mergeParameter = change.index;
        mergeTime = seconds;
    }

    bool canUndo() const noexcept          { return ! done.empty(); }
    bool canRedo() const noexcept          { return ! undone.empty(); }
    std::string undoName() const           { return done.empty() ? std::string() : done.back().name; }
    std::string redoName() const           { return undone.empty() ? std::string() : undone.back().name; }
    int undoSteps() const noexcept         { return static_cast<int> (done.size()); }
    int redoSteps() const noexcept         { return static_cast<int> (undone.size()); }

    // Moves the newest step to the redo side and returns it. False if there is none.
    bool undo (Step& step)
    {
        if (done.empty())
            return false;
        step = done.back();
        undone.push_back (std::move (done.back()));
        done.pop_back();
        mergeParameter = -1;
        return true;
    }

    bool redo (Step& step)
    {
        if (undone.empty())
            return false;
        step = undone.back();
        done.push_back (std::move (undone.back()));
        undone.pop_back();
        mergeParameter = -1;
        return true;
    }

    void clear()
    {
        done.clear();
        undone.clear();
        mergeParameter = -1;
    }

private:
    std::vector<Step> done, undone;
    int mergeParameter = -1;
    double mergeTime = 0.0;
};
} // namespace ui
