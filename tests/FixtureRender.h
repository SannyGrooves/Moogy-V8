#pragma once
// The one fixed way fixtures are played. The Phase 2 build used this to record its audio,
// so changing anything here makes the stored audio meaningless.
#include "PluginRig.h"

namespace fixtures
{
constexpr double rate = 48000.0;
constexpr int length = 24000, blockSize = 128;      // 0.5 s

inline void render (testutil::Host& host)
{
    host.prepare (rate);
    const std::vector<testutil::Midi> events {
        { 0, 0xB0, 1, 96 }, { 0, 0x90, 45, 110 }, { 2000, 0x90, 57, 70 }, { 4000, 0x90, 64, 127 },
        { 6000, 0xE0, 0, 80 }, { 8000, 0xD0, 90, 0 }, { 9000, 0xA0, 57, 100 },
        { 14000, 0x80, 45, 0 }, { 15000, 0x80, 57, 0 }, { 16000, 0x80, 64, 0 }, { 18000, 0x90, 52, 90 } };
    host.play (events, length, [] { return blockSize; });
}
}
