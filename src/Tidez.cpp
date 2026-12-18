// Tidez.cpp - Tidez: a stereo tremolo with A / B endpoint morphing, trigger modes, tap sync, an 8-step sequencer and an
// expression-driven second stage, for standalone MPCs. Modelled on the Crossflow tremolo & expression pedal.
//
// SPDX-License-Identifier: MIT
//
// Files: src/tidez_engine.h (the audio, signal flow at its top), src/tidez_brain.h (the pedal's control logic:
// endpoints, trigger modes, random LFO, sequencer), src/tidez_map.h (what each knob position means),
// src/tidez_params.h (the parameter list), src/tidez_programs.h (defaults + factory programs).
//
// This file reads the parameters, turns the pedal's buttons (keys) into actions, keeps the beat (MPC song tempo or
// tap), runs the brain every 16 samples, and keeps the MPC's screen in step:
//   * Keys are toggle parameters: any flip is one press. A program pick, a state load or a resume re-reads them as
//     the new baseline, so a load never presses a key (engineering.md, "Action buttons").
//   * What the plugin changes itself (a save to A / B, a swap, a clear, a recall from a preset slot, the tap tempo,
//     the lamps) is reported with audioMasterAutomate from process(): at most 16 a block, the lamps at most 12 a
//     second, and nothing in the 2 s after a load / resume (the preset-report rules in gc_preset_report.h).
//   * No threads, no allocation, no locks or I/O in process(). prepare() / reset() only raise flags.
//   * The four preset slots live in the plugin's extra state (atomics: the UI thread may save while audio runs).

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "tidez_brain.h"
#include "tidez_engine.h"
#include "tidez_map.h"
#include "tidez_params.h"
#include "tidez_programs.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace tdp;

class Tidez : public mpc::Plugin
{
public:
    Tidez() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        const float* d = tdz::defaults().v;
        auto knob = [&](const char* id, const char* name, int i) { addParam(floatParam(id, name, 0.0f, 1.0f, d[i], "", 3)); };
        auto sw = [&](const char* id, const char* name, int i) { addParam(boolParam(id, name, d[i] >= 0.5f)); };
        auto key = [&](const char* id, const char* name) { Param p = boolParam(id, name, false); addParam(p); };
        const std::vector<std::string> shapes = { "Saw Up", "Saw Down", "Shark", "Hump", "Sine", "Triangle", "Square", "Pulse", "Steps", "Random" };
        knob("volume", "Volume", kVolume);
        addParam(choiceParam("trem_shape", "Trem Shape", shapes, (int)d[kTremShape]));
        knob("trem_rate", "Trem Rate", kTremRate);
        knob("trem_depth", "Trem Depth", kTremDepth);
        knob("exp_out", "Exp Out", kExpOut);
        addParam(choiceParam("lfo_shape", "LFO Shape", { "Log Ramp", "Ramp", "Exp Ramp", "Log Tri", "Triangle", "Exp Tri", "Sine", "Square", "Random", "Seq" }, (int)d[kLfoShape]));
        knob("lfo_rate", "LFO Rate", kLfoRate);
        addParam(choiceParam("endpoint", "Endpoint", { "Live", "A", "B" }, (int)d[kEndpoint]));
        addParam(choiceParam("trig_mode", "Trig Mode", { "Non Stop", "Round Trip", "One Way", "Jump A/B", "Moment" }, (int)d[kTrigMode]));
        sw("trem_sync", "Trem Sync", kTremSync);
        sw("lfo_sync", "LFO Sync", kLfoSync);
        sw("engage", "Engage", kEngage);
        sw("trigger", "Trigger", kTrigger);
        key("tap", "Tap");
        key("key_a", "A");
        key("key_b", "B");
        key("key_clear", "Clear");
        addParam(choiceParam("preset", "Preset", { "Live", "1", "2", "3", "4" }, 0));
        key("key_preset", "Preset Key");
        key("key_store", "Store");
        addParam(floatParam("phase", "Phase", 0.0f, 359.0f, d[kPhase], "", 0));
        addParam(choiceParam("exp_src", "Exp Src", { "Trem", "LFO" }, (int)d[kExpSrc]));
        knob("rate_a", "Rate A", kRateA);
        knob("depth_a", "Depth A", kDepthA);
        knob("exp_a", "Exp A", kExpA);
        knob("rate_b", "Rate B", kRateB);
        knob("depth_b", "Depth B", kDepthB);
        knob("exp_b", "Exp B", kExpB);
        key("save_a", "Save A");
        key("save_b", "Save B");
        key("swap", "Swap");
        addParam(intParam("steps", "Steps", 1, 8, (int)d[kSteps]));
        static const char* const sid[8][4] = {
            { "s1_shape", "s1_rate", "s1_depth", "s1_exp" }, { "s2_shape", "s2_rate", "s2_depth", "s2_exp" },
            { "s3_shape", "s3_rate", "s3_depth", "s3_exp" }, { "s4_shape", "s4_rate", "s4_depth", "s4_exp" },
            { "s5_shape", "s5_rate", "s5_depth", "s5_exp" }, { "s6_shape", "s6_rate", "s6_depth", "s6_exp" },
            { "s7_shape", "s7_rate", "s7_depth", "s7_exp" }, { "s8_shape", "s8_rate", "s8_depth", "s8_exp" } };
        static const char* const snm[8][4] = {
            { "S1 Shape", "S1 Rate", "S1 Depth", "S1 Exp" }, { "S2 Shape", "S2 Rate", "S2 Depth", "S2 Exp" },
            { "S3 Shape", "S3 Rate", "S3 Depth", "S3 Exp" }, { "S4 Shape", "S4 Rate", "S4 Depth", "S4 Exp" },
            { "S5 Shape", "S5 Rate", "S5 Depth", "S5 Exp" }, { "S6 Shape", "S6 Rate", "S6 Depth", "S6 Exp" },
            { "S7 Shape", "S7 Rate", "S7 Depth", "S7 Exp" }, { "S8 Shape", "S8 Rate", "S8 Depth", "S8 Exp" } };
        for (int s = 0; s < 8; ++s)
        {
            addParam(choiceParam(sid[s][0], snm[s][0], shapes, (int)d[stepParam(s, 0)]));
            for (int f = 1; f < 4; ++f) knob(sid[s][f], snm[s][f], stepParam(s, f));
        }
        addParam(choiceParam("input", "Input", { "Stereo", "Mono" }, (int)d[kInput]));
        addParam(choiceParam("type", "Type", { "VCA", "Opto", "Harmonic" }, (int)d[kType]));
        knob("smooth", "Smooth", kSmooth);
        addParam(choiceParam("exp_dest", "Exp Dest", { "Off", "Lowpass", "Highpass", "Pan", "Drive" }, (int)d[kExpDest]));
        addParam(choiceParam("clock", "Clock", { "MPC", "Tap" }, (int)d[kClock]));
        addParam(floatParam("tap_bpm", "Tap BPM", tdz::kMinBpm, tdz::kMaxBpm, d[kTapBpm], "", 1));
        auto disp = [&](const char* id, const char* name, int mx, int def) { Param p = intParam(id, name, 0, mx, def); p.automatable = false; addParam(p); };
        disp("d_flow", "Flow Lamps", 20, 20);
        disp("d_lamp", "Step Lamps", 12, 0);
        disp("d_beat", "Beat Lamp", 1, 0);
        disp("d_enabled", "Morph Lamps", 7, 0);
        // BENT page: the control board after a circuit bender got to it. Plugin-only; inert while Bend is down.
        knob("b_xtal", "Xtal", kBXtal);          // the MCU's clock pot: every rate sags and wanders
        knob("b_bleed", "Bleed", kBBleed);       // the VCA's control voltage leaks into the audio: thump and tick
        knob("b_bitrot", "Bit Rot", kBBitRot);   // fewer DAC bits on the gain: a staircase tremolo
        knob("b_starve", "Starve", kBStarve);    // starved VCA rail: troughs sputter, peaks squash
        knob("b_xfm", "X-FM", kBXfm);            // EXP OUT patched back into the rate CV
        knob("b_glitch", "Glitch", kBGlitch);    // firmware stalls: phase skips, held gains
        addParam(choiceParam("b_core", "Core", { "Stock", "Overclk", "Brownout" }, 0));
        addParam(boolParam("b_bend", "Bend", false));   // the master toggle: down = stock, bit for bit
        if (numParams() != kNumParams) mpc::log("Tidez: parameter count mismatch");
        for (int s = 0; s < 4; ++s) { slotSaved_[s].store(false); for (int i = 0; i < kNumParams; ++i) slot_[s][i].store(d[i]); }
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 48000.0, std::memory_order_release);
        resetPending_.store(true, std::memory_order_release);
    }
    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { fs_ = (float)newFs; engine_.prepare(fs_); }
        float v[kNumParams];
        for (int i = 0; i < kNumParams; ++i) v[i] = get(i);
        if (resetPending_.exchange(false, std::memory_order_acq_rel) || first_) resync(v);

        tdz::BrainIn bin = brainIn(v);
        const bool lvl = tdz::Brain::levelMode(bin);

        // ---- what the host changed (knobs, picks) ----
        auto moved = [&](int i) { return std::fabs(v[i] - last_[i]) > 1e-6f; };
        auto flipped = [&](int i) { return std::fabs(v[i] - last_[i]) > 0.25f; };
        for (int k = 0; k < 4; ++k)
        {
            static const int kn[4] = { kTremShape, kTremRate, kTremDepth, kExpOut };
            if (moved(kn[k])) brain_.knobMoved(k);
        }
        const int modeKey = modeKeyOf(bin);
        if (modeKey != modeKey_)
        {
            const bool wasLevel = lvlKey(modeKey_);
            modeKey_ = modeKey;
            brain_.stop();
            if (getBool(kTrigger) && lvl)
            {
                if (wasLevel) brain_.setLevel(true, bin);   // NON STOP into RND / SEQ with the trigger down keeps running
                else setOwn(kTrigger, 0.0f), v[kTrigger] = 0.0f, last_[kTrigger] = 0.0f;   // a one-shot toggle left on: not a start
            }
        }
        if (moved(kEndpoint)) { brain_.select(std::clamp((int)std::lround(v[kEndpoint]), 0, 2)); levelOff(lvl); }
        if (moved(kPreset)) recallSlot((int)std::lround(v[kPreset]), v);

        // ---- the footswitches and buttons ----
        if (flipped(kTrigger))
        {
            if (lvl) brain_.setLevel(v[kTrigger] >= 0.5f, bin);
            else brain_.press(bin);
        }
        if (flipped(kTapKey)) tap();
        const bool seq = (int)std::lround(v[kLfoShape]) == tdz::kSeq;
        if (flipped(kKeyA))
        {
            if (seq) saveStep(v);
            else { const int e = brain_.endpoint() == 1 && brain_.state() == tdz::Brain::kIdle ? 0 : 1; pickEndpoint(e); levelOff(lvl); }
        }
        if (flipped(kKeyB))
        {
            if (seq) { const int n = std::max(1, (int)std::lround(v[kSteps]) - 1); setOwn(kSteps, (float)n); brain_.setSeqSelected(std::min(brain_.seqSelected(), n - 1)); }
            else { const int e = brain_.endpoint() == 2 && brain_.state() == tdz::Brain::kIdle ? 0 : 2; pickEndpoint(e); levelOff(lvl); }
        }
        if (flipped(kKeyClear))
        {
            if (seq)
            {
                const int steps = std::clamp((int)std::lround(v[kSteps]), 1, 8);
                const int next = (brain_.seqSelected() + 1) % std::min(steps + 1, 8);
                if (next < steps) brain_.recallStep(next); else brain_.setSeqSelected(next);
                levelOff(lvl);
            }
            else clearEndpoints(lvl);
        }
        if (flipped(kSaveA)) saveEndpoint(0);
        if (flipped(kSaveB)) saveEndpoint(1);
        if (flipped(kSwap)) swapEndpoints();
        if (flipped(kKeyPreset)) { const int p = (getInt(kPreset) + 1) % 5; setOwn(kPreset, (float)p); recallSlot(p, v); }
        if (flipped(kKeyStore)) storeSlot();

        // re-read: the actions above may have changed parameters
        for (int i = 0; i < kNumParams; ++i) v[i] = get(i);
        bin = brainIn(v);
        // NON STOP / MOMENT: the TRIGGER switch shows whether it runs (a press of A or B stops it)
        if (tdz::Brain::levelMode(bin) && brain_.running() != (v[kTrigger] >= 0.5f) && !brain_.running())
            setOwn(kTrigger, 0.0f), v[kTrigger] = 0.0f;
        for (int i = 0; i < kNumParams; ++i) last_[i] = v[i];

        // ---- settings ----
        tdz::Settings s;
        s.engaged = v[kEngage] >= 0.5f;
        s.volume = tdz::volGain(v[kVolume]);
        s.type = std::clamp((int)std::lround(v[kType]), 0, (int)tdz::kNumTypes - 1);
        s.smoothMs = tdz::smoothMs(v[kSmooth]);
        s.mono = (int)std::lround(v[kInput]) == 1;
        s.phase = std::clamp(v[kPhase], 0.0f, 359.0f) / 360.0f;
        s.dest = std::clamp((int)std::lround(v[kExpDest]), 0, (int)tdz::kNumDests - 1);
        s.bend = v[kBend] >= 0.5f;
        s.xtal = v[kBXtal]; s.bleed = v[kBBleed]; s.bitrot = v[kBBitRot]; s.starve = v[kBStarve];
        s.xfm = v[kBXfm]; s.glitch = v[kBGlitch]; s.core = std::clamp((int)std::lround(v[kBCore]), 0, 2);
        engine_.set(s);
        const bool tremSync = v[kTremSync] >= 0.5f;
        const bool expTremSrc = (int)std::lround(v[kExpSrc]) == 0;
        const bool unlockable = s.bend && (s.xtal > 0.0f || s.xfm > 0.0f || s.core != tdz::kStock || s.glitch > 0.0f);

        // ---- the beat ----
        const auto& t = ctx.transport;
        const bool mpcClock = (int)std::lround(v[kClock]) == 0;
        float bpm = std::clamp(v[kTapBpm], tdz::kMinBpm, tdz::kMaxBpm);
        if (mpcClock && t.valid && t.tempoValid && t.bpm > 1.0) bpm = (float)std::clamp(t.bpm, 30.0, 600.0);
        bpm_ = bpm;
        const bool hostBeat = mpcClock && t.valid && t.playing && t.ppqValid;
        if (hostBeat) beat_ = t.ppqPos;
        const double beatInc = (double)bpm / 60.0 / (double)fs_;

        // ---- run: brain + engine, one control tick at a time ----
        const int n = ctx.numFrames;
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        bin.lfoSec = tdz::lfoSec(v[kLfoRate], v[kLfoSync] >= 0.5f, bpm);
        int pos = 0;
        while (pos < n)
        {
            const int m = std::min(tdz::kTick, n - pos);
            const double b0 = beat_, b1 = beat_ + beatInc * m;
            const bool edge = std::floor(b1) > std::floor(b0);
            const tdz::BrainOut bo = brain_.tick(bin, (float)m / fs_ * lfoMul_, edge);
            heard_[0] = (float)bo.shape; heard_[1] = bo.rate; heard_[2] = bo.depth; heard_[3] = bo.exp;
            tdz::Ctl c;
            c.shape = bo.shape;
            c.hz = tdz::tremHz(bo.rate, tremSync, bpm);
            c.depth = bo.depth;
            c.exp = bo.exp;
            c.expTrem = bo.expTrem && expTremSrc;
            c.expA = v[kExpA]; c.expB = v[kExpB];
            c.lock = tremSync && !bo.rateMoving && !unlockable;
            if (c.lock)
            {
                const double cyc = b0 * (double)tdz::kRatioCpb[tdz::ratioIndex(bo.rate)];
                c.lockPhase = (float)(cyc - std::floor(cyc));
            }
            c.restart = bo.stepChanged && !tremSync;
            lfoMul_ = engine_.control(c);
            if (engine_.rebooted()) brain_.reboot();
            engine_.render(inL + pos, inR + pos, outL + pos, outR + pos, m);
            beat_ = b1;
            pos += m;
        }
        if (beat_ > 1.0e6) beat_ -= std::floor(beat_);
        clock_ += (uint64_t)n;

        lamps(bin, n);
        reportSome();
    }

    // ---- state: parameters (framework) + the four preset slots ----
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        out.push_back('T'); out.push_back('D'); out.push_back('Z'); out.push_back(1);
        const uint16_t np = (uint16_t)kNumParams;
        for (int s = 0; s < 4; ++s)
        {
            out.push_back(slotSaved_[s].load(std::memory_order_relaxed) ? 1 : 0);
            out.push_back((uint8_t)(np & 0xff)); out.push_back((uint8_t)(np >> 8));
            for (int i = 0; i < kNumParams; ++i)
            {
                const float f = slot_[s][i].load(std::memory_order_relaxed);
                uint8_t b[4];
                std::memcpy(b, &f, 4);
                out.insert(out.end(), b, b + 4);
            }
        }
    }
    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (data == nullptr || size < 4 || data[0] != 'T' || data[1] != 'D' || data[2] != 'Z' || data[3] != 1) return;
        size_t pos = 4;
        for (int s = 0; s < 4 && pos + 3 <= size; ++s)
        {
            const bool saved = data[pos] != 0;
            const int np = data[pos + 1] | (data[pos + 2] << 8);
            pos += 3;
            if (pos + (size_t)np * 4 > size) break;
            for (int i = 0; i < np; ++i)
            {
                float f;
                std::memcpy(&f, data + pos + (size_t)i * 4, 4);
                if (i < kNumParams && std::isfinite(f)) slot_[s][i].store(f, std::memory_order_relaxed);
            }
            slotSaved_[s].store(saved, std::memory_order_relaxed);
            pos += (size_t)np * 4;
        }
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[48];
        const bool tsync = getBool(kTremSync), lsync = getBool(kLfoSync);
        auto pct = [&](float x) { std::snprintf(buf, sizeof buf, "%d %%", (int)std::lround(tdz::u01(x) * 100.0f)); return std::string(buf); };
        auto rate = [&](float k) -> std::string
        {
            if (tsync) return tdz::kRatioName[tdz::ratioIndex(k)];
            const float hz = tdz::tremHzFree(k);
            std::snprintf(buf, sizeof buf, hz < 10.0f ? "%.2f Hz" : "%.1f Hz", (double)hz);
            return buf;
        };
        auto heel = [&](float x) -> std::string
        {
            if (x <= 0.005f) return "Heel";
            if (x >= 0.995f) return "Toe";
            return pct(x);
        };
        switch (index)
        {
            case kVolume:
            {
                const float g = tdz::volGain(v);
                if (g <= 0.0f) { out = "Off"; return true; }
                const float db = 20.0f * std::log10(g);
                if (std::fabs(db) < 0.05f) { out = "Unity"; return true; }
                std::snprintf(buf, sizeof buf, "%+.1f dB", (double)db); out = buf; return true;
            }
            case kTremRate: case kRateA: case kRateB: out = rate(v); return true;
            case kTremDepth: case kDepthA: case kDepthB: out = v <= 0.004f ? "Off" : pct(v); return true;
            case kExpOut: case kExpA: case kExpB: out = heel(v); return true;
            case kLfoRate:
            {
                if (lsync) { out = tdz::kLfoBeatName[tdz::beatIndex(v)]; return true; }
                const float s = tdz::lfoSecFree(v);
                std::snprintf(buf, sizeof buf, s < 10.0f ? "%.2f s" : "%.1f s", (double)s); out = buf; return true;
            }
            case kPhase:
            {
                const int deg = (int)std::lround(v);
                if (deg == 0) out = "0 (L = R)"; else if (deg == 180) out = "180 Ping Pong";
                else { std::snprintf(buf, sizeof buf, "%d deg", deg); out = buf; }
                return true;
            }
            case kSmooth: std::snprintf(buf, sizeof buf, "%.1f ms", (double)tdz::smoothMs(v)); out = buf; return true;
            case kTapBpm: std::snprintf(buf, sizeof buf, "%.1f BPM", (double)v); out = buf; return true;
            case kBXtal: case kBBleed: case kBBitRot: case kBStarve: case kBXfm: case kBGlitch:
                out = v <= 0.004f ? "Off" : pct(v); return true;
            default: break;
        }
        if (isKey(index)) { out = "Press"; return true; }
        if (index >= kS1Shape && index <= kS8Exp)
        {
            const int f = (index - kS1Shape) % 4;
            if (f == 1) { out = rate(v); return true; }
            if (f == 2) { out = v <= 0.004f ? "Off" : pct(v); return true; }
            if (f == 3) { out = heel(v); return true; }
        }
        if (index == kDFlow) { const int c = (int)std::lround(v); out = c == 17 ? "A" : c == 18 ? "B" : c == 19 ? "Seq" : c == 20 ? "Live" : pct((float)c / 16.0f); return true; }
        if (index < kNumParams && param(index).kind == mpc::Param::Kind::Float) { out = pct(v); return true; }
        return false;
    }

private:
    static constexpr int kPerBlock = 16;

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Tidez";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('T', 'd', 'e', 'z');   // == "uid" in plugin.json
        i.version = 1000;                               // 0.1.0
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    void addPrograms()
    {
        for (const tdz::ProgDef& pd : tdz::programs())
        {
            std::vector<float> pv((size_t)numParams());
            for (int i = 0; i < numParams(); ++i) pv[(size_t)i] = param(i).def;
            for (const tdz::KV& x : pd.kv) pv[(size_t)x.p] = x.v;
            addProgram(pd.name, pv);
        }
    }

    tdz::BrainIn brainIn(const float* v) const
    {
        tdz::BrainIn b;
        b.live[0] = v[kTremShape]; b.live[1] = v[kTremRate]; b.live[2] = v[kTremDepth]; b.live[3] = v[kExpOut];
        b.a[0] = v[kRateA]; b.a[1] = v[kDepthA]; b.a[2] = v[kExpA];
        b.b[0] = v[kRateB]; b.b[1] = v[kDepthB]; b.b[2] = v[kExpB];
        b.lfoShape = std::clamp((int)std::lround(v[kLfoShape]), 0, (int)tdz::kNumLfoShapes - 1);
        b.trigMode = std::clamp((int)std::lround(v[kTrigMode]), 0, (int)tdz::kNumTrigModes - 1);
        b.lfoSync = v[kLfoSync] >= 0.5f;
        b.lfoSec = tdz::lfoSec(v[kLfoRate], b.lfoSync, bpm_);
        b.steps = std::clamp((int)std::lround(v[kSteps]), 1, 8);
        for (int s = 0; s < 8; ++s) for (int f = 0; f < 4; ++f) b.step[s][f] = v[stepParam(s, f)];
        return b;
    }
    static int modeKeyOf(const tdz::BrainIn& b)
    {
        return tdz::Brain::effMode(b) * 4 + (b.lfoShape == tdz::kSeq ? 1 : 0) + (b.lfoShape == tdz::kRandomL ? 2 : 0);
    }
    static bool lvlKey(int key) { const int m = key / 4; return m == tdz::kNonStop || m == tdz::kMoment; }

    // After a resume, a state load or a program pick: take every parameter as the new baseline (keys are not
    // pressed), put the brain where the parameters say, and keep quiet for 2 s.
    void resync(const float* v)
    {
        if (first_) engine_.prepare(fs_);
        engine_.reset();
        for (int i = 0; i < kNumParams; ++i) last_[i] = v[i];
        brain_.reset();
        brain_.select(std::clamp((int)std::lround(v[kEndpoint]), 0, 2));
        const tdz::BrainIn b = brainIn(v);
        modeKey_ = modeKeyOf(b);
        if (tdz::Brain::levelMode(b) && v[kTrigger] >= 0.5f) brain_.setLevel(true, b);   // a saved running LFO restarts
        for (int i = 0; i < kNumParams; ++i) report_[i] = false;
        reportCount_ = 0;
        quietUntil_ = clock_ + (uint64_t)(2.0f * fs_);
        lastTap_ = 0; taps_ = 0; dispWait_ = 0;
        for (int i = 0; i < 4; ++i) shown_[i] = -1;
        first_ = false;
    }

    void levelOff(bool lvl) { if (lvl && getBool(kTrigger)) setOwn(kTrigger, 0.0f); }

    void pickEndpoint(int e)
    {
        brain_.select(e);
        if (getInt(kEndpoint) != e) setOwn(kEndpoint, (float)e);
    }
    void saveEndpoint(int which)   // what you hear -> A or B ("it will always save what you're hearing")
    {
        const int base = which == 0 ? kRateA : kRateB;
        for (int i = 0; i < 3; ++i) setOwn(base + i, tdz::u01(heard_[i + 1]));
    }
    void swapEndpoints()
    {
        float a[3], b[3];
        for (int i = 0; i < 3; ++i) { a[i] = get(kRateA + i); b[i] = get(kRateB + i); }
        for (int i = 0; i < 3; ++i) { setOwn(kRateA + i, b[i]); setOwn(kRateB + i, a[i]); }
    }
    void clearEndpoints(bool lvl)   // A = B = what you hear: nothing left to morph; back to Live
    {
        for (int i = 0; i < 3; ++i) { const float h = tdz::u01(heard_[i + 1]); setOwn(kRateA + i, h); setOwn(kRateB + i, h); }
        pickEndpoint(0);
        levelOff(lvl);
    }
    void saveStep(const float* v)   // SEQ: A (+) saves what you hear to the selected step; the empty one adds a step
    {
        const int sel = brain_.seqSelected();
        for (int f = 0; f < 4; ++f) setOwn(stepParam(sel, f), f == 0 ? (float)std::lround(heard_[0]) : tdz::u01(heard_[f]));
        const int steps = std::clamp((int)std::lround(v[kSteps]), 1, 8);
        if (sel >= steps && steps < 8) setOwn(kSteps, (float)(sel + 1));
        brain_.recallStep(sel);
    }

    // ---- preset slots ----
    static bool inSlot(int i) { return !isKey(i) && !isDisplay(i) && i != kPreset; }
    void storeSlot()
    {
        int p = getInt(kPreset);
        if (p <= 0) { p = 1; setOwn(kPreset, 1.0f); }
        for (int i = 0; i < kNumParams; ++i) if (inSlot(i)) slot_[p - 1][i].store(get(i), std::memory_order_relaxed);
        slotSaved_[p - 1].store(true, std::memory_order_relaxed);
    }
    void recallSlot(int p, float* v)
    {
        if (p < 1 || p > 4 || !slotSaved_[p - 1].load(std::memory_order_relaxed)) return;
        for (int i = 0; i < kNumParams; ++i)
        {
            if (!inSlot(i)) continue;
            const float f = slot_[p - 1][i].load(std::memory_order_relaxed);
            if (std::fabs(get(i) - f) > 1e-6f) setOwn(i, f);
            v[i] = get(i);
            last_[i] = v[i];   // the recall is not a knob move
        }
        brain_.reset();
        brain_.select(std::clamp((int)std::lround(v[kEndpoint]), 0, 2));
        const tdz::BrainIn b = brainIn(v);
        modeKey_ = modeKeyOf(b);
        if (tdz::Brain::levelMode(b) && v[kTrigger] >= 0.5f) brain_.setLevel(true, b);
    }

    // ---- tap tempo: 100 ms .. 2 s between taps; one tap re-syncs the beat ----
    void tap()
    {
        const uint64_t now = clock_;
        if (lastTap_ != 0)
        {
            const double dt = (double)(now - lastTap_) / (double)fs_;
            if (dt >= 0.1 && dt <= 2.0)
            {
                for (int i = 2; i > 0; --i) iv_[i] = iv_[i - 1];
                iv_[0] = dt;
                taps_ = std::min(taps_ + 1, 3);
                double sum = 0.0;
                for (int i = 0; i < taps_; ++i) sum += iv_[i];
                const float bpm = (float)std::clamp(60.0 * taps_ / sum, 30.0, 600.0);
                setOwn(kTapBpm, std::round(bpm * 10.0f) / 10.0f);
            }
            else taps_ = 0;
        }
        lastTap_ = now == 0 ? 1 : now;
        beat_ = std::floor(beat_) + 1.0;   // the beat starts now
    }

    // ---- lamps (display-only parameters), at most 12 reports a second, none while loading ----
    void lamps(const tdz::BrainIn& b, int frames)
    {
        int want[4];
        want[0] = brain_.flowCode(b);
        want[1] = brain_.lampCode(b);
        const double fr = beat_ - std::floor(beat_);
        want[2] = fr < 0.2 ? 1 : 0;
        want[3] = (std::fabs(b.a[0] - b.b[0]) > 1e-4f ? 1 : 0) | (std::fabs(b.a[1] - b.b[1]) > 1e-4f ? 2 : 0)
                  | (std::fabs(b.a[2] - b.b[2]) > 1e-4f ? 4 : 0);
        dispWait_ -= frames;
        if (dispWait_ > 0 || clock_ < quietUntil_) return;
        static const int order[4] = { 2, 0, 1, 3 };   // the beat first: a late blink is the most visible
        for (int k = 0; k < 4; ++k)
        {
            const int i = order[k];
            if (want[i] == shown_[i] && want[i] == getInt(kDFlow + i)) continue;
            shown_[i] = want[i];
            set(kDFlow + i, (float)want[i]);
            notifyHostParameterChanged(kDFlow + i);
            dispWait_ = (int)(fs_ / 12.0f);
            return;
        }
    }

    // ---- our own parameter writes, reported a few a block ----
    void setOwn(int i, float plain)
    {
        set(i, plain);
        if (!report_[i]) { report_[i] = true; ++reportCount_; }
    }
    void reportSome()
    {
        if (reportCount_ == 0 || clock_ < quietUntil_) return;
        int done = 0;
        for (int i = 0; i < kNumParams && done < kPerBlock; ++i)
            if (report_[i]) { report_[i] = false; --reportCount_; ++done; notifyHostParameterChanged(i); }
        if (reportCount_ == 0) requestDisplayUpdate();
    }

    tdz::Engine engine_;
    tdz::Brain brain_;
    float fs_ = 48000.0f;
    float bpm_ = 120.0f, lfoMul_ = 1.0f;
    double beat_ = 0.0;
    uint64_t clock_ = 0, quietUntil_ = 0, lastTap_ = 0;
    double iv_[3] = { 0.5, 0.5, 0.5 };
    int taps_ = 0, modeKey_ = 0, dispWait_ = 0;
    int shown_[4] = { -1, -1, -1, -1 };
    float last_[kNumParams] = {};
    float heard_[4] = { 4, 0.5f, 0.5f, 0.5f };
    bool report_[kNumParams] = {};
    int reportCount_ = 0;
    bool first_ = true;
    std::atomic<float> slot_[4][kNumParams];
    std::atomic<bool> slotSaved_[4];
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ true };
};

GC_PLUGIN_ENTRY(Tidez)
