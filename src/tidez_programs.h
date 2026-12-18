// tidez_programs.h - Tidez defaults and factory programs (shared with the tests).
//
// SPDX-License-Identifier: MIT
//
// Values are plain parameter values. A program lists only what differs from the defaults (kDef). Knob positions are
// 0..1; choices are indices. Rates: TREM RATE k = ln(Hz / 0.2) / ln(125); synced, ratio index i -> k = (i + 0.5) / 8.
// LFO RATE synced, beat index i -> k = (i + 0.5) / 10 (32, 16, 12, 8, 6, 4, 3, 2, 1.5, 1 beats).

#pragma once

#include "tidez_map.h"
#include "tidez_params.h"

#include <vector>

namespace tdz {

using namespace tdp;

struct KV { int p; float v; };
struct ProgDef { const char* name; std::vector<KV> kv; };

inline float hzK(float hz) { return std::log(hz / 0.2f) / std::log(125.0f); }
inline float ratioK(int i) { return ((float)i + 0.5f) / 8.0f; }            // 0 1:1, 1 3:4, 2 2:3, 3 1:2, 4 1:3, 5 1:4, 6 1:6, 7 1:8
inline float beatsK(int i) { return ((float)i + 0.5f) / 10.0f; }           // 0 32 .. 9 1 beat
inline float secK(float s) { return std::log(s / 30.0f) / std::log(0.4f / 30.0f); }

struct Defaults
{
    float v[kNumParams];
    Defaults()
    {
        for (float& x : v) x = 0.0f;
        v[kVolume] = 0.58f;   // +1.6 dB: makes up most of the level a medium tremolo takes away
        v[kTremShape] = kSine; v[kTremRate] = 0.645f; v[kTremDepth] = 0.6f; v[kExpOut] = 0.5f;
        v[kLfoShape] = kTriL; v[kLfoRate] = 0.5f;
        v[kEndpoint] = 0; v[kTrigMode] = kNonStop; v[kTremSync] = 0; v[kLfoSync] = 0;
        v[kEngage] = 1; v[kTrigger] = 0;
        v[kPreset] = 0;
        v[kPhase] = 0.0f; v[kExpSrc] = 1;
        v[kRateA] = v[kRateB] = 0.645f; v[kDepthA] = v[kDepthB] = 0.6f; v[kExpA] = v[kExpB] = 0.5f;
        v[kSteps] = 4;
        const float st[8][4] = { { kSine, 0.60f, 0.70f, 0.30f }, { kSquare, 0.75f, 0.90f, 0.70f },
                                 { kTri, 0.50f, 0.55f, 0.45f }, { kSawDown, 0.82f, 1.00f, 0.90f },
                                 { kSine, 0.60f, 0.60f, 0.50f }, { kSine, 0.60f, 0.60f, 0.50f },
                                 { kSine, 0.60f, 0.60f, 0.50f }, { kSine, 0.60f, 0.60f, 0.50f } };
        for (int s = 0; s < 8; ++s) for (int f = 0; f < 4; ++f) v[stepParam(s, f)] = st[s][f];
        v[kInput] = 0; v[kType] = kVca; v[kSmooth] = 0.2f; v[kExpDest] = kDestOff; v[kClock] = 0; v[kTapBpm] = 120.0f;
        v[kDFlow] = 20; v[kDLamp] = 0; v[kDBeat] = 0; v[kDEnabled] = 0;
        v[kBCore] = kStock; v[kBend] = 0;
    }
};
inline const Defaults& defaults() { static const Defaults d; return d; }

// endpoint helpers: A = B = one value (no morph for that knob)
inline void same(std::vector<KV>& kv, int a, int b, float v) { kv.push_back({ a, v }); kv.push_back({ b, v }); }

inline const std::vector<ProgDef>& programs()
{
    static const std::vector<ProgDef> p = [] {
        std::vector<ProgDef> v;
        // 0: the pedal as it comes: a plain, engaged tremolo (the MPC Sample's six knobs are all it needs)
        v.push_back({ "Init Pulse", {} });
        v.push_back({ "Surf Chop", { { kTremShape, kSquare }, { kTremRate, hzK(7.0f) }, { kTremDepth, 0.9f },
                                     { kSmooth, 0.28f }, { kVolume, 0.64f },
                                     { kRateA, hzK(7.0f) }, { kRateB, hzK(7.0f) }, { kDepthA, 0.9f }, { kDepthB, 0.9f } } });
        v.push_back({ "Slow Bloom", { { kTremShape, kSine }, { kLfoShape, kSineL }, { kLfoRate, secK(6.5f) },
                                      { kRateA, hzK(1.8f) }, { kRateB, hzK(11.0f) }, { kDepthA, 0.35f }, { kDepthB, 0.85f },
                                      { kEndpoint, 1 }, { kTrigger, 1 }, { kVolume, 0.62f } } });
        v.push_back({ "Heli Rise", { { kTremShape, kSawDown }, { kTremSync, 1 }, { kLfoSync, 1 }, { kTrigMode, kOneWay },
                                     { kLfoShape, kExpRamp }, { kLfoRate, beatsK(1) }, { kRateA, ratioK(3) }, { kRateB, ratioK(7) },
                                     { kTremRate, ratioK(3) }, { kDepthA, 0.8f }, { kDepthB, 0.8f }, { kTremDepth, 0.8f },
                                     { kEndpoint, 1 }, { kVolume, 0.61f } } });
        v.push_back({ "Ping Pong Room", { { kTremShape, kSine }, { kTremRate, hzK(3.5f) }, { kTremDepth, 0.85f }, { kPhase, 180.0f },
                                          { kRateA, hzK(3.5f) }, { kRateB, hzK(3.5f) }, { kDepthA, 0.85f }, { kDepthB, 0.85f },
                                          { kVolume, 0.63f } } });
        v.push_back({ "Brown Harmonic", { { kType, kHarmonic }, { kTremShape, kSine }, { kTremRate, hzK(5.5f) }, { kTremDepth, 0.8f },
                                          { kRateA, hzK(5.5f) }, { kRateB, hzK(5.5f) }, { kDepthA, 0.8f }, { kDepthB, 0.8f },
                                          { kVolume, 0.61f } } });
        v.push_back({ "Opto Swell", { { kType, kOpto }, { kTremShape, kTri }, { kTremRate, hzK(4.2f) }, { kTremDepth, 0.7f },
                                      { kSmooth, 0.4f }, { kRateA, hzK(4.2f) }, { kRateB, hzK(4.2f) }, { kDepthA, 0.7f }, { kDepthB, 0.7f },
                                      { kVolume, 0.68f } } });
        v.push_back({ "Random Rests", { { kTremShape, kRandom }, { kTremRate, hzK(6.0f) }, { kTremDepth, 0.8f }, { kSmooth, 0.3f },
                                        { kRateA, hzK(6.0f) }, { kRateB, hzK(6.0f) }, { kDepthA, 0.8f }, { kDepthB, 0.8f },
                                        { kVolume, 0.61f } } });
        v.push_back({ "Drift S&H", { { kTremShape, kSine }, { kLfoShape, kRandomL }, { kLfoRate, secK(1.4f) },
                                     { kRateA, hzK(2.5f) }, { kRateB, hzK(9.0f) }, { kDepthA, 0.4f }, { kDepthB, 0.85f },
                                     { kEndpoint, 1 }, { kTrigger, 1 }, { kVolume, 0.62f } } });
        v.push_back({ "Step Machine", { { kLfoShape, kSeq }, { kTremSync, 1 }, { kLfoSync, 1 }, { kLfoRate, beatsK(7) }, { kSteps, 8 },
                                        { kS1Shape, kSine }, { kS1Rate, ratioK(3) }, { kS1Depth, 0.7f },
                                        { kS2Shape, kSquare }, { kS2Rate, ratioK(5) }, { kS2Depth, 0.9f },
                                        { kS3Shape, kSawDown }, { kS3Rate, ratioK(4) }, { kS3Depth, 0.8f },
                                        { kS4Shape, kPulse }, { kS4Rate, ratioK(7) }, { kS4Depth, 1.0f },
                                        { kS5Shape, kTri }, { kS5Rate, ratioK(3) }, { kS5Depth, 0.5f },
                                        { kS6Shape, kSquare }, { kS6Rate, ratioK(6) }, { kS6Depth, 0.85f },
                                        { kS7Shape, kHump }, { kS7Rate, ratioK(2) }, { kS7Depth, 0.75f },
                                        { kS8Shape, kStairs }, { kS8Rate, ratioK(5) }, { kS8Depth, 0.0f },
                                        { kTrigger, 1 }, { kVolume, 0.65f } } });
        v.push_back({ "Wah Tide", { { kExpDest, kDestLowpass }, { kExpSrc, 0 }, { kTremShape, kSine }, { kTremRate, hzK(2.2f) },
                                    { kRateA, hzK(2.2f) }, { kRateB, hzK(2.2f) }, { kDepthA, 0.3f }, { kDepthB, 0.3f }, { kTremDepth, 0.3f },
                                    { kExpA, 0.3f }, { kExpB, 0.85f }, { kEndpoint, 1 }, { kTrigger, 1 }, { kVolume, 0.58f } } });
        v.push_back({ "Auto-Pan Tide", { { kExpDest, kDestPan }, { kExpSrc, 1 }, { kLfoShape, kSineL }, { kLfoRate, secK(2.2f) },
                                         { kTremShape, kSine }, { kTremRate, hzK(5.0f) }, { kTremDepth, 0.25f },
                                         { kRateA, hzK(5.0f) }, { kRateB, hzK(5.0f) }, { kDepthA, 0.25f }, { kDepthB, 0.25f },
                                         { kExpA, 0.05f }, { kExpB, 0.95f }, { kEndpoint, 1 }, { kTrigger, 1 }, { kVolume, 0.59f } } });
        v.push_back({ "Jump Cut", { { kTrigMode, kJump }, { kTremShape, kSquare }, { kRateA, hzK(3.0f) }, { kRateB, hzK(14.0f) },
                                    { kDepthA, 0.55f }, { kDepthB, 1.0f }, { kTremRate, hzK(3.0f) }, { kTremDepth, 0.55f },
                                    { kSmooth, 0.25f }, { kEndpoint, 1 }, { kVolume, 0.60f } } });
        v.push_back({ "Round Trip Dive", { { kTrigMode, kRoundTrip }, { kLfoShape, kLogTri }, { kLfoRate, secK(3.0f) },
                                           { kTremShape, kTri }, { kRateA, hzK(12.0f) }, { kRateB, hzK(1.2f) },
                                           { kDepthA, 0.65f }, { kDepthB, 0.95f }, { kTremRate, hzK(12.0f) }, { kTremDepth, 0.65f },
                                           { kEndpoint, 1 }, { kVolume, 0.63f } } });
        v.push_back({ "Fuzz Gate", { { kExpDest, kDestDrive }, { kExpOut, 0.62f }, { kExpA, 0.62f }, { kExpB, 0.62f },
                                     { kTremShape, kPulse }, { kTremRate, hzK(8.0f) }, { kTremDepth, 0.95f }, { kSmooth, 0.3f },
                                     { kRateA, hzK(8.0f) }, { kRateB, hzK(8.0f) }, { kDepthA, 0.95f }, { kDepthB, 0.95f },
                                     { kVolume, 0.66f } } });
        // Bent programs (BENT GC-88)
        v.push_back({ "Bent: Brownout", { { kBend, 1 }, { kBCore, kBrownout }, { kBXtal, 0.4f }, { kTremShape, kSine },
                                          { kTremRate, hzK(5.0f) }, { kTremDepth, 0.7f }, { kVolume, 0.62f } } });
        v.push_back({ "Bent: Bleeding Square", { { kBend, 1 }, { kBBleed, 0.8f }, { kBBitRot, 0.5f }, { kTremShape, kSquare },
                                                 { kTremRate, hzK(5.0f) }, { kTremDepth, 0.85f }, { kSmooth, 0.1f }, { kVolume, 0.64f } } });
        v.push_back({ "Bent: Starved Chop", { { kBend, 1 }, { kBStarve, 0.7f }, { kBGlitch, 0.45f }, { kTremShape, kRandom },
                                              { kTremRate, hzK(7.0f) }, { kTremDepth, 0.8f }, { kVolume, 0.70f } } });
        v.push_back({ "Bent: X-FM Wobble", { { kBend, 1 }, { kBXfm, 0.8f }, { kBCore, kOverclock }, { kExpSrc, 0 },
                                             { kExpDest, kDestLowpass }, { kExpA, 0.35f }, { kExpB, 0.8f }, { kTremShape, kTri },
                                             { kTremRate, hzK(2.0f) }, { kRateA, hzK(2.0f) }, { kRateB, hzK(2.0f) },
                                             { kTremDepth, 0.5f }, { kDepthA, 0.5f }, { kDepthB, 0.5f },
                                             { kEndpoint, 1 }, { kTrigger, 1 }, { kVolume, 0.62f } } });
        return v;
    }();
    return p;
}

}  // namespace tdz
