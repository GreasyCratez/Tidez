// tidez_params.h - Tidez parameter list.
//
// SPDX-License-Identifier: MIT
//
// PARAMETER ORDER IS FROZEN once released (saved projects, the skin, the Q-Links, the preset slots and the MPC Sample
// Knob FX mapping depend on it). Only ever append.

#pragma once

namespace tdp {

enum P
{
    kVolume,                                    // VOLUME (unity at noon, +10 dB). Parameter 0 is nudged by the host on load.
    // --- the pedal's knobs, top row then second row -----------------------------------------------------------------
    kTremShape,                                 // TREM SHAPE: nine shapes + RND
    kTremRate,                                  // TREM RATE: 0.2-25 Hz, or a tap ratio when TREM tap sync is on
    kTremDepth,                                 // TREM DEPTH: fully down = no tremolo
    kExpOut,                                    // EXP OUT: the expression "pedal" (heel..toe) that drives EXP DEST
    kLfoShape,                                  // LFO SHAPE: eight shapes, RND (sample and hold), SEQ (8-step sequencer)
    kLfoRate,                                   // LFO RATE: time from A to B, 30 s .. 0.4 s, or 32 .. 1 beats
    // --- the pedal's buttons and lamps --------------------------------------------------------------------------------
    kEndpoint,                                  // which endpoint is recalled: Live / A / B (the A and B buttons)
    kTrigMode,                                  // TRIGGER MODE: Non Stop, Round Trip, One Way, Jump A/B, Moment
    kTremSync, kLfoSync,                        // TAP SYNC: TREM RATE, LFO RATE
    // --- footswitches ---------------------------------------------------------------------------------------------------
    kEngage,                                    // BYPASS footswitch (on = engaged)
    kTrigger,                                   // TRIGGER footswitch (latching; each flip is one press in the one-shot modes)
    kTapKey,                                    // TAP footswitch (each flip = one tap)
    // --- keys: each flip is one press; a program pick or a state load never presses them --------------------------------
    kKeyA, kKeyB,                               // the A (+) and B (-) buttons: tap = recall / back to Live; in SEQ save / drop a step
    kKeyClear,                                  // CLEAR (STEP): clears A and B; in SEQ picks the next step
    kPreset,                                    // the four preset slots: Live, 1, 2, 3, 4
    kKeyPreset,                                 // the PRESET button: next slot
    kKeyStore,                                  // STORE (the pedal's hold-to-save): what you hear -> the selected slot
    // --- the alt layer (hold TAP on the pedal) ---------------------------------------------------------------------------
    kPhase,                                     // STEREO phase of the right channel, 0..359 degrees (VOLUME alt)
    kExpSrc,                                    // EXP OUT alt: Trem or LFO waveform
    // --- the endpoints themselves (the pedal keeps them inside; here they are knobs too) ------------------------------
    kRateA, kDepthA, kExpA,
    kRateB, kDepthB, kExpB,
    kSaveA, kSaveB,                             // keys: what you hear -> A / B (the pedal's "hold A / hold B")
    kSwap,                                      // key: A <-> B (the pedal's "hold both")
    // --- the 8-step sequencer (LFO SHAPE on SEQ) -------------------------------------------------------------------------
    kSteps,                                     // number of steps 1..8
    kS1Shape, kS1Rate, kS1Depth, kS1Exp,
    kS2Shape, kS2Rate, kS2Depth, kS2Exp,
    kS3Shape, kS3Rate, kS3Depth, kS3Exp,
    kS4Shape, kS4Rate, kS4Depth, kS4Exp,
    kS5Shape, kS5Rate, kS5Depth, kS5Exp,
    kS6Shape, kS6Rate, kS6Depth, kS6Exp,
    kS7Shape, kS7Rate, kS7Depth, kS7Exp,
    kS8Shape, kS8Rate, kS8Depth, kS8Exp,
    // --- ours (the MORE page) ---------------------------------------------------------------------------------------------
    kInput,                                     // Stereo (each side its own) / Mono (L + R summed: the pedal's MISO)
    kType,                                      // VCA (the pedal) / Opto / Harmonic
    kSmooth,                                    // edge softening of the trem, 1..25 ms
    kExpDest,                                   // what EXP OUT drives: Off / Lowpass / Highpass / Pan / Drive
    kClock,                                     // MPC (song tempo, locked to the beat) / Tap
    kTapBpm,                                    // the tapped tempo (30..600)
    // --- display-only (written by the plugin, bound to lamps; a host write is ignored) --------------------------------
    kDFlow,                                     // A / B lamps: 0..16 morph position, 17 A, 18 B, 19 both (SEQ), 20 none
    kDLamp,                                     // the four lamps between A and B: 0 off, 1..8 seq step, 9..12 position dot
    kDBeat,                                     // TAP lamp: 1 on the beat
    kDEnabled,                                  // lamps under RATE / DEPTH / EXP OUT: bit 0 rate, 1 depth, 2 exp
    // --- BENT page: circuit bends on the control board, all inert while Bend is down -----------------------------------
    kBXtal, kBBleed, kBBitRot, kBStarve, kBXfm, kBGlitch, kBCore, kBend,
    kNumParams
};

inline int stepParam(int step, int field) { return kS1Shape + step * 4 + field; }   // field: 0 shape, 1 rate, 2 depth, 3 exp

// Keys (a flip = a press) and display-only parameters: never stored in a preset slot, never treated as knob moves.
inline bool isKey(int i)
{
    return i == kTapKey || i == kKeyA || i == kKeyB || i == kKeyClear || i == kKeyPreset || i == kKeyStore
        || i == kSaveA || i == kSaveB || i == kSwap;
}
inline bool isDisplay(int i) { return i >= kDFlow && i <= kDEnabled; }

}  // namespace tdp
