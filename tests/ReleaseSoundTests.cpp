// The release check of the factory presets and starters (D061, docs/TUBE_AND_FINAL_PLAN.md
// section 6). It checks that each one loads and plays safely. It says nothing about
// whether a sound is any good: nobody has listened.
#include "ReleasePhrase.h"
#include "TestHarness.h"

#include <cstdio>
#include <vector>

using namespace testutil;
using namespace synth;

namespace
{
    // The limits of D061. Do not change one without a new decision.
    constexpr double quietestPhraseDb = -50.0, highestPeakDb = -0.1, tailDb = -80.0, tailSeconds = 30.0;
}

TEST_CASE (d061_every_factory_preset_and_starter_loads_and_plays_safely)
{
    int checked = 0, repaired = 0, notFinite = 0, tooQuiet = 0, tooLoud = 0, stillSounding = 0;
    double quietest = 0.0, highest = -240.0, loudestTail = -240.0;
    for (const auto* recipes : { &factory::starters(), &factory::sounds() })
        for (const auto& recipe : *recipes)
        {
            ++checked;
            int problems = -1;
            const auto sound = factory::build (recipe, &problems);
            repaired += problems != 0 ? 1 : 0;
            // The phrase: four single notes of half a second, then a chord for two seconds.
            const auto played = playPhrase (sound.values, sound.routes, recipe.kind == factory::Kind::bass, tailSeconds);
            const bool finite = played.finite;
            notFinite += finite ? 0 : 1;
            const double phraseDb = played.phraseDb, peakDb = played.peakDb, tail = played.tailDb;
            tooQuiet += phraseDb > quietestPhraseDb ? 0 : 1;
            tooLoud += peakDb <= highestPeakDb ? 0 : 1;
            stillSounding += tail < tailDb ? 0 : 1;
            quietest = std::min (quietest, phraseDb);
            highest = std::max (highest, peakDb);
            loudestTail = std::max (loudestTail, tail);
            if (problems != 0 || ! finite || ! (phraseDb > quietestPhraseDb) || ! (peakDb <= highestPeakDb) || ! (tail < tailDb))
                std::printf ("  %s: %d problems, phrase %.1f dBFS, peak %.2f dBFS, tail %.1f dBFS\n", recipe.name, problems,
                             phraseDb, peakDb, tail);
        }
    std::printf ("  %d sounds: quietest phrase %.1f dBFS RMS, highest peak %.2f dBFS, loudest 30 s tail %.1f dBFS\n",
                 checked, quietest, highest, loudestTail);
    CHECK (checked == 18);
    CHECK (repaired == 0);
    CHECK (notFinite == 0);
    CHECK (tooQuiet == 0);
    CHECK (tooLoud == 0);
    CHECK (stillSounding == 0);
}

int main() { return testing_::runAll(); }
