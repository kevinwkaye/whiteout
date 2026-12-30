#pragma once

// Whiteout's engine: the wall (two distortions side by side) and the wash (three reverbs),
// brought in together by one control, Climb. The knobs set how the wall sounds at full height
// and Climb decides how much of it has arrived.
//
// Plain C++17 with no JUCE, so it builds for Windows x64 and Linux ARM64 and runs in the
// offline render test. Everything here runs on the audio thread, with no allocation after prepare.

#include "Wall.h"
#include "Wash.h"
#include <atomic>

namespace wo
{
enum Input { InGuitar = 0, InBass = 1, InSynth = 2, InDrums = 3 };
constexpr float kSplitOff = 30.0f;   // Low Split at the bottom of its travel is off

struct EngineParams
{
    int input = InGuitar;
    float climb = 0;
    bool wallIn = false;                  // footswitch B: rises to the top and falls back
    float rise = 0.35f, fall = 0.6f;      // seconds
    WallSettings wall;
    float mix = 0.5f, levelDb = 0, width = 0.6f, split = kSplitOff;
    WashSettings wash;
    bool washOn = true;
    float blend = 0.5f;
    int order = 0;                        // 0 wall into wash, 1 wash into wall
    float keepClean = 0.08f, liftDb = 10.0f, gate = 0.5f, outputDb = 0;
    bool silence = false, bypass = false;
    int expSmooth = 1;                    // 0 off, 1 low, 2 high (shared pedal setting)
};

// What the panel and Pebble show
struct EngineUi
{
    std::atomic<float> climb { 0 }, output { 0 }, wash { 0 }, refDb { -22.0f };
    std::array<std::atomic<float>, 256> scope {};
    std::atomic<bool> silent { false };
};

class Engine
{
public:
    static constexpr int kStep = 32;
    static constexpr int kMaxEvents = 64;
    static constexpr float kCeiling = 0.72f;
    static constexpr float kWallRms = 0.95f;

    EngineUi ui;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        wash.prepare (sr);
        align = (int) std::lround (4.0 + 2.0 * sr / 48000.0);   // measured: within 10 degrees at 4 kHz
        side.prepare ((int) (0.02 * sr));
        for (auto* l : { &late, &lateLow, &lateIn }) for (auto& x : *l) x.prepare (32);
        reset();
    }

    void reset()
    {
        for (auto& w : wall) w.reset();
        for (auto& x : xo) x.reset();
        wash.reset(); side.clear();
        for (auto* l : { &late, &lateLow, &lateIn }) for (auto& x : *l) x.clear();
        climbG.snap (0); climbS = 0; lastClimb = -1; wallPos = 0;
        env = 0; ref = 0.08f; holdDown = 1; heard = false; quietFor = 0; gateGain = 0; gateOpen = false;
        onG.snap (1); washG.snap (1); killG.snap (1); orderG.snap (0); started = false; splitG = -1; splitPos = 0;
        wasG = wasF = wasStereo = false; cleared = false;
        g = {}; first = true;
        nEvents = 0; now = 0; lastEvent = -1000000; count = 0; peakOut = peakWash = 0; scopeAt = 0; scopeSkip = 0;
        s = {};
    }

    // expression pedal from the MIDI thread's queue, or Ableton at a sample offset in this block
    void climbCc (float v01, int offset) { if (nEvents < kMaxEvents) events[(size_t) nEvents++] = { v01, offset }; }

    // in-place is fine: outL may be inL
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const EngineParams& p)
    {
        if (p.climb != lastClimb)
        {
            // the panel, automation or a host moved Climb. The expression pedal moves it here first
            // and the parameter follows, so for a moment after a pedal message that echo is ignored
            if (lastClimb < 0) { climbG.snap (snapEnds (p.climb)); climbS = climbG.value; }
            else if (now - lastEvent > (long long) (0.15 * sr)) climbG.to (snapEnds (p.climb), (int) (0.012 * sr));
            lastClimb = p.climb;
        }
        bool stereo = false;
        if (inL != inR) for (int i = 0; i < n && ! stereo; ++i) stereo = std::abs (inL[i] - inR[i]) > 1.0e-6f;
        int done = 0, e = 0;
        while (done < n)
        {
            while (e < nEvents && events[(size_t) e].offset <= done) applyEvent (events[(size_t) e++]);
            const int next = e < nEvents ? std::min (n, std::max (done + 1, events[(size_t) e].offset)) : n;
            run (inL + done, inR + done, outL + done, outR + done, next - done, p, stereo);
            now += next - done;
            done = next;
        }
        while (e < nEvents) applyEvent (events[(size_t) e++]);
        nEvents = 0;
        ui.climb.store (climbNow); ui.output.store (peakOut); ui.wash.store (peakWash); ui.refDb.store (gainToDb (ref));
        ui.silent.store (killG.g.target < 0.5f);
        peakOut *= 0.6f; peakWash *= 0.6f;
    }

    float climbHeight() const { return climbNow; }

private:
    struct Event { float v; int offset; };
    // gains worked out each control step and glided per sample
    struct Gains { float clean = 1, grit = 0, fuzz = 0, dry = 1, wet = 0, wd = 0, out = 1, cap = 0; };

    static float snapEnds (float v) { return v < 0.02f ? 0.0f : (v > 0.98f ? 1.0f : (v - 0.02f) / 0.96f); }

    void applyEvent (const Event& ev)
    {
        // glide between MIDI values over the gap they arrived in, so a sweep has no steps and no lag
        const long long gap = now - lastEvent;
        lastEvent = now;
        climbG.to (snapEnds (ev.v), (int) std::max<long long> ((long long) (0.002 * sr), std::min<long long> (gap, (long long) (0.03 * sr))));
    }

    // Your playing level: quick to find at first, then slow. The wall sits a set amount above it,
    // so it lands the same way whether your guitar comes in hot or quiet.
    void learn (float dt)
    {
        const float level = std::sqrt (env);
        if (level > ref * 0.07f && level > 0.0004f)
        {
            quietFor = 0;
            if (! heard) { ref += (level - ref) * perStep (dt, 0.03); if (level > ref * 0.7f) heardFor += dt; if (heardFor > 0.15f) heard = true; }
            else if (level > ref) ref += (level - ref) * perStep (dt, 0.35);
            else if (level > ref * 0.3f) ref += (level - ref) * perStep (dt, 4.0);
        }
        else if (level > 0.0004f)
        {
            quietFor += dt;
            if (quietFor > 5.0f) ref += (level - ref) * perStep (dt, 2.0);   // you've turned down
        }
        ref = std::max (0.004f, std::min (0.5f, ref));
    }

    void control (const EngineParams& p, bool stereo)
    {
        const float dt = (float) kStep / (float) sr;
        learn (dt);

        // Climb: your foot, or footswitch B's rise and fall, whichever is higher
        static const float smooth[3] = { 0.0015f, 0.008f, 0.04f };
        climbS += (climbG.value - climbS) * perStep (dt, smooth[std::max (0, std::min (2, p.expSmooth))]);
        if (p.wallIn) wallPos = std::min (1.0f, wallPos + dt / std::max (0.005f, p.rise));
        else wallPos = std::max (0.0f, wallPos - dt / std::max (0.005f, p.fall));
        const float u = climbNow = std::max (climbS, wallPos * wallPos * (3.0f - 2.0f * wallPos));

        // the noise gate opens against your playing level, so soft notes and long tails get through
        if (p.gate > 0.01f)
        {
            const float level = std::sqrt (env), open = std::max (0.00012f, ref * dbToGain (-(66.0f - 34.0f * p.gate)));
            if (level > open) gateOpen = true; else if (level < open * 0.6f) gateOpen = false;
        }
        else gateOpen = true;
        gateGain += ((gateOpen ? 1.0f : 0.0f) - gateGain) * perStep (dt, gateOpen ? 0.002 : 0.09);

        const float mg = std::cos (p.mix * kPi * 0.5f), mf = std::sin (p.mix * kPi * 0.5f);
        const float gt = ramp (0.05f, 0.42f, u) * mg, ft = ramp (0.38f, 0.78f, u) * mf, big = ramp (0.7f, 1.0f, u);
        const float dirtOn = clamp01 (1.5f * (gt + ft) - 0.3f);   // your clean sound stays until the dirt can carry it

        s = p.wall;
        static const float hp[4] = { 85.0f, 45.0f, 60.0f, 50.0f }, washHp[4] = { 90.0f, 170.0f, 100.0f, 140.0f };
        const int in = std::max (0, std::min (3, p.input));
        s.inputHp = hp[in];
        s.preGain = std::max (0.35f, std::min (4.0f, std::sqrt (0.09f / ref)));
        coeffs.set (sr, s);
        const bool wantG = gt > 0.0005f || g.grit > 1.0e-6f, wantF = ft > 0.0005f || g.fuzz > 1.0e-6f;
        if (wantG && ! wasG && ! wasF) for (auto& w : wall) w.reset();   // both sides were asleep: start clean, under the fade
        if (stereo && ! wasStereo) wall[1] = wall[0];
        wasG = wantG; wasF = wantF; wasStereo = stereo;
        for (auto& w : wall) w.take (coeffs);

        auto w = p.wash;
        w.inputHp = washHp[in];
        wash.control (w, kStep);

        if (! started) { started = true; onG.snap (p.bypass ? 0.0f : 1.0f); washG.snap (p.washOn ? 1.0f : 0.0f); orderG.snap ((float) p.order); }
        if (onG.g.target != (p.bypass ? 0.0f : 1.0f)) onG.to (p.bypass ? 0.0f : 1.0f, (int) (0.015 * sr));
        if (washG.g.target != (p.washOn ? 1.0f : 0.0f)) washG.to (p.washOn ? 1.0f : 0.0f, (int) (0.03 * sr));
        if (orderG.g.target != (float) p.order) orderG.to ((float) p.order, (int) (0.04 * sr));
        const bool kill = p.silence && ! p.bypass;
        if (killG.g.target != (kill ? 0.0f : 1.0f)) { killG.to (kill ? 0.0f : 1.0f, (int) ((kill ? 0.005 : 0.012) * sr)); cleared = false; }
        if (kill && killG.g.value <= 0.0f && ! cleared) { wash.clear(); cleared = true; }

        const bool splitOn = p.split > kSplitOff + 1.0f;
        if (splitOn) { splitG = splitG < 0 ? p.split : splitG + (p.split - splitG) * perStep (dt, 0.03); for (auto& x : xo) x.set (sr, splitG); }
        splitTarget = splitOn ? 1.0f : 0.0f;

        // a held chord through both distortions at the defaults, against your playing level (measured)
        const float over = ref / kWallRms * gateGain * (p.levelDb < -17.9f ? 0.0f : dbToGain (p.levelDb + p.liftDb * (0.25f + 0.75f * big) * ramp (0.05f, 0.5f, u)));
        const float bl = p.blend;
        Gains t;
        t.clean = 1.0f - (1.0f - p.keepClean) * dirtOn;
        t.grit = gt * over; t.fuzz = ft * over;
        t.wd = p.width * (0.35f + 0.65f * big);
        t.dry = 1.0f - ramp (0.5f, 1.0f, bl);
        t.wet = std::sin (bl * kPi * 0.5f) * (0.62f + 0.38f * u);
        t.out = dbToGain (p.outputDb);
        t.cap = dirtOn;   // the output ceiling only watches the wall: your clean sound is never touched
        if (first) { g = t; first = false; }
        const float k = 1.0f / (float) kStep;
        step = { (t.clean - g.clean) * k, (t.grit - g.grit) * k, (t.fuzz - g.fuzz) * k, (t.dry - g.dry) * k, (t.wet - g.wet) * k, (t.wd - g.wd) * k, (t.out - g.out) * k, (t.cap - g.cap) * k };
        activeG = wantG; activeF = wantF;
        sideAt = (int) (0.0117 * sr);
        envK = perStep (1.0 / sr, 0.03);
        limitIn = perStep (1.0 / sr, 0.0004); limitOut = perStep (1.0 / sr, 0.18);
        splitK = 1.0f / (0.02f * (float) sr);
    }

    void run (const float* inL, const float* inR, float* outL, float* outR, int n, const EngineParams& p, bool stereo)
    {
        for (int i = 0; i < n; ++i)
        {
            if (count == 0) control (p, stereo);
            if (++count >= kStep) count = 0;
            climbG.next();
            g.clean += step.clean; g.grit += step.grit; g.fuzz += step.fuzz; g.dry += step.dry; g.wet += step.wet; g.wd += step.wd; g.out += step.out; g.cap += step.cap;

            const float xl = inL[i], xr = inR[i];
            float ll, lr, hl, hr;
            xo[0].split (xl, ll, hl); xo[1].split (xr, lr, hr);
            splitPos += std::max (-splitK, std::min (splitK, splitTarget - splitPos));
            const float splitMix = Fade::shape (splitPos);
            // off, the whole sound goes through; on, the lows stay clean underneath
            const float loL = ll * splitMix, loR = lr * splitMix;
            hl = xl + (hl - xl) * splitMix; hr = xr + (hr - xr) * splitMix;
            const float m = 0.5f * (hl + hr);
            env += (m * m - env) * envK;

            const float on = onG.next(), wsh = washG.next(), ord = orderG.next(), kill = killG.next();
            // changing the order dips for a moment, into and out of the reverb, rather than jumping
            const float turn = 2.0f * ord - 1.0f, dip = turn * turn;
            const float feed = on * kill * wsh * dip;
            const float wet = g.wet * wsh, dry = 1.0f - (1.0f - g.dry) * wsh;

            // wash into wall: the reverb runs first and the wall distorts it
            float wl = 0, wr = 0, dl = hl, dr = hr;
            if (ord > 0.5f)
            {
                wash.process (hl * feed, hr * feed, wl, wr);
                dl = hl * dry + wl * wet * 0.9f; dr = hr * dry + wr * wet * 0.9f;
            }

            // the distortion comes out a hair late, so the clean sound waits for it (about a tenth of a
            // millisecond). Out of step, the two cancel in the treble while one fades into the other
            for (size_t c = 0; c < 2; ++c) { late[c].write (c ? dr : dl); lateLow[c].write (c ? loR : loL); lateIn[c].write (c ? xr : xl); }
            const float cl = late[0].at (align), cr = late[1].at (align);

            float al = 0, ar = 0;
            if (activeG || activeF)
            {
                float gl, fl, gr, fr;
                wall[0].process (dl, coeffs, activeG, activeF, gl, fl);
                if (stereo || ord > 0.5f) { if (! wasWide) { wall[1] = wall[0]; wasWide = true; } wall[1].process (dr, coeffs, activeG, activeF, gr, fr); }
                else { gr = gl; fr = fl; wasWide = false; }
                gl *= g.grit; gr *= g.grit; fl *= g.fuzz; fr *= g.fuzz;
                const float w = 0.6f * g.wd;
                side.write (0.5f * (gl + gr + fl + fr));
                const float sd = side.at (sideAt) * w;   // equal and opposite each side, so it vanishes in mono
                al = gl * (1.0f + w) + fl * (1.0f - w) + sd;
                ar = gr * (1.0f - w) + fr * (1.0f + w) - sd;
            }

            float yl, yr;
            if (ord > 0.5f)
            {
                yl = (cl * g.clean + al) * on; yr = (cr * g.clean + ar) * on;
                yl += wl * wet * (1.0f - on); yr += wr * wet * (1.0f - on);   // bypassed, the tail rings on
            }
            else
            {
                const float ml = cl * g.clean + al, mr = cr * g.clean + ar;
                wash.process (ml * feed, mr * feed, wl, wr);
                yl = ml * dry * on + wl * wet; yr = mr * dry * on + wr * wet;
            }
            const float lvl = (on * g.out + (1.0f - on)) * kill;
            yl = (yl * dip + lateLow[0].at (align) * on) * lvl + lateIn[0].at (align) * (1.0f - on);
            yr = (yr * dip + lateLow[1].at (align) * on) * lvl + lateIn[1].at (align) * (1.0f - on);
            // the wall is held under the ceiling by turning it down smoothly. Clipping it here would
            // crush the reverb along with everything else
            const float top = std::max (std::abs (yl), std::abs (yr)), want = top > kCeiling ? kCeiling / top : 1.0f;
            holdDown += (want - holdDown) * (want < holdDown ? limitIn : limitOut);
            const float cap = g.cap * on, lim = 1.0f + (holdDown - 1.0f) * cap;
            yl *= lim; yr *= lim;
            outL[i] = yl + (softCeiling (yl) - yl) * cap; outR[i] = yr + (softCeiling (yr) - yr) * cap;

            peakOut = std::max (peakOut, std::abs (outL[i]));
            peakWash = std::max (peakWash, std::abs (wl) * wet);
            if (++scopeSkip >= 4) { scopeSkip = 0; ui.scope[(size_t) scopeAt].store (0.5f * (outL[i] + outR[i]), std::memory_order_relaxed); scopeAt = (scopeAt + 1) & 255; }
        }
    }

    double sr = 48000;
    std::array<WallChannel, 2> wall;
    WallCoeffs coeffs;
    WallSettings s;
    Wash wash;
    std::array<Crossover, 2> xo;
    Line side;
    std::array<Line, 2> late, lateLow, lateIn;
    int align = 6;
    Glide climbG;
    Fade onG, washG, killG, orderG;
    bool started = false;
    float holdDown = 1, limitIn = 0.05f, limitOut = 0.0001f;
    Gains g, step;
    std::array<Event, kMaxEvents> events {};
    int nEvents = 0, count = 0, sideAt = 500, scopeAt = 0, scopeSkip = 0;
    long long now = 0, lastEvent = -1000000;
    float climbS = 0, climbNow = 0, lastClimb = -1, wallPos = 0;
    float env = 0, envK = 0.001f, ref = 0.08f, quietFor = 0, heardFor = 0, gateGain = 0;
    float splitG = -1, splitPos = 0, splitTarget = 0, splitK = 0.001f, peakOut = 0, peakWash = 0;
    bool heard = false, gateOpen = false, wasG = false, wasF = false, wasStereo = false, wasWide = false, activeG = false, activeF = false, cleared = false, first = true;
};
} // namespace wo
