// Tidez tests: the brain on its own (every trigger mode's path, RND, SEQ, synced start) and the real plugin through its
// VST2 entry point (trem rate / depth / phase measured, bypass exact, Bend Off bit-identical, keys, save / swap / clear,
// preset slots and state, tap tempo, MPC beat lock, every program rendered and level-checked, CPU).
// Build and run: python tools/run_tests.py
#include "../src/Tidez.cpp"

#include <chrono>
#include <cstdio>
#include <functional>
#include <vector>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const double FS = 48000.0;
static VstTimeInfo g_t{};

static VstIntPtr hostCb(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    switch (op)
    {
        case audioMasterVersion: return 2400;
        case audioMasterGetSampleRate: return (VstIntPtr)FS;
        case audioMasterGetTime: return (VstIntPtr)&g_t;
        default: return 0;
    }
}

struct Plug
{
    AEffect* e = nullptr;
    std::vector<float> L, R;   // last render
    Plug(int block = 128)
    {
        g_t = VstTimeInfo{};
        g_t.sampleRate = FS; g_t.tempo = 120.0;
        g_t.flags = kVstTempoValid;
        e = VSTPluginMain(&hostCb);
        d(effOpen); d(effSetSampleRate, 0, 0, nullptr, (float)FS); d(effSetBlockSize, 0, block); d(effMainsChanged, 0, 1);
    }
    ~Plug() { d(effMainsChanged, 0, 0); d(effClose); }
    VstIntPtr d(VstInt32 op, VstInt32 i = 0, VstIntPtr v = 0, void* p = nullptr, float o = 0.0f) { return e->dispatcher(e, op, i, v, p, o); }
    Tidez* pl() const { return static_cast<Tidez*>(static_cast<mpc::Plugin*>(e->object)); }
    void setPlain(int i, float plain) { e->setParameter(e, i, pl()->param(i).toNormalised(plain)); }
    float plain(int i) const { return pl()->get(i); }
    void press(int key) { setPlain(key, plain(key) >= 0.5f ? 0.0f : 1.0f); }
    void program(int p) { d(effSetProgram, 0, p); }
    // render n frames with input f(i) (both channels unless fr is given), blocks of `blk`
    void run(int n, const std::function<float(int)>& f, int blk = 128, const std::function<float(int)>& fr = nullptr)
    {
        L.assign((size_t)n, 0.0f); R.assign((size_t)n, 0.0f);
        std::vector<float> a((size_t)blk), b((size_t)blk);
        for (int i = 0; i < n; i += blk)
        {
            const int m = std::min(blk, n - i);
            for (int k = 0; k < m; ++k) { a[(size_t)k] = f(i + k); b[(size_t)k] = fr ? fr(i + k) : a[(size_t)k]; }
            float* ins[2] = { a.data(), b.data() };
            e->processReplacing(e, ins, ins, m);
            for (int k = 0; k < m; ++k) { L[(size_t)(i + k)] = a[(size_t)k]; R[(size_t)(i + k)] = b[(size_t)k]; }
            g_t.samplePos += m;
            g_t.ppqPos += m / FS * g_t.tempo / 60.0;
        }
    }
    void settle(int n = (int)(2.2 * FS)) { run(n, [](int) { return 0.0f; }); }   // past the 2 s quiet time
};

static float dc(int) { return 0.5f; }
static float noiseAt(int i) { uint32_t x = (uint32_t)i * 2654435761u; x ^= x >> 15; x *= 2246822519u; x ^= x >> 13; return (float)(x & 0xFFFF) / 32768.0f - 1.0f; }
static float music(int i)   // a plucked, chord-ish test signal (about -15 dBFS RMS)
{
    static const float f[4] = { 110.0f, 164.8f, 220.0f, 329.6f };
    const int per = (int)(FS * 0.5);
    const float t = (float)(i % per) / (float)FS;
    float s = 0.0f;
    for (int k = 0; k < 4; ++k) s += std::sin(6.2831853f * f[(i / per + k) & 3] * t) * 0.12f;
    return s * (0.4f + 0.6f * std::exp(-t * 3.0f)) + 0.02f * noiseAt(i);
}

// the gain envelope of a DC render: out / in
static std::vector<float> gainOf(const std::vector<float>& x) { std::vector<float> g(x.size()); for (size_t i = 0; i < x.size(); ++i) g[i] = x[i] / 0.5f; return g; }
static double periodOf(const std::vector<float>& g, int from, int to)   // mean distance between upward mid crossings
{
    float lo = 1e9f, hi = -1e9f;
    for (int i = from; i < to; ++i) { lo = std::min(lo, g[(size_t)i]); hi = std::max(hi, g[(size_t)i]); }
    const float mid = 0.5f * (lo + hi);
    int first = -1, last = -1, n = 0;
    for (int i = from + 1; i < to; ++i)
        if (g[(size_t)i - 1] < mid && g[(size_t)i] >= mid) { if (first < 0) first = i; last = i; ++n; }
    return n >= 2 ? (double)(last - first) / (n - 1) : 0.0;
}
static void range(const std::vector<float>& g, int from, int to, float& lo, float& hi)
{
    lo = 1e9f; hi = -1e9f;
    for (int i = from; i < to; ++i) { lo = std::min(lo, g[(size_t)i]); hi = std::max(hi, g[(size_t)i]); }
}
static double rms(const std::vector<float>& x, int from, int to) { double s = 0; for (int i = from; i < to; ++i) s += (double)x[(size_t)i] * x[(size_t)i]; return std::sqrt(s / std::max(1, to - from)); }
static double db(double r) { return 20.0 * std::log10(std::max(r, 1e-12)); }

// ------------------------------------------------------------------------------------------------------------------
static void brainTests()
{
    using namespace tdz;
    BrainIn in;
    in.a[0] = 0.2f; in.b[0] = 0.8f; in.a[1] = 0.1f; in.b[1] = 0.9f; in.a[2] = in.b[2] = 0.5f;
    in.lfoSec = 1.0f; in.lfoShape = kTriL;
    const float dt = 0.001f;
    auto runFor = [&](Brain& b, float sec) { BrainOut o; for (int i = 0; i < (int)(sec / dt + 0.5f); ++i) o = b.tick(in, dt, false); return o; };

    // NON STOP, from A: A -> B in T, back in T, cycling; stop returns to Live
    {
        Brain b; b.reset(); in.trigMode = kNonStop;
        b.select(1);
        b.setLevel(true, in);
        BrainOut o = runFor(b, 0.5f);
        CHECK(std::fabs(o.depth - 0.5f) < 0.02f, "non stop: half way at T/2 (depth %.3f)", o.depth);
        o = runFor(b, 0.5f);
        CHECK(std::fabs(o.depth - 0.9f) < 0.02f, "non stop: at B after T (%.3f)", o.depth);
        o = runFor(b, 1.0f);
        CHECK(std::fabs(o.depth - 0.1f) < 0.02f, "non stop: back at A after 2T (%.3f)", o.depth);
        CHECK(o.rateMoving, "non stop: rate morphing");
        b.setLevel(false, in);
        in.live[2] = 0.33f;
        o = runFor(b, 0.01f);
        CHECK(std::fabs(o.depth - 0.1f) < 1e-4f, "non stop stopped: back to A (it was recalled) (%.3f)", o.depth);
        b.knobMoved(2);
        o = runFor(b, 0.01f);
        CHECK(std::fabs(o.depth - 0.33f) < 1e-4f, "a moved knob is heard (%.3f)", o.depth);
    }
    // from Live: jumps to A, stop returns to Live
    {
        Brain b; b.reset(); in.live[2] = 0.6f;
        b.setLevel(true, in);
        BrainOut o = runFor(b, 0.002f);
        CHECK(o.depth < 0.12f, "from Live: starts at A (%.3f)", o.depth);
        b.setLevel(false, in);
        o = runFor(b, 0.002f);
        CHECK(std::fabs(o.depth - 0.6f) < 1e-4f, "from Live: stop returns to the knob (%.3f)", o.depth);
    }
    // ROUND TRIP: A -> B -> A and hold A
    {
        Brain b; b.reset(); in.trigMode = kRoundTrip; b.select(1);
        b.press(in);
        BrainOut o = runFor(b, 1.0f);
        CHECK(std::fabs(o.depth - 0.9f) < 0.02f, "round trip: at B after T (%.3f)", o.depth);
        o = runFor(b, 1.0f);
        CHECK(std::fabs(o.depth - 0.1f) < 0.02f, "round trip: back at A (%.3f)", o.depth);
        o = runFor(b, 1.0f);
        CHECK(std::fabs(o.depth - 0.1f) < 1e-4f && b.state() == Brain::kHolding, "round trip: holds A (%.3f)", o.depth);
        // press while moving: back to the start
        b.press(in); runFor(b, 0.5f); b.press(in);
        o = runFor(b, 0.01f);
        CHECK(std::fabs(o.depth - 0.1f) < 1e-4f && b.state() == Brain::kIdle, "round trip: a press while moving returns (%.3f)", o.depth);
    }
    // ONE WAY: A -> B and hold; the next press comes back
    {
        Brain b; b.reset(); in.trigMode = kOneWay; b.select(1);
        b.press(in);
        BrainOut o = runFor(b, 1.2f);
        CHECK(std::fabs(o.depth - 0.9f) < 1e-3f && b.state() == Brain::kHolding, "one way: holds B (%.3f)", o.depth);
        b.press(in);
        o = runFor(b, 0.5f);
        CHECK(o.depth < 0.85f && o.depth > 0.15f, "one way: on its way back (%.3f)", o.depth);
        o = runFor(b, 0.7f);
        CHECK(std::fabs(o.depth - 0.1f) < 1e-3f, "one way: back at A (%.3f)", o.depth);
    }
    // JUMP A/B
    {
        Brain b; b.reset(); in.trigMode = kJump; b.select(1);
        b.press(in);
        BrainOut o = runFor(b, 0.01f);
        CHECK(std::fabs(o.depth - 0.9f) < 1e-4f, "jump: A -> B (%.3f)", o.depth);
        b.press(in); o = runFor(b, 0.01f);
        CHECK(std::fabs(o.depth - 0.1f) < 1e-4f, "jump: B -> A (%.3f)", o.depth);
    }
    // RND: inside A..B, jumps once a period
    {
        Brain b; b.reset(); in.trigMode = kNonStop; in.lfoShape = kRandomL; b.select(1);
        b.setLevel(true, in);
        float lo = 1, hi = 0; int changes = 0; float last = -1;
        for (int i = 0; i < 20000; ++i)
        {
            const BrainOut o = b.tick(in, dt, false);
            lo = std::min(lo, o.depth); hi = std::max(hi, o.depth);
            if (o.depth != last) { ++changes; last = o.depth; }
        }
        CHECK(lo >= 0.1f - 1e-5f && hi <= 0.9f + 1e-5f && hi - lo > 0.3f, "RND: within A..B and moving (%.3f .. %.3f)", lo, hi);
        CHECK(changes >= 18 && changes <= 23, "RND: one jump a period (%d in 20 s)", changes);
        in.lfoShape = kTriL;
    }
    // SEQ: steps in turn, one a period
    {
        Brain b; b.reset(); in.lfoShape = kSeq; in.steps = 3;
        for (int s = 0; s < 8; ++s) { in.step[s][0] = (float)s; in.step[s][2] = 0.1f * (float)s; }
        b.setLevel(true, in);
        BrainOut o = runFor(b, 0.5f);
        CHECK(o.shape == 0, "seq: step 1 first (%d)", o.shape);
        o = runFor(b, 1.0f);
        CHECK(o.shape == 1 && std::fabs(o.depth - 0.1f) < 1e-4f, "seq: step 2 (%d)", o.shape);
        o = runFor(b, 1.0f); CHECK(o.shape == 2, "seq: step 3 (%d)", o.shape);
        o = runFor(b, 1.0f); CHECK(o.shape == 0, "seq: wraps after 3 steps (%d)", o.shape);
        in.lfoShape = kTriL; in.steps = 4;
    }
    // synced start waits for the beat
    {
        Brain b; b.reset(); in.trigMode = kNonStop; in.lfoSync = true; b.select(1);
        b.setLevel(true, in);
        BrainOut o = b.tick(in, 0.2f, false);
        CHECK(std::fabs(o.depth - 0.1f) < 1e-4f, "synced: no motion before the beat (%.3f)", o.depth);
        b.tick(in, 0.001f, true);
        o = b.tick(in, 0.2f, false);
        CHECK(o.depth > 0.2f, "synced: moves after the beat (%.3f)", o.depth);
        in.lfoSync = false;
    }
}

// ------------------------------------------------------------------------------------------------------------------
static void pluginTests()
{
    using namespace tdp;
    const int n4 = (int)(4 * FS);
    // the defaults the user meets first (a name clash once made Steps write Trig Mode)
    {
        Plug p; p.settle();
        CHECK(p.plain(kTrigMode) == (float)tdz::kNonStop, "default trig mode Non Stop (%.0f)", p.plain(kTrigMode));
        CHECK(p.plain(kSteps) == 4.0f, "default steps 4 (%.0f)", p.plain(kSteps));
        CHECK(p.plain(kTremShape) == (float)tdz::kSine && p.plain(kEngage) == 1.0f, "default sine, engaged");
        const auto& progs = tdz::programs();
        for (size_t i = 0; i < progs.size(); ++i)
            for (const tdz::KV& kv : progs[i].kv)
                if (kv.p == kTrigMode) CHECK(kv.v >= 0.0f && kv.v <= 4.0f, "%s: trig mode in range (%.0f)", progs[i].name, kv.v);
    }
    // trem rate and depth, free
    {
        Plug p; p.settle();
        p.setPlain(kTremShape, tdz::kSine); p.setPlain(kTremRate, tdz::hzK(4.0f)); p.setPlain(kTremDepth, 0.8f);
        p.setPlain(kVolume, 0.5f); p.setPlain(kSmooth, 0.0f);
        p.run(n4, dc);
        const std::vector<float> g = gainOf(p.L);
        const double hz = FS / periodOf(g, (int)FS, n4);
        CHECK(std::fabs(hz - 4.0) < 0.05, "trem rate 4 Hz measured %.3f", hz);
        float lo, hi; range(g, (int)FS, n4, lo, hi);
        CHECK(std::fabs(hi - 1.0f) < 0.02f && std::fabs(lo - 0.2f) < 0.02f, "depth 80 %%: gain %.3f .. %.3f", lo, hi);
        // 25 Hz top, 0.2 Hz bottom
        p.setPlain(kTremRate, 1.0f); p.run(n4, dc);
        const double hzTop = FS / periodOf(gainOf(p.L), (int)FS, n4);
        CHECK(std::fabs(hzTop - 25.0) < 0.3, "trem rate top 25 Hz (%.2f)", hzTop);
        // depth 0 = no tremolo
        p.setPlain(kTremDepth, 0.0f); p.run((int)FS, dc);
        range(gainOf(p.L), (int)(0.5 * FS), (int)FS, lo, hi);
        CHECK(hi - lo < 1e-4f, "depth 0: flat gain (%.5f)", hi - lo);
    }
    // stereo phase: 180 = ping pong, 90 = a quarter behind
    {
        Plug p; p.settle();
        p.setPlain(kTremShape, tdz::kSine); p.setPlain(kTremRate, tdz::hzK(2.0f)); p.setPlain(kTremDepth, 1.0f);
        p.setPlain(kVolume, 0.5f); p.setPlain(kPhase, 180.0f);
        p.run(n4, dc);
        double corr = 0, sl = 0, sr = 0;
        for (int i = (int)FS; i < n4; ++i) { const double a = p.L[(size_t)i] - 0.25, b = p.R[(size_t)i] - 0.25; corr += a * b; sl += a * a; sr += b * b; }
        corr /= std::sqrt(sl * sr);
        CHECK(corr < -0.95, "phase 180: L and R opposite (corr %.3f)", corr);
        p.setPlain(kPhase, 90.0f); p.run(n4, dc);
        // R lags L by a quarter period (0.125 s at 2 Hz): R(t) ~ L(t - 0.125)
        const int lag = (int)(0.125 * FS);
        double err = 0;
        for (int i = (int)(2 * FS); i < n4; ++i) err = std::max(err, (double)std::fabs(p.R[(size_t)i] - p.L[(size_t)(i - lag)]));
        CHECK(err < 0.01, "phase 90: right a quarter behind (max err %.4f)", err);
    }
    // bypass: exact
    {
        Plug p; p.settle();
        p.setPlain(kEngage, 0.0f); p.run((int)FS, music);   // the crossfade
        p.run((int)FS, music);
        double err = 0;
        for (int i = 0; i < (int)FS; ++i) err = std::max(err, (double)std::fabs(p.L[(size_t)i] - music(i)));
        CHECK(err == 0.0, "bypass is exact (max err %g)", err);
    }
    // bypass stays exact whatever EXP OUT drives (the filter / pan / drive live on the wet path) and with Bend on
    for (int dst = 0; dst < tdz::kNumDests; ++dst)
    {
        Plug p; p.settle();
        p.setPlain(kExpDest, (float)dst); p.setPlain(kBend, 1.0f); p.setPlain(kBBleed, 0.7f);
        p.setPlain(kEngage, 0.0f); p.run((int)FS, music);
        p.run((int)FS, music);
        double err = 0;
        for (int i = 0; i < (int)FS; ++i) err = std::max(err, (double)std::fabs(p.L[(size_t)i] - music(i)));
        CHECK(err == 0.0, "bypass exact with exp dest %d (max err %g)", dst, err);
    }
    // a hot input never takes any program past 0 dBFS (the wet path's safety)
    {
        const int nprog = (int)tdz::programs().size();
        float worst = 0.0f;
        for (int pi = 0; pi < nprog; ++pi)
        {
            Plug p; p.settle(); p.program(pi);
            p.run((int)(3 * FS), [](int i) { return std::clamp(music(i) * 5.0f, -0.98f, 0.98f); });
            for (size_t i = 0; i < p.L.size(); ++i) worst = std::max(worst, std::max(std::fabs(p.L[i]), std::fabs(p.R[i])));
        }
        CHECK(worst <= 1.0f, "hot input: every program peaks at or under 1.0 (%.3f)", worst);
    }
    // Bend Off: bit-identical, whatever the bend knobs say (every program)
    {
        const int nprog = (int)tdz::programs().size();
        for (int pr = 0; pr < nprog; ++pr)
        {
            if (tdz::programs()[(size_t)pr].name[0] == 'B') continue;   // the Bent programs turn Bend on
            Plug a, b;
            a.program(pr); b.program(pr);
            b.setPlain(kBXtal, 0.9f); b.setPlain(kBBleed, 0.7f); b.setPlain(kBBitRot, 0.6f); b.setPlain(kBStarve, 0.8f);
            b.setPlain(kBXfm, 0.5f); b.setPlain(kBGlitch, 1.0f); b.setPlain(kBCore, 2);
            a.run((int)(3 * FS), music); b.run((int)(3 * FS), music);
            bool same = true;
            for (size_t i = 0; i < a.L.size(); ++i) if (a.L[i] != b.L[i] || a.R[i] != b.R[i]) { same = false; break; }
            CHECK(same, "Bend Off bit-identical, program %d", pr);
        }
    }
    // keys: SAVE A / B save what you hear; SWAP; CLEAR; a program pick never presses a key
    {
        Plug p; p.settle();
        p.setPlain(kTremRate, 0.3f); p.setPlain(kTremDepth, 0.4f); p.run(256, dc);
        p.press(kSaveA); p.run(256, dc);
        CHECK(std::fabs(p.plain(kRateA) - 0.3f) < 1e-4f && std::fabs(p.plain(kDepthA) - 0.4f) < 1e-4f, "save A (%.3f %.3f)", p.plain(kRateA), p.plain(kDepthA));
        p.setPlain(kTremRate, 0.9f); p.setPlain(kTremDepth, 1.0f); p.run(256, dc);
        p.press(kSaveB); p.run(256, dc);
        CHECK(std::fabs(p.plain(kRateB) - 0.9f) < 1e-4f && std::fabs(p.plain(kDepthB) - 1.0f) < 1e-4f, "save B");
        CHECK(p.plain(kDEnabled) >= 0.0f, "lamps");
        p.press(kSwap); p.run(256, dc);
        CHECK(std::fabs(p.plain(kRateA) - 0.9f) < 1e-4f && std::fabs(p.plain(kRateB) - 0.3f) < 1e-4f, "swap");
        // A recalls: what plays is A's rate even though the knob says 0.9
        p.press(kKeyA); p.run(256, dc);
        CHECK(p.plain(kEndpoint) == 1.0f, "A key selects A");
        p.press(kKeyA); p.run(256, dc);
        CHECK(p.plain(kEndpoint) == 0.0f, "A again: back to Live");
        p.press(kKeyClear); p.run(256, dc);
        CHECK(std::fabs(p.plain(kRateA) - p.plain(kRateB)) < 1e-5f, "clear: A = B");
        // a program pick writes the keys: no press
        p.press(kSaveA); p.run(256, dc);
        p.program(2); p.run(4096, dc);
        CHECK(std::fabs(p.plain(kRateA) - tdz::hzK(1.8f)) < 1e-4f, "program pick does not press Save A (%.3f)", p.plain(kRateA));
        p.program(0); p.run(4096, dc);
        CHECK(std::fabs(p.plain(kRateA) - tdz::defaults().v[kRateA]) < 1e-4f, "program 0 restores A");
    }
    // a running NON STOP morph is heard: the rate changes over time
    {
        Plug p; p.program(2); p.settle();
        p.run((int)(14 * FS), dc);
        const std::vector<float> g = gainOf(p.L);
        const double hzEarly = FS / periodOf(g, 0, (int)(1.5 * FS));
        double hzMax = 0;
        for (int w = 0; w < 13; ++w) hzMax = std::max(hzMax, FS / std::max(1.0, periodOf(g, w * (int)FS, (w + 1) * (int)FS)));
        CHECK(hzMax > hzEarly * 2.5, "Slow Bloom: the rate flows (early %.2f Hz, fastest %.2f Hz)", hzEarly, hzMax);
    }
    // preset slots: store, change, recall; and they survive a state save / load
    {
        Plug p; p.settle();
        p.setPlain(kTremDepth, 0.77f); p.setPlain(kPhase, 120.0f); p.run(256, dc);
        p.press(kKeyStore); p.run(256, dc);
        CHECK(p.plain(kPreset) == 1.0f, "store from Live goes to slot 1");
        p.setPlain(kTremDepth, 0.2f); p.setPlain(kPhase, 0.0f); p.setPlain(kPreset, 0.0f); p.run(256, dc);
        p.setPlain(kPreset, 1.0f); p.run(256, dc);
        CHECK(std::fabs(p.plain(kTremDepth) - 0.77f) < 1e-4f && std::fabs(p.plain(kPhase) - 120.0f) < 0.5f, "slot 1 recalled (%.3f %.1f)", p.plain(kTremDepth), p.plain(kPhase));
        void* chunk = nullptr;
        const VstIntPtr sz = p.d(effGetChunk, 0, 0, &chunk);
        std::vector<uint8_t> st((uint8_t*)chunk, (uint8_t*)chunk + sz);
        Plug q;
        q.d(effSetChunk, 0, (VstIntPtr)st.size(), st.data());
        q.settle();
        q.setPlain(kTremDepth, 0.1f); q.setPlain(kPreset, 0.0f); q.run(256, dc);
        q.setPlain(kPreset, 1.0f); q.run(256, dc);
        CHECK(std::fabs(q.plain(kTremDepth) - 0.77f) < 1e-4f, "slot survives the state chunk (%.3f)", q.plain(kTremDepth));
    }
    // tap tempo: four taps 0.5 s apart -> 120 BPM
    {
        Plug p; p.settle();
        p.setPlain(kTapBpm, 90.0f);
        for (int k = 0; k < 4; ++k) { p.press(kTapKey); p.run((int)(0.5 * FS), dc); }
        CHECK(std::fabs(p.plain(kTapBpm) - 120.0f) < 1.0f, "tap tempo 120 BPM (%.1f)", p.plain(kTapBpm));
    }
    // MPC clock: synced 1:2 at 100 BPM = 3.333 Hz, locked to the song: trough on the beat
    {
        Plug p; p.settle();
        g_t.tempo = 100.0; g_t.flags = kVstTempoValid | kVstPpqPosValid | kVstTransportPlaying; g_t.ppqPos = 0.37;
        p.setPlain(kTremSync, 1.0f); p.setPlain(kTremRate, tdz::ratioK(3)); p.setPlain(kTremShape, tdz::kSine);
        p.setPlain(kTremDepth, 1.0f); p.setPlain(kVolume, 0.5f); p.setPlain(kSmooth, 0.0f);
        p.run(n4, dc);
        const double hz = FS / periodOf(gainOf(p.L), (int)FS, n4);
        CHECK(std::fabs(hz - 100.0 / 60.0 * 2.0) < 0.03, "synced 1:2 at 100 BPM (%.3f Hz)", hz);
        // where is the gain lowest? at the beat (ppq integer) or half way (1:2)
        double worst = 0;
        const double ppq0 = g_t.ppqPos - n4 / FS * 100.0 / 60.0;
        for (int i = (int)(2 * FS); i < n4; ++i)
        {
            const double ppq = ppq0 + i / FS * 100.0 / 60.0;
            const double ph = ppq * 2.0 - std::floor(ppq * 2.0);
            if (ph < 0.002 || ph > 0.998) worst = std::max(worst, (double)p.L[(size_t)i] / 0.5);
        }
        CHECK(worst < 0.02, "locked to the beat: silent on each half beat (gain %.4f)", worst);
        g_t.flags = kVstTempoValid; g_t.tempo = 120.0;
    }
    // every program: finite, not silent, level within -5 .. +4 dB of the input, peak under 0.95
    {
        const int nprog = (int)tdz::programs().size();
        Plug ref; ref.settle(256);
        const double inRms = [] { double s = 0; const int n = (int)(8 * FS); for (int i = 0; i < n; ++i) s += (double)music(i) * music(i); return std::sqrt(s / n); }();
        for (int pr = 0; pr < nprog; ++pr)
        {
            Plug p; p.program(pr);
            p.run((int)(8 * FS), music);
            bool fin = true; float pk = 0;
            for (size_t i = 0; i < p.L.size(); ++i) { if (!std::isfinite(p.L[i]) || !std::isfinite(p.R[i])) fin = false; pk = std::max(pk, std::max(std::fabs(p.L[i]), std::fabs(p.R[i]))); }
            const double r = 0.5 * (rms(p.L, (int)FS, (int)(8 * FS)) + rms(p.R, (int)FS, (int)(8 * FS)));
            const double rel = db(r) - db(inRms);
            std::printf("  program %2d %-22s %+5.1f dB  peak %.2f\n", pr, tdz::programs()[(size_t)pr].name, rel, (double)pk);
            CHECK(fin, "program %d finite", pr);
            CHECK(rel > -5.0 && rel < 4.0, "program %d level %+.1f dB", pr, rel);
            CHECK(pk < 0.95f, "program %d peak %.2f", pr, (double)pk);
        }
    }
    // CPU
    {
        Plug p; p.program(10);
        const auto t0 = std::chrono::steady_clock::now();
        p.run((int)(20 * FS), music);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  CPU: %.0fx real time on this PC (Wah Tide, 20 s)\n", 20.0 / s);
    }
}

int main()
{
    brainTests();
    pluginTests();
    std::printf(fails ? "dsp_test: %d FAILED\n" : "dsp_test: all passed\n", fails);
    return fails ? 1 : 0;
}
