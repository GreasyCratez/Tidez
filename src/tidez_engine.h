// tidez_engine.h - Tidez audio engine: a stereo VCA tremolo with an expression-driven second stage.
//
// SPDX-License-Identifier: MIT
//
// Signal flow (per channel, the right one's trem wave delayed by STEREO phase):
//
//   in --(Input: Stereo, or L+R summed)--+--> TREM VCA (gain from the trem wave and DEPTH, edges softened by SMOOTH;
//                                        |     TYPE: VCA, Opto (fast down / slow up, curved), Harmonic (lows and
//                                        |     highs in opposite phase)) --> VOLUME (0 .. unity at noon .. +10 dB)
//                                        |                                     |
//                                        +----- BYPASS crossfade (10 ms) <-----+
//                                                     |
//                                     EXP DEST (stays live in bypass, as the pedal's EXP OUT jack does):
//                                     Off / Lowpass / Highpass / Pan / Drive, set by the EXP OUT value
//                                                     |
//                                                    out
//
// The trem gain is g = 1 - depth * (1 - w), w in 0..1 the wave (1 = full level). The trem's own control runs every
// kTick samples (rates, depth, the expression value), the VCA per sample. No transcendental maths per sample:
// sines come from a table, coefficients are computed per tick.
//
// BENT (inert while Bend is down; the stock path never touches the bend random generator):
//   Xtal (rates sag and wander), Bleed (control voltage leaks into the audio: thump and tick), Bit Rot (the gain
//   staircases), Starve (VCA rail starved: troughs sputter, peaks squash), X-FM (EXP OUT patched into the rate),
//   Glitch (phase skips and held gains); Core: Stock / Overclock (rates x2, gain sampled at 1.2 kHz) / Brownout
//   (the board reboots now and then).

#pragma once

#include "tidez_map.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tdz {

constexpr int kTick = 16;     // control rate: one decision every 16 samples

struct SineTable
{
    static constexpr int N = 1024;
    float t[N + 1];
    SineTable() { for (int i = 0; i <= N; ++i) t[i] = (float)std::sin(6.283185307179586 * i / N); }
    float operator()(float ph) const   // ph in cycles, any value
    {
        ph -= std::floor(ph);
        const float x = ph * (float)N;
        const int i = std::min((int)x, N - 1);
        const float f = x - (float)i;
        return t[i] + (t[i + 1] - t[i]) * f;
    }
};
inline const SineTable& sineTable() { static const SineTable s; return s; }

// The trem wave, 0..1 (1 = full volume). rest: this period is a "rest" (RND).
inline float tremWave(int shape, float ph, bool rest)
{
    switch (shape)
    {
        case kSawUp: return ph;
        case kSawDown: return 1.0f - ph;
        case kShark: { const float y = 1.0f - ph; return y * y * y; }                 // a snap up, a long curved fall
        case kHump: return 4.0f * ph * (1.0f - ph);                                  // one smooth bump a period
        case kSine: return 0.5f - 0.5f * sineTable()(ph + 0.25f);                   // starts at the bottom
        case kTri: return 1.0f - std::fabs(2.0f * ph - 1.0f);
        case kSquare: return ph < 0.5f ? 1.0f : 0.0f;
        case kPulse: return ph < 0.25f ? 1.0f : 0.0f;                                // a short blip a period
        case kStairs: return (float)std::min(3, (int)(ph * 4.0f)) * (1.0f / 3.0f);   // four stairs up
        case kRandom: return rest ? 0.0f : (ph < 0.5f ? 1.0f : 0.0f);                 // chopped, with random rests
        default: return 1.0f;
    }
}
inline bool hardEdges(int shape) { return shape == kSawUp || shape == kSawDown || shape == kShark || shape >= kSquare; }

inline uint32_t hash32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x;
}
// The wet path's safety: untouched below 0.85 (-1.4 dBFS), then a smooth knee that never passes 1.0. Only a hot input
// on a program with make-up gain (or the Harmonic type's crossing bands) ever reaches it.
inline float safety(float x)
{
    const float a = std::fabs(x);
    if (a <= 0.85f) return x;
    const float t = (a - 0.85f) * (1.0f / 0.15f);
    const float y = 0.85f + 0.15f * (t / (1.0f + t));   // t/(1+t): soft, monotonic, -> 1.0
    return x < 0.0f ? -y : y;
}

inline float softClip(float x)   // tanh-like, exact limit at +-1 past 3
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

struct Ctl   // one tick's decisions (from the brain and the plugin)
{
    int shape = kSine;
    float hz = 4.0f;              // trem rate
    float depth = 0.5f;
    float exp = 0.5f;             // EXP OUT 0..1 (heel..toe)
    bool expTrem = false;         // EXP OUT follows the trem wave between expA and expB
    float expA = 0.0f, expB = 1.0f;
    bool lock = false;            // trem locked to the beat grid at phase lockPhase
    float lockPhase = 0.0f;
    bool restart = false;         // start the trem period now (a sequencer step)
};

struct Settings   // per block
{
    bool engaged = true;
    float volume = 1.0f;          // gain
    int type = kVca;
    float smoothMs = 2.0f;
    bool mono = false;
    float phase = 0.0f;           // right channel delay, cycles 0..1
    int dest = kDestOff;
    // BENT
    bool bend = false;
    float xtal = 0, bleed = 0, bitrot = 0, starve = 0, xfm = 0, glitch = 0;
    int core = kStock;
};

class Engine
{
public:
    void prepare(float fs)
    {
        fs_ = std::max(8000.0f, fs);
        xoverA_ = 1.0f - std::exp(-6.2831853f * 650.0f / fs_);   // Harmonic: the crossover
        bypassStep_ = 1.0f / (0.010f * fs_);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            ph_[c] = 0.0f; period_[c] = 0; rest_[c] = false;
            g_[c] = gHi_[c] = 1.0f; low_[c] = 0.0f; ic1_[c] = ic2_[c] = 0.0f; hold_[c] = 1.0f;
        }
        expS_ = expNow_ = 0.5f; volS_ = 1.0f; wet_ = 1.0f; bleedAvg_ = 1.0f; bleedHp_ = 0.0f;
        held_ = false; holdLeft_ = 0; frozen_ = 1.0f; wander_ = wanderT_ = 0.0f; brown_ = 0; nextBrown_ = 0;
        brownDip_ = 0; sputter_ = 1.0f; sputLeft_ = 0; ocLeft_ = 0; ocHold_[0] = ocHold_[1] = 1.0f;
        lastG_[0] = lastG_[1] = 1.0f;
        first_ = true;
    }

    void set(const Settings& s)
    {
        s_ = s;
        if (first_) { volS_ = s.volume; wet_ = s.engaged ? 1.0f : 0.0f; }   // no fade-in after a load
    }

    // One tick. Returns the rate multiplier the bends put on the LFO (Xtal, Overclock), and raises rebooted() when a
    // Brownout reboot happened (the plugin then reboots the brain).
    float control(const Ctl& c)
    {
        c_ = c;
        const float dt = (float)kTick / fs_;
        float hz = c.hz, lfoMul = 1.0f;
        rebooted_ = false;
        if (s_.bend)
        {
            // Xtal: the clock pot. Rates sag (to -40 %) and wander slowly (+-25 % at full).
            wanderT_ += dt * 0.35f;
            if (wanderT_ >= 1.0f) { wanderT_ -= 1.0f; wanderTo_ = brnd() * 2.0f - 1.0f; }
            wander_ += (wanderTo_ - wander_) * std::min(1.0f, dt * 1.5f);
            const float x = 1.0f - 0.4f * s_.xtal + 0.25f * s_.xtal * wander_;
            hz *= x; lfoMul *= x;
            // X-FM: EXP OUT patched back into the rate CV, +-2 octaves at full
            if (s_.xfm > 0.0f) hz *= std::exp2((expS_ - 0.5f) * 4.0f * s_.xfm);
            if (s_.core == kOverclock) { hz *= 2.0f; lfoMul *= 2.0f; }
            // Glitch: the firmware stalls. A phase skip or a held gain, about three a second at full.
            if (s_.glitch > 0.0f && brnd() < s_.glitch * dt * 3.0f)
            {
                if (brnd() < 0.5f) { const float j = brnd(); ph_[0] = j; ph_[1] = j - s_.phase; ph_[1] -= std::floor(ph_[1]); }
                else { held_ = true; holdLeft_ = (int)((0.03f + 0.22f * brnd()) * fs_); }
            }
            // Brownout: the supply sags, the board resets (every 0.7 .. 3 s), a short dip in the audio
            if (s_.core == kBrownout)
            {
                if (nextBrown_ <= 0) nextBrown_ = (int)((0.7f + 2.3f * brnd()) * fs_);
                nextBrown_ -= kTick;
                if (nextBrown_ <= 0) { rebooted_ = true; ph_[0] = 0.0f; ph_[1] = 1.0f - s_.phase; ph_[1] -= std::floor(ph_[1]); brownDip_ = (int)(0.04f * fs_); }
            }
            hz = std::clamp(hz, 0.02f, 160.0f);
        }
        inc_ = hz / fs_;
        if (c.restart) { ph_[0] = 0.0f; ph_[1] = 1.0f - s_.phase; ph_[1] -= std::floor(ph_[1]); }
        if (c.lock && !first_)
        {
            float e = c.lockPhase - ph_[0];
            e -= std::floor(e + 0.5f);                       // -0.5 .. 0.5
            if (std::fabs(e) > 0.2f || lockFresh_) ph_[0] += e;   // (re)lock: jump
            else ph_[0] += e * 0.08f;                          // then follow gently
            ph_[0] -= std::floor(ph_[0]);
            ph_[1] = ph_[0] - s_.phase; ph_[1] -= std::floor(ph_[1]);
            lockFresh_ = false;
        }
        else if (!c.lock) lockFresh_ = true;
        if (first_) { ph_[1] = ph_[0] - s_.phase; ph_[1] -= std::floor(ph_[1]); first_ = false; }
        // keep the right channel exactly STEREO phase behind the left (the phase knob may move)
        {
            float want = ph_[0] - s_.phase; want -= std::floor(want);
            float d = want - ph_[1]; d -= std::floor(d + 0.5f);
            if (std::fabs(d) > 1e-4f) { ph_[1] += d * 0.25f; ph_[1] -= std::floor(ph_[1]); }
        }
        // the expression value (heel 0 .. toe 1)
        float e = c.exp;
        if (c.expTrem) e = c.expA + (c.expB - c.expA) * tremWave(c.shape, ph_[0], rest_[0]);
        expNow_ = std::clamp(e, 0.0f, 1.0f);
        expS_ += (expNow_ - expS_) * 0.5f;
        destCoeffs();
        // smoothing: SMOOTH softens edges; Opto adds its own lag
        const float ms = std::max(0.3f, s_.smoothMs);
        aSm_ = 1.0f - std::exp(-1000.0f / (ms * fs_));
        aDown_ = 1.0f - std::exp(-1000.0f / ((ms + 3.0f) * fs_));
        aUp_ = 1.0f - std::exp(-1000.0f / ((ms + 28.0f) * fs_));
        volA_ = 1.0f - std::exp(-1000.0f / (20.0f * fs_));
        bitL_ = (s_.bend && s_.bitrot > 0.0f) ? std::exp2(2.0f + 7.0f * (1.0f - s_.bitrot)) : 0.0f;
        return lfoMul;
    }
    bool rebooted() const { return rebooted_; }
    float expValue() const { return expNow_; }
    float tremPhase() const { return ph_[0]; }

    // Audio: n <= kTick frames. In and out may be the same buffers.
    void render(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const int shape = c_.shape;
        const float d = std::clamp(c_.depth, 0.0f, 1.0f);
        const bool harm = s_.type == kHarmonic, opto = s_.type == kOpto;
        const float wetTo = s_.engaged ? 1.0f : 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float x[2] = { inL[i], inR[i] };
            if (s_.mono) { const float m = 0.5f * (x[0] + x[1]); x[0] = x[1] = m; }
            volS_ += (s_.volume - volS_) * volA_;
            if (wet_ != wetTo) wet_ = wet_ < wetTo ? std::min(wetTo, wet_ + bypassStep_) : std::max(wetTo, wet_ - bypassStep_);
            float y[2], vv[2];
            float bleedSum = 0.0f;
            for (int c = 0; c < 2; ++c)
            {
                // the wave
                float ph = ph_[c] + inc_;
                if (ph >= 1.0f)
                {
                    ph -= std::floor(ph);
                    ++period_[c];
                    rest_[c] = (hash32(period_[c] * 2654435761u + 77u) >> 8) * (1.0f / 16777216.0f) < 0.35f;
                }
                ph_[c] = ph;
                const float w = tremWave(shape, ph, rest_[c]);
                float g = 1.0f - d * (1.0f - w);
                float gh = 1.0f - d * w;                       // Harmonic: the highs move the other way
                if (s_.bend) g = bendGain(c, g);
                // edges
                if (opto)
                {
                    const float a = g < g_[c] ? aDown_ : aUp_;
                    g_[c] += (g - g_[c]) * a;
                }
                else g_[c] += (g - g_[c]) * aSm_;
                gHi_[c] += (gh - gHi_[c]) * aSm_;
                float gg = g_[c];
                if (opto) gg = gg * std::sqrt(std::max(gg, 0.0f));   // the cell's curve: deeper troughs, round tops
                if (s_.bend && bitL_ > 0.0f) gg = std::floor(gg * bitL_ + 0.5f) / bitL_;
                float v;
                if (harm)
                {
                    low_[c] += (x[c] - low_[c]) * xoverA_;
                    const float hi = x[c] - low_[c];
                    v = low_[c] * gg + hi * gHi_[c];
                }
                else v = x[c] * gg;
                if (s_.bend)
                {
                    v = bendAudio(c, v, gg);
                    bleedSum += g;   // the raw control voltage, edges and all
                }
                vv[c] = v * volS_;
            }
            if (s_.bend && s_.bleed > 0.0f)
            {
                // Bleed: the VCA's control voltage leaks into the audio (the wet path only)
                const float cv = 0.5f * bleedSum;
                bleedAvg_ += (cv - bleedAvg_) * 0.0008f;
                const float leak = (cv - bleedAvg_) * s_.bleed * 0.16f;
                vv[0] += leak; vv[1] += leak;
            }
            dest(vv);   // EXP OUT's destination works on the wet path: BYPASS stays the dry signal, bit for bit
            for (int c = 0; c < 2; ++c) y[c] = x[c] + (safety(vv[c]) - x[c]) * wet_;
            outL[i] = y[0];
            outR[i] = y[1];
        }
    }

    uint32_t bendRng = 0x2545F491u;

private:
    float brnd() { bendRng ^= bendRng << 13; bendRng ^= bendRng >> 17; bendRng ^= bendRng << 5; return (float)(bendRng >> 8) * (1.0f / 16777216.0f); }

    float bendGain(int c, float g)
    {
        if (held_)   // Glitch: a held gain
        {
            if (c == 0 && --holdLeft_ <= 0) held_ = false;
            g = frozen_;
        }
        else if (c == 0) frozen_ = g;
        if (s_.core == kOverclock)   // the DAC updated at 1.2 kHz: a stepped gain
        {
            if (c == 0 && --ocLeft_ <= 0) { ocLeft_ = std::max(1, (int)(fs_ / 1200.0f)); ocHold_[0] = g; ocTake_ = true; }
            if (c == 1 && ocTake_) { ocHold_[1] = g; ocTake_ = false; }
            g = ocHold_[c];
        }
        if (brownDip_ > 0) { if (c == 1) --brownDip_; g *= 0.05f; }
        return g;
    }
    float bendAudio(int c, float v, float gg)
    {
        if (s_.starve > 0.0f)
        {
            // the trough sputters: below the threshold the VCA drops in and out
            const float thr = 0.55f * s_.starve;
            if (c == 0 && --sputLeft_ <= 0) { sputLeft_ = 24 + (int)(brnd() * 96.0f); sputRoll_ = brnd(); }
            if (gg < thr) { const float on = gg / thr; v *= sputRoll_ < on ? 1.0f : 0.06f; }
            // the rail: peaks squash
            const float rail = 1.0f - 0.7f * s_.starve;
            v = rail * softClip(v / rail);
        }
        return v;
    }

    void destCoeffs()
    {
        const float e = expS_;
        switch (s_.dest)
        {
            case kDestLowpass: svfSet(lowpassHz(e), 0.85f); break;
            case kDestHighpass: svfSet(highpassHz(e), 0.80f); break;
            case kDestPan:
            {
                // balance: heel = left, toe = right; the centre is unity on both sides
                const float p = e * 2.0f - 1.0f;
                panL_ = p > 0.0f ? 1.0f - p : 1.0f;
                panR_ = p < 0.0f ? 1.0f + p : 1.0f;
                break;
            }
            case kDestDrive:
            {
                drvG_ = driveGain(e);
                drvMake_ = 0.25f / softClip(drvG_ * 0.25f);   // a -12 dBFS signal keeps its level
                break;
            }
            default: break;
        }
    }
    void svfSet(float hz, float q)
    {
        hz = std::min(hz, 0.45f * fs_);
        const float g = std::tan(3.14159265f * hz / fs_);
        const float k = 1.0f / q;
        svfA1_ = 1.0f / (1.0f + g * (g + k));
        svfA2_ = g * svfA1_;
        svfA3_ = g * svfA2_;
        svfK_ = k;
    }
    void dest(float* y)
    {
        switch (s_.dest)
        {
            case kDestLowpass: case kDestHighpass:
                for (int c = 0; c < 2; ++c)
                {
                    const float v3 = y[c] - ic2_[c];
                    const float v1 = svfA1_ * ic1_[c] + svfA2_ * v3;
                    const float v2 = ic2_[c] + svfA2_ * ic1_[c] + svfA3_ * v3;
                    ic1_[c] = 2.0f * v1 - ic1_[c];
                    ic2_[c] = 2.0f * v2 - ic2_[c];
                    y[c] = s_.dest == kDestLowpass ? v2 : y[c] - svfK_ * v1 - v2;
                }
                break;
            case kDestPan: y[0] *= panL_; y[1] *= panR_; break;
            case kDestDrive:
                for (int c = 0; c < 2; ++c) y[c] = softClip(y[c] * drvG_) * drvMake_;
                break;
            default: break;
        }
    }

    float fs_ = 48000.0f;
    Settings s_;
    Ctl c_;
    float inc_ = 0.0f;
    float ph_[2] = { 0, 0 };
    uint32_t period_[2] = { 0, 0 };
    bool rest_[2] = { false, false };
    float g_[2] = { 1, 1 }, gHi_[2] = { 1, 1 }, low_[2] = { 0, 0 }, hold_[2] = { 1, 1 }, lastG_[2] = { 1, 1 };
    float aSm_ = 0.1f, aDown_ = 0.1f, aUp_ = 0.01f, volA_ = 0.001f, xoverA_ = 0.08f, bypassStep_ = 0.002f;
    float volS_ = 1.0f, wet_ = 1.0f;
    float expS_ = 0.5f, expNow_ = 0.5f;
    float ic1_[2] = { 0, 0 }, ic2_[2] = { 0, 0 }, svfA1_ = 1, svfA2_ = 0, svfA3_ = 0, svfK_ = 1;
    float panL_ = 1, panR_ = 1, drvG_ = 1, drvMake_ = 1;
    float bitL_ = 0.0f;
    bool first_ = true, lockFresh_ = true, rebooted_ = false;
    // bends
    float wander_ = 0, wanderTo_ = 0, wanderT_ = 0, bleedAvg_ = 1, bleedHp_ = 0, frozen_ = 1, sputter_ = 1, sputRoll_ = 1;
    bool held_ = false, ocTake_ = false;
    int holdLeft_ = 0, brown_ = 0, nextBrown_ = 0, brownDip_ = 0, sputLeft_ = 0, ocLeft_ = 0;
    float ocHold_[2] = { 1, 1 };
};

}  // namespace tdz
