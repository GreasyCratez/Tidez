// tidez_map.h - Tidez: what each knob position means (rates, ratios, times, gains). Shared by the engine, the
// screen texts and the tests, so the numbers on the screen are the numbers the engine uses.
//
// SPDX-License-Identifier: MIT
//
// Ranges are the Crossflow manual's (v1.2): trem 0.2-25 Hz free, 0.5-80 Hz synced; LFO (A-to-B time) 0.4-30 s free,
// 0.1-64 s synced; tap 100 ms-2 s; VOLUME unity at noon, +10 dB at the top. The curves between are our reading.

#pragma once

#include <algorithm>
#include <cmath>

namespace tdz {

enum TremShape { kSawUp, kSawDown, kShark, kHump, kSine, kTri, kSquare, kPulse, kStairs, kRandom, kNumTremShapes };
enum LfoShape { kLogRamp, kRamp, kExpRamp, kLogTri, kTriL, kExpTri, kSineL, kSquareL, kRandomL, kSeq, kNumLfoShapes };
enum TrigMode { kNonStop, kRoundTrip, kOneWay, kJump, kMoment, kNumTrigModes };
enum ExpDest { kDestOff, kDestLowpass, kDestHighpass, kDestPan, kDestDrive, kNumDests };
enum Type { kVca, kOpto, kHarmonic, kNumTypes };
enum Core { kStock, kOverclock, kBrownout };

inline float u01(float k) { return std::clamp(k, 0.0f, 1.0f); }

// ---- TREM RATE ----
inline float tremHzFree(float k) { return 0.2f * std::pow(125.0f, u01(k)); }              // 0.2 .. 25 Hz, exponential
constexpr int kNumRatios = 8;
inline const char* const kRatioName[kNumRatios] = { "1:1", "3:4", "2:3", "1:2", "1:3", "1:4", "1:6", "1:8" };
inline const float kRatioCpb[kNumRatios] = { 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f };   // cycles a beat
inline int ratioIndex(float k) { return std::clamp((int)(u01(k) * (float)kNumRatios), 0, kNumRatios - 1); }
inline float tremHzSynced(float k, float bpm)
{
    return std::clamp(bpm / 60.0f * kRatioCpb[ratioIndex(k)], 0.5f, 80.0f);
}
inline float tremHz(float k, bool synced, float bpm) { return synced ? tremHzSynced(k, bpm) : tremHzFree(k); }

// ---- LFO RATE: the time from A to B ----
inline float lfoSecFree(float k) { return 30.0f * std::pow(0.4f / 30.0f, u01(k)); }        // 30 s (down) .. 0.4 s (up)
constexpr int kNumBeatSteps = 10;
inline const float kLfoBeats[kNumBeatSteps] = { 32.0f, 16.0f, 12.0f, 8.0f, 6.0f, 4.0f, 3.0f, 2.0f, 1.5f, 1.0f };
inline const char* const kLfoBeatName[kNumBeatSteps] = { "32 beats", "16 beats", "12 beats", "8 beats", "6 beats",
                                                         "4 beats", "3 beats", "2 beats", "1.5 beats", "1 beat" };
inline int beatIndex(float k) { return std::clamp((int)(u01(k) * (float)kNumBeatSteps), 0, kNumBeatSteps - 1); }
inline float lfoSecSynced(float k, float bpm) { return std::clamp(kLfoBeats[beatIndex(k)] * 60.0f / bpm, 0.1f, 64.0f); }
inline float lfoSec(float k, bool synced, float bpm) { return synced ? lfoSecSynced(k, bpm) : lfoSecFree(k); }

// ---- VOLUME: 0 = off, noon = unity, top = +10 dB ----
inline float volGain(float k)
{
    k = u01(k);
    if (k <= 0.0f) return 0.0f;
    if (k < 0.5f) { const float t = k * 2.0f; return t * t * t; }   // a smooth fade below unity (-12 dB at 9 o'clock)
    return std::pow(10.0f, (k - 0.5f) * 20.0f / 20.0f);              // 0 .. +10 dB
}

// ---- tap tempo ----
constexpr float kMinBpm = 30.0f, kMaxBpm = 600.0f;

// ---- SMOOTH: 1 .. 25 ms ----
inline float smoothMs(float k) { return 1.0f * std::pow(25.0f, u01(k)); }

// ---- EXP DEST ranges ----
inline float lowpassHz(float e) { return 180.0f * std::pow(100.0f, u01(e)); }     // heel 180 Hz .. toe 18 kHz
inline float highpassHz(float e) { return 20.0f * std::pow(200.0f, u01(e)); }     // heel 20 Hz .. toe 4 kHz
inline float driveGain(float e) { return 1.0f + 23.0f * u01(e) * u01(e); }       // x1 .. x24

// ---- the LFO's curves (manual: log, lin, exp ramps and triangles, sine, square) ----
inline float curve(int shape, float x)
{
    x = u01(x);
    switch (shape)
    {
        case kLogRamp: case kLogTri: { const float y = 1.0f - x; return 1.0f - y * y * y; }   // fast start, eases in
        case kExpRamp: case kExpTri: return x * x * x;                                       // slow start, rushes in
        case kSineL: return 0.5f - 0.5f * std::cos(3.14159265f * x);
        case kSquareL: return 1.0f;                                                          // jumps at once, holds
        default: return x;                                                                   // linear
    }
}
inline bool oneDirection(int shape) { return shape == kLogRamp || shape == kRamp || shape == kExpRamp; }

}  // namespace tdz
