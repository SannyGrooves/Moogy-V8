#pragma once
// Gesture maths in host positions (0..1). HOW TO CHANGE the feel: edit these constants.
#include "synth/Parameters.h"

#include <cmath>

namespace ui
{
constexpr double dragPixelsFullRange = 200.0;     // screen pixels for the whole range
constexpr double fineFactor = 0.1;                // with Shift
constexpr double wheelStepSize = 0.01;
constexpr double smoothWheelPerStep = 0.1;        // trackpad travel that makes one step

inline double clampPosition (double n) noexcept { return n < 0.0 ? 0.0 : (n > 1.0 ? 1.0 : n); }

// The caller keeps the unrounded position during a drag, so stepped controls move evenly
// and pressing or releasing Shift never makes the value jump. Upwards is negative pixels.
inline double dragBy (double position, double movedDownPixels, bool fine) noexcept
{
    return clampPosition (position - movedDownPixels / dragPixelsFullRange * (fine ? fineFactor : 1.0));
}

// One wheel notch or arrow key press. direction is +1 or -1.
inline double stepBy (const synth::params::Info& info, double position, int direction, bool fine) noexcept
{
    if (info.isStepped())
    {
        const int last = info.numSteps() - 1;
        int index = static_cast<int> (std::lround (clampPosition (position) * last)) + direction;
        index = index < 0 ? 0 : (index > last ? last : index);
        return static_cast<double> (index) / last;
    }
    return clampPosition (position + direction * wheelStepSize * (fine ? fineFactor : 1.0));
}

// Turns wheel events into whole steps. A notched wheel gives one step per event.
class WheelSteps
{
public:
    int add (double delta, bool smooth) noexcept
    {
        if (delta == 0.0)
            return 0;
        if (! smooth)
            return delta > 0.0 ? 1 : -1;
        if ((delta > 0.0) != (travel > 0.0))
            travel = 0.0;
        travel += delta;
        const int steps = static_cast<int> (travel / smoothWheelPerStep);
        travel -= steps * smoothWheelPerStep;
        return steps;
    }

private:
    double travel = 0.0;
};
} // namespace ui
