#pragma once
// F02 mixer drive. 0% is exactly linear.
#include "synth/FastMath.h"
#include "synth/Math.h"

namespace synth
{
class MixerDrive
{
public:
    // HOW TO CHANGE the drive sound: edit this and process() (guesses, not judged by ear).
    static constexpr double maxExtraGain = 9.0;     // input gain at 100% is 1 + 9 = 10

    // drive: 0..1
    double process (double x, double drive) noexcept
    {
        if (drive <= 0.0)
            return x;
        if (drive != cachedDrive)
        {
            cachedDrive = drive;
            gain = 1.0 + maxExtraGain * drive;
            compensation = 0.5 / fast::tanh (0.5 * gain);   // keeps a 0.5 peak at 0.5
        }
        return (1.0 - drive) * x + drive * fast::tanh (gain * x) * compensation;
    }

private:
    double cachedDrive = -1.0, gain = 1.0, compensation = 1.0;
};
} // namespace synth
