// tidez_brain.h - Tidez: the pedal's control brain (A / B endpoints, recall, the five trigger modes, the random LFO
// and the 8-step sequencer). No audio here: it decides, on every control tick, which TREM SHAPE / RATE / DEPTH /
// EXP OUT values the engine should play.
//
// SPDX-License-Identifier: MIT
//
// The model (Crossflow manual v1.2, "A/B ENDPOINTS", "LFO PARAMETERS", "TRIGGER MODES", "SEQUENCE MODE"):
//   * A and B are two snapshots of RATE, DEPTH and EXP OUT. A parameter is "enabled" (its lamp lit) when A != B.
//   * Each of the four played values has a SOURCE: its live knob, endpoint A, endpoint B, the morph between A and B
//     at a position q (0 = A, 1 = B), or a sequencer step. Recalling A / B points all three at that endpoint; turning a
//     knob points that one value back at its knob ("you can still move the knobs and hear them").
//   * The trigger moves q. NON STOP cycles until stopped (then everything returns to where it was), ROUND TRIP goes
//     S -> E -> S and holds S, ONE WAY goes S -> E and holds E (the next press comes back), JUMP A/B jumps, MOMENT runs
//     while the trigger is held. A press while moving returns to the starting point. From Live it starts at A.
//   * RND: every LFO period each enabled value jumps to its own random point between A and B. SEQ: the steps play one
//     after another, one per LFO period, no glide. Both only run NON STOP.
//   * Synced LFO: a start waits for the next beat.
// Our readings where the manual gives no rule: in one-shot modes the back leg uses the mirror of the same curve; a
// square "leg" jumps at its start; JUMP from Live goes to A.

#pragma once

#include "tidez_map.h"

#include <cmath>
#include <cstdint>

namespace tdz {

enum Src : uint8_t { kSrcLive, kSrcA, kSrcB, kSrcMorph, kSrcStep };
constexpr int kMaxSteps = 8;

struct BrainIn
{
    float live[4] = { 4, 0.5f, 0.5f, 0.5f };   // shape (index), rate, depth, exp (knob positions 0..1)
    float a[3] = { 0.5f, 0.5f, 0.5f };         // endpoint A: rate, depth, exp
    float b[3] = { 0.5f, 0.5f, 0.5f };         // endpoint B
    int lfoShape = kTriL;
    float lfoSec = 2.0f;                       // A-to-B time (one step, in SEQ)
    int trigMode = kNonStop;
    bool lfoSync = false;
    int steps = 4;
    float step[kMaxSteps][4] = {};             // shape, rate, depth, exp
};

struct BrainOut
{
    int shape = kSine;
    float rate = 0.5f, depth = 0.5f, exp = 0.5f;
    bool rateMoving = false;     // the rate is being morphed or sequenced (the trem cannot lock to the beat grid)
    bool expTrem = false;        // running: EXP OUT may follow the trem wave between its A and B (EXP alt "Trem")
    bool stepChanged = false;    // the sequencer moved to another step this tick
};

class Brain
{
public:
    enum Run : uint8_t { kIdle, kMoving, kHolding };

    // ---- what the plugin tells it ----
    void reset()
    {
        for (int i = 0; i < 4; ++i) src_[i] = kSrcLive;
        run_ = kIdle; pending_ = false; seqSel_ = 0; seqCur_ = 0; q_[0] = q_[1] = q_[2] = 0.0f;
        endpoint_ = 0;
    }

    // The A / B buttons or the Endpoint pick: 0 Live, 1 A, 2 B. Stops any modulation ("pressing A, B ... will stop").
    void select(int e)
    {
        run_ = kIdle; pending_ = false;
        endpoint_ = e;
        src_[0] = kSrcLive;
        const Src s = e == 1 ? kSrcA : e == 2 ? kSrcB : kSrcLive;
        for (int i = 1; i < 4; ++i) src_[i] = s;
    }
    int endpoint() const { return endpoint_; }

    // A knob was turned by the player: that value follows its knob again.
    void knobMoved(int i) { if (i >= 0 && i < 4) src_[i] = kSrcLive; }

    // SEQ editing: recall a step's four values (the pedal's CLEAR (STEP)).
    void recallStep(int n)
    {
        run_ = kIdle; pending_ = false;
        seqSel_ = clampStep(n);
        for (int i = 0; i < 4; ++i) src_[i] = kSrcStep;
        stepSrc_ = seqSel_;
    }
    int seqSelected() const { return seqSel_; }
    void setSeqSelected(int n) { seqSel_ = clampStep(n); }

    // NON STOP / MOMENT / RND / SEQ: the trigger's level. Rising starts, falling stops and returns.
    void setLevel(bool on, const BrainIn& in)
    {
        if (on && run_ != kMoving && !pending_) requestStart(in);
        else if (!on && (run_ == kMoving || pending_)) stop();
    }
    // ROUND TRIP / ONE WAY / JUMP: one press.
    void press(const BrainIn& in)
    {
        const int m = effMode(in);
        if (m == kJump)
        {
            pending_ = false;
            float to;
            if (run_ == kHolding) to = q_[0] < 0.5f ? 1.0f : 0.0f;
            else { snapshot(); to = endpoint_ == 1 ? 1.0f : 0.0f; }   // A recalled -> B; B or Live -> A
            run_ = kHolding;
            for (int i = 0; i < 3; ++i) q_[i] = to;
            for (int i = 1; i < 4; ++i) src_[i] = kSrcMorph;
            return;
        }
        if (run_ == kMoving || pending_) { stop(); return; }           // a press while moving: back to the start
        if (m == kOneWay && run_ == kHolding) { startLegs(1, q_[0] > 0.5f ? 1 : 0, false, in); return; }   // come back
        requestStart(in);
    }
    // Stop and return to the settings heard before the trigger.
    void stop()
    {
        if (run_ == kMoving || run_ == kHolding || pending_) restore();
        run_ = kIdle; pending_ = false;
    }
    bool running() const { return run_ == kMoving || pending_; }
    Run state() const { return run_; }

    static int effMode(const BrainIn& in) { return (in.lfoShape == kRandomL || in.lfoShape == kSeq) ? (int)kNonStop : in.trigMode; }
    static bool levelMode(const BrainIn& in) { const int m = effMode(in); return m == kNonStop || m == kMoment; }

    // ---- one control tick (dt seconds); beatEdge = a beat started inside this tick ----
    BrainOut tick(const BrainIn& in, float dt, bool beatEdge)
    {
        BrainOut o;
        if (pending_ && (!in.lfoSync || beatEdge)) { pending_ = false; begin(in); }
        const float T = std::fmax(in.lfoSec, 0.02f);
        if (run_ == kMoving)
        {
            if (seqRun_)
            {
                phase_ += dt / T;
                if (phase_ >= 1.0f)
                {
                    phase_ -= std::floor(phase_);
                    seqCur_ = (seqCur_ + 1) % std::max(1, std::min(in.steps, kMaxSteps));
                    stepSrc_ = seqCur_;
                    o.stepChanged = true;
                }
            }
            else if (rndRun_)
            {
                phase_ += dt / T;
                if (phase_ >= 1.0f) { phase_ -= std::floor(phase_); for (int i = 0; i < 3; ++i) q_[i] = rnd(); }
            }
            else if (cycle_)
            {
                const bool one = oneDirection(in.lfoShape);
                phase_ += dt / (one ? T : 2.0f * T);
                phase_ -= std::floor(phase_);
                float q;
                if (one) q = curve(in.lfoShape, phase_);
                else if (phase_ < 0.5f) q = curve(in.lfoShape, phase_ * 2.0f);
                else q = 1.0f - curve(in.lfoShape, phase_ * 2.0f - 1.0f);
                if (startB_) q = 1.0f - q;
                q_[0] = q_[1] = q_[2] = q;
            }
            else   // legs: ROUND TRIP (2) or ONE WAY (1)
            {
                phase_ += dt / T;
                if (phase_ >= 1.0f)
                {
                    phase_ = 0.0f;
                    legFrom_ = 1 - legFrom_;
                    if (--legsLeft_ <= 0)
                    {
                        run_ = kHolding;
                        q_[0] = q_[1] = q_[2] = (float)legFrom_;
                    }
                }
                if (run_ == kMoving)
                {
                    const float c = curve(in.lfoShape, phase_);
                    const float q = legFrom_ == 0 ? c : 1.0f - c;
                    q_[0] = q_[1] = q_[2] = q;
                }
            }
        }
        // what plays
        o.shape = (int)std::lround(in.live[0]);
        o.rate = in.live[1]; o.depth = in.live[2]; o.exp = in.live[3];
        const int st = clampStep(stepSrc_);
        if (src_[0] == kSrcStep) o.shape = (int)std::lround(in.step[st][0]);
        float* dst[3] = { &o.rate, &o.depth, &o.exp };
        for (int i = 0; i < 3; ++i)
        {
            switch (src_[i + 1])
            {
                case kSrcA: *dst[i] = in.a[i]; break;
                case kSrcB: *dst[i] = in.b[i]; break;
                case kSrcMorph: *dst[i] = in.a[i] + (in.b[i] - in.a[i]) * q_[i]; break;
                case kSrcStep: *dst[i] = in.step[st][i + 1]; break;
                default: break;
            }
        }
        o.shape = std::max(0, std::min(o.shape, (int)kNumTremShapes - 1));
        const bool rateMorph = src_[1] == kSrcMorph && run_ == kMoving && std::fabs(in.a[0] - in.b[0]) > 1e-4f;
        o.rateMoving = rateMorph;
        o.expTrem = run_ == kMoving && !seqRun_ && src_[3] == kSrcMorph;
        return o;
    }

    // ---- lamps ----
    // A / B lamps: 0..16 = the morph position, 17 A lit, 18 B lit, 19 both (SEQ playing), 20 none
    int flowCode(const BrainIn& in) const
    {
        if (run_ == kMoving && seqRun_) return 19;
        if (run_ == kMoving || run_ == kHolding)
        {
            float q = q_[0];
            if (rndRun_) for (int i = 0; i < 3; ++i) if (std::fabs(in.a[i] - in.b[i]) > 1e-4f) { q = q_[i]; break; }
            return std::max(0, std::min(16, (int)std::lround(q * 16.0f)));
        }
        if (endpoint_ == 1) return 17;
        if (endpoint_ == 2) return 18;
        return 20;
    }
    // the four lamps between A and B: 1..8 = a sequencer step, 9..12 = the morph position as a moving dot, 0 = dark
    int lampCode(const BrainIn& in) const
    {
        if (in.lfoShape == kSeq) return 1 + (run_ == kMoving ? seqCur_ : seqSel_);
        if (run_ == kMoving && !rndRun_) return 9 + std::max(0, std::min(3, (int)(q_[0] * 4.0f)));
        return 0;
    }
    int seqPlaying() const { return run_ == kMoving && seqRun_ ? seqCur_ : -1; }
    float position(int i = 0) const { return q_[i]; }

    // Bends (BENT "Brownout"): the board reboots.
    void reboot() { run_ = kIdle; pending_ = false; phase_ = 0.0f; restore(); }

    uint32_t rng = 0x9E3779B9u;

private:
    static int clampStep(int n) { return n < 0 ? 0 : (n >= kMaxSteps ? kMaxSteps - 1 : n); }
    float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (float)(rng >> 8) * (1.0f / 16777216.0f); }

    void snapshot() { for (int i = 0; i < 4; ++i) snap_[i] = src_[i]; snapStep_ = stepSrc_; }
    void restore() { for (int i = 0; i < 4; ++i) src_[i] = snap_[i]; stepSrc_ = snapStep_; }

    void requestStart(const BrainIn& in)
    {
        if (run_ == kIdle) snapshot();   // a restart from a hold keeps the settings from before the first trigger
        if (in.lfoSync) { pending_ = true; return; }
        begin(in);
    }
    void begin(const BrainIn& in)
    {
        const int m = effMode(in);
        seqRun_ = in.lfoShape == kSeq;
        rndRun_ = in.lfoShape == kRandomL;
        phase_ = 0.0f;
        if (seqRun_)
        {
            run_ = kMoving;
            seqCur_ = clampStep(std::min(seqSel_, std::max(1, in.steps) - 1));
            stepSrc_ = seqCur_;
            for (int i = 0; i < 4; ++i) src_[i] = kSrcStep;
            return;
        }
        // from Live: "it will jump to the A endpoint and start any modulation from there"
        const int from = endpoint_ == 2 ? 1 : 0;
        if (rndRun_)
        {
            run_ = kMoving; cycle_ = false;
            for (int i = 0; i < 3; ++i) q_[i] = rnd();
            for (int i = 1; i < 4; ++i) src_[i] = kSrcMorph;
            return;
        }
        if (m == kNonStop || m == kMoment)
        {
            run_ = kMoving; cycle_ = true; startB_ = from == 1;
            q_[0] = q_[1] = q_[2] = (float)from;
            for (int i = 1; i < 4; ++i) src_[i] = kSrcMorph;
            if (in.lfoShape == kSquareL) q_[0] = q_[1] = q_[2] = (float)(1 - from);
            return;
        }
        startLegs(m == kRoundTrip ? 2 : 1, from, true, in);
    }
    void startLegs(int legs, int from, bool fresh, const BrainIn& in)
    {
        (void)fresh;
        seqRun_ = rndRun_ = false; cycle_ = false;
        run_ = kMoving; legsLeft_ = legs; legFrom_ = from; phase_ = 0.0f;
        const float c = curve(in.lfoShape, 0.0f);
        q_[0] = q_[1] = q_[2] = from == 0 ? c : 1.0f - c;
        for (int i = 1; i < 4; ++i) src_[i] = kSrcMorph;
    }

    Src src_[4] = { kSrcLive, kSrcLive, kSrcLive, kSrcLive };
    Src snap_[4] = { kSrcLive, kSrcLive, kSrcLive, kSrcLive };
    int stepSrc_ = 0, snapStep_ = 0;
    int endpoint_ = 0;
    Run run_ = kIdle;
    bool pending_ = false, seqRun_ = false, rndRun_ = false, cycle_ = false, startB_ = false;
    int legsLeft_ = 0, legFrom_ = 0;
    float phase_ = 0.0f;
    float q_[3] = { 0, 0, 0 };
    int seqSel_ = 0, seqCur_ = 0;
};

}  // namespace tdz
