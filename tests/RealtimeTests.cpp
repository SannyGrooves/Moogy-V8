// T04 (Linux with glibc only): counts heap calls and mutex locks made while the audio-thread
// methods run. It cannot see system calls, file or network access, or unbounded loops:
// those need code review. Other platforms are not covered.
#include "RandomPatch.h"
#include "TestHarness.h"

#include "RealtimeWatch.h"

using namespace testutil;
using namespace synth;

TEST_CASE (the_counters_work)
{
    std::mutex m;
    heapCalls = 0;
    lockCalls = 0;
    watching = true;
    void* volatile a = std::malloc (32);
    std::free (a);
    int* volatile b = new int (1);
    delete b;
    m.lock();
    m.unlock();
    watching = false;
    CHECK (heapCalls >= 4);
    CHECK (lockCalls >= 1);
}

TEST_CASE (t04_no_heap_calls_or_locks_on_the_audio_thread)
{
    PatchMaker make (4);
    std::vector<float> left (4096), right (4096);
    heapCalls = 0;
    lockCalls = 0;
    long calls = 0;
    for (double rate : hostRates)
        for (int factor : { 2, 4 })
        {
            Rig rig (rate, factor);
            for (int i = 0; i < 60; ++i)
            {
                const Patch p = make.make();
                rig.engine->publishPatch (p);          // control thread: outside the watched region
                for (int e = 0; e < 12; ++e, ++calls)
                {
                    std::uint8_t d[3];
                    make.midi (d);
                    const int size = e == 11 ? 4096 : make.pick (130);
                    const float tempo = make.between (20.0f, 300.0f);
                    const Patch direct = e == 3 ? make.make() : p;   // built outside the watched region
                    watching = true;                   // everything the audio thread may call
                    rig.engine->setTempo (tempo);
                    if (e == 3) rig.engine->setPatch (direct);
                    if (e == 5) rig.engine->setBypassed (true);
                    if (e == 7) rig.engine->setBypassed (false);
                    rig.engine->handleMidi (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3);
                    rig.engine->noteOn (36 + (e * 7) % 60, 100);
                    rig.engine->render (left.data(), right.data(), size);
                    if (e == 6) rig.engine->noteOff (36 + (e * 7) % 60);
                    if (e == 9) rig.engine->allNotesOff();
                    if (e == 10) rig.engine->allSoundOff();
                    if (i % 20 == 19 && e == 11) rig.engine->reset();
                    watching = false;
                }
            }
        }
    std::printf ("  %ld watched blocks: %ld heap calls, %ld mutex locks\n",
                 calls, heapCalls.load(), lockCalls.load());
    CHECK (heapCalls == 0);
    CHECK (lockCalls == 0);
}

// T04 with everything added in Phases 4 to 21.
TEST_CASE (t04_no_heap_calls_or_locks_with_every_new_feature)
{
    PatchMaker make (44);
    std::vector<float> left (4096), right (4096);
    heapCalls = 0;
    lockCalls = 0;
    long calls = 0;
    for (double rate : hostRates)
    {
        Rig rig (rate, 2);
        for (int i = 0; i < 60; ++i)
        {
            Patch p = make.make();
            make.addNewFeatures (p);
            rig.engine->publishPatch (p);
            Patch direct = make.make();
            make.addNewFeatures (direct);
            for (int e = 0; e < 12; ++e, ++calls)
            {
                std::uint8_t d[3];
                make.midi (d);
                const int size = e == 11 ? 4096 : 1 + make.pick (200);
                const double quarters = make.between (0.0f, 64.0f);
                const bool playing = make.chance (50);
                DisplaySnapshot shown;
                const std::uint8_t clockByte = static_cast<std::uint8_t> (e == 2 ? 0xFA : 0xF8);
                watching = true;
                rig.engine->setDisplayHold (e % 4 != 0);
                rig.engine->setHostTransport (true, 100.0, playing, true, quarters);
                if (e == 3) rig.engine->setPatch (direct);
                if (e == 4) rig.engine->switchPatch (direct);
                if (e == 5) rig.engine->setBypassed (true);
                if (e == 7) rig.engine->setBypassed (false);
                rig.engine->handleMidi (&clockByte, 1);
                rig.engine->handleMidi (d, (d[0] & 0xF0) == 0xD0 ? 2 : 3);
                rig.engine->noteOn (36 + (e * 7) % 60, 100);
                rig.engine->render (left.data(), right.data(), size);
                rig.engine->describe (e % 3, shown);
                if (e == 6) rig.engine->noteOff (36 + (e * 7) % 60);
                if (e == 9) rig.engine->allNotesOff();
                if (e == 10) rig.engine->allSoundOff();
                if (i % 20 == 19 && e == 11) rig.engine->reset();
                watching = false;
            }
        }
    }
    std::printf ("  %ld watched blocks: %ld heap calls, %ld mutex locks\n",
                 calls, heapCalls.load(), lockCalls.load());
    CHECK (heapCalls == 0);
    CHECK (lockCalls == 0);
}

int main() { return testing_::runAll(); }
