#pragma once

// The wash: three reverbs after the Keeley Loomer, sharing one sixteen-line reverb.
//   Focus    two echoes in parallel (250 and 380 ms) into a dense reverb, then a four-voice
//            chorus. Decay sets the reverb and the echo repeats, Depth the chorus
//   Reverse  backwards echoes that swell up. Decay picks 150 to 500 ms in eight steps, Depth
//            dips the pitch as you dig in, like a whammy bar
//   Hall     a very long reverb. Depth feeds an octave back into the tail so it keeps rising

#include "Dsp.h"

namespace wo
{
enum WashMode { WashFocus = 0, WashReverse = 1, WashHall = 2 };

struct WashSettings
{
    int mode = WashFocus;
    float decay = 0.55f, warmth = 0.45f, depth = 0.35f;
    bool freeze = false;
    bool twoOctaves = false;   // Hall's octave: one up, or two
    float inputHp = 90.0f;
};

inline int reverseMs (float decay) { return 150 + 50 * (int) std::lround (clamp01 (decay) * 7.0f); }
inline float washSeconds (int mode, float decay) { return mode == WashFocus ? 1.0f + 4.0f * decay : (mode == WashReverse ? 1.3f : 1.5f * std::pow (8.0f, decay)); }

class Wash
{
public:
    static constexpr int N = 16;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        static const int base[N] = { 1103, 1319, 1523, 1747, 1949, 2161, 2389, 2609, 2843, 3067, 3301, 3541, 3793, 4027, 4283, 4561 };
        for (int i = 0; i < N; ++i)
        {
            len[(size_t) i] = (float) (base[i] * sr / 48000.0);
            tank[(size_t) i].prepare ((int) len[(size_t) i] + 64);
        }
        static const int ap[4] = { 142, 379, 107, 277 };
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < 4; ++i)
            {
                apLen[(size_t) i][(size_t) c] = (int) ((ap[i] + c * 23) * sr / 48000.0);
                diff[(size_t) i][(size_t) c].prepare (apLen[(size_t) i][(size_t) c] + 4);
            }
            echo[(size_t) c].prepare ((int) (1.1 * sr));
            chorus[(size_t) c].prepare ((int) (0.04 * sr));
        }
        shift.prepare ((int) (0.12 * sr));
        reset();
    }

    void reset()
    {
        clear();
        damp.fill (0); modNow.fill (6.0f); modStep.fill (0);
        for (int i = 0; i < N; ++i) lfo[(size_t) i] = (float) i * 0.618f - std::floor ((float) i * 0.618f);
        chPhase = { 0.0f, 0.25f, 0.5f, 0.75f };
        hpZ = {}; shLp = shHp = 0; env = 0; shPos = 0;
        modeNow = -1; modePos = 1.0f; feedNow = 0.5f; chAmt = 0;
        for (int h = 0; h < 2; ++h) { grain[(size_t) h].q = 1 << 30; }
        half = true;
    }

    // empties every tail at once (the dead stop)
    void clear()
    {
        for (auto& t : tank) t.clear();
        for (auto& s : diff) for (auto& l : s) l.clear();
        for (auto& l : echo) l.clear();
        for (auto& l : chorus) l.clear();
        shift.clear();
        damp.fill (0); hpZ = {}; shLp = shHp = 0;
    }

    // once every step samples
    void control (const WashSettings& s, int step)
    {
        const float dt = (float) step / (float) sr;
        set = s;
        if (modeNow < 0) modeNow = s.mode;
        // changing reverb: the way in closes, swaps and opens, while the tail rings on
        if (s.mode != modeNow && modePos <= 0) { modeNow = s.mode; for (auto& l : echo) l.clear(); }
        modeStep = s.mode != modeNow ? -1.0f / (0.02f * (float) sr) : 1.0f / (0.03f * (float) sr);
        const float per = 1.0f / (float) step;

        const float secs = washSeconds (modeNow, s.decay);
        const float cut = 2800.0f * std::pow (5.5f, s.warmth);
        const float dk = s.freeze ? 1.0f : onePole (sr, cut);
        dampStep = (dk - dampK) * perStep (dt, 0.03) * per;
        for (int i = 0; i < N; ++i)
        {
            const float g = s.freeze ? 0.99985f : std::pow (10.0f, -3.0f * len[(size_t) i] / (float) sr / secs);
            loopStep[(size_t) i] = (g - loop[(size_t) i]) * perStep (dt, 0.02) * per;
            lfo[(size_t) i] += dt * (0.13f + 0.047f * (float) i);
            lfo[(size_t) i] -= std::floor (lfo[(size_t) i]);
            const float want = 10.0f + (s.freeze ? 1.5f : 8.0f) * std::sin (2.0f * kPi * lfo[(size_t) i]);
            modStep[(size_t) i] = (want - modNow[(size_t) i]) / (float) step;
        }
        inK = onePole (sr, s.inputHp);
        putStep = ((s.freeze ? 0.0f : 1.0f) - putNow) * perStep (dt, 0.015) * per;
        feedStep = ((s.freeze ? 0.0f : 0.12f + 0.55f * s.decay) - feedNow) * perStep (dt, 0.03) * per;
        chAmtStep = ((modeNow == WashFocus ? 1.0f : 0.0f) - chAmt) * perStep (dt, 0.04) * per;
        chDepth += (s.depth - chDepth) * perStep (dt, 0.04);
        static const float rate[4] = { 0.31f, 0.43f, 0.57f, 0.71f };
        for (int i = 0; i < 4; ++i)
        {
            chPhase[(size_t) i] += dt * rate[i];
            chPhase[(size_t) i] -= std::floor (chPhase[(size_t) i]);
            const float d = (11.0f + 2.1f * (float) i + 5.5f * chDepth * std::sin (2.0f * kPi * chPhase[(size_t) i])) * 0.001f * (float) sr;
            if (chNow[(size_t) i] <= 0) chNow[(size_t) i] = d;
            chStep[(size_t) i] = (d - chNow[(size_t) i]) / (float) step;
        }
        const float sh = modeNow == WashHall && ! s.freeze ? s.depth : 0.0f;
        shStep = (sh - shAmt) * perStep (dt, 0.05) * per;
    }

    inline void process (float inL, float inR, float& outL, float& outR)
    {
        modePos = std::max (0.0f, std::min (1.0f, modePos + modeStep));
        const float modeGain = Fade::shape (modePos);
        dampK += dampStep; putNow += putStep; feedNow += feedStep; chAmt += chAmtStep; shAmt += shStep;
        // rumble never reaches the reverb
        hpZ[0] += (inL - hpZ[0]) * inK; hpZ[1] += (inR - hpZ[1]) * inK;
        const float xl = (inL - hpZ[0]) * modeGain, xr = (inR - hpZ[1]) * modeGain;
        float l, r, early = 0, earlyR = 0;

        if (modeNow == WashFocus)
        {
            const int a = (int) (0.25 * sr), b = (int) (0.38 * sr);
            const float al = echo[0].at (a), ar = echo[1].at (a), bl = echo[0].at (b), br = echo[1].at (b);
            // the two echoes feed each other across the stereo image
            echo[0].write (xl * putNow + 0.5f * (ar + bl) * feedNow);
            echo[1].write (xr * putNow + 0.5f * (al + br) * feedNow);
            early = 0.55f * al + 0.35f * br; earlyR = 0.35f * bl + 0.55f * br;
            l = 0.5f * xl + 0.7f * al + 0.6f * bl; r = 0.5f * xr + 0.7f * ar + 0.6f * br;
        }
        else if (modeNow == WashReverse)
        {
            const float a = std::abs (xl) + std::abs (xr);
            env += (a - env) * (a > env ? 0.012f : 0.00007f);
            peak = std::max (env, peak * 0.999985f);
            // up to four semitones down at full Depth, two at noon, most at the start of a hard note
            const float bend = std::exp2 (-4.0f * set.depth * clamp01 (env / std::max (peak, 0.004f)) / 12.0f);
            reverse (l, r, bend);
            echo[0].write (xl * putNow + 0.33f * r); echo[1].write (xr * putNow + 0.33f * l);
            l *= 1.5f; r *= 1.5f;
            early = 0.8f * l; earlyR = 0.8f * r;
        }
        else { echo[0].write (xl); echo[1].write (xr); l = xl; r = xr; }
        l *= modeGain; r *= modeGain;

        for (int i = 0; i < 4; ++i)
        {
            l = allpass (diff[(size_t) i][0], apLen[(size_t) i][0], l);
            r = allpass (diff[(size_t) i][1], apLen[(size_t) i][1], r);
        }

        // sixteen lines, each read at a slowly moving point, damped, then mixed with a Hadamard matrix
        std::array<float, N> v;
        for (int i = 0; i < N; ++i)
        {
            modNow[(size_t) i] += modStep[(size_t) i];
            loop[(size_t) i] += loopStep[(size_t) i];
            const float t = tank[(size_t) i].read (len[(size_t) i] + modNow[(size_t) i]);
            damp[(size_t) i] += (t - damp[(size_t) i]) * dampK;
            v[(size_t) i] = damp[(size_t) i] * loop[(size_t) i];
        }
        float wl = 0, wr = 0;
        for (int i = 0; i < N; i += 2) { const float s = (i & 2) ? -1.0f : 1.0f; wl += s * v[(size_t) i]; wr += s * v[(size_t) i + 1]; }

        float up = 0;
        if (shAmt > 0.002f) up = octave (0.3f * (wl + wr)) * shAmt;
        for (int s = 1; s < N; s <<= 1)
            for (int i = 0; i < N; i += s << 1)
                for (int k = i; k < i + s; ++k) { const float a = v[(size_t) k], b = v[(size_t) (k + s)]; v[(size_t) k] = a + b; v[(size_t) (k + s)] = a - b; }
        const float pl = (l + up) * putNow * 0.36f, pr = (r + up) * putNow * 0.36f;
        for (int i = 0; i < N; ++i)
            tank[(size_t) i].write (v[(size_t) i] * 0.25f + ((i & 1) ? pr : pl) * ((i & 4) ? -1.0f : 1.0f));

        outL = 0.62f * wl + early * modeGain; outR = 0.62f * wr + earlyR * modeGain;

        // Focus: four chorus voices over the whole wash
        chorus[0].write (outL); chorus[1].write (outR);
        if (chAmt > 0.001f)
        {
            for (int i = 0; i < 4; ++i) chNow[(size_t) i] += chStep[(size_t) i];
            const float c0 = chorus[0].read (chNow[0]), c1 = chorus[1].read (chNow[1]), c2 = chorus[1].read (chNow[2]), c3 = chorus[0].read (chNow[3]);
            const float wet = chAmt * (0.35f + 0.65f * chDepth), dry = 1.0f - 0.35f * wet;
            const float a = dry * outL + 0.55f * wet * (c0 + c2), b = dry * outR + 0.55f * wet * (c1 + c3);
            outL = a; outR = b;
        }
    }

private:
    struct Grain { int start = 0, q = 0, n = 1; float r = 0; };

    static inline float allpass (Line& d, int n, float x)
    {
        const float y = d.at (n - 1) - 0.62f * x;
        d.write (x + 0.62f * y);
        return y;
    }

    // two grains half a length apart, each playing the last stretch backwards with a rising window
    inline void reverse (float& l, float& r, float speed)
    {
        const int n = (int) (0.001 * reverseMs (set.decay) * sr);
        l = r = 0;
        for (int h = 0; h < 2; ++h)
        {
            auto& g = grain[(size_t) h];
            if (g.q >= g.n)
            {
                g.n = n; g.r = 0;
                g.q = half && h == 1 ? n / 2 : 0;   // the second one starts half way through, once
                g.start = 0;
                if (h == 1) half = false;
            }
            const float d = (float) g.start + g.r + 2.0f;
            const float t = (float) g.q / (float) g.n;
            const float end = (float) (g.n - g.q) / (0.012f * (float) sr);
            const float win = t * std::sqrt (t) * (end < 1.0f ? end * end * (3.0f - 2.0f * end) : 1.0f);
            l += echo[0].read (d) * win; r += echo[1].read (d) * win;
            ++g.q; ++g.start; g.r += speed;
        }
    }

    // two overlapping grains of a rising read head: an octave (or two) up
    inline float octave (float x)
    {
        shift.write (x);
        const float W = 0.085f * (float) sr, inc = set.twoOctaves ? 3.0f : 1.0f;
        shPos += inc;
        if (shPos >= W) shPos -= W;
        float y = 0;
        for (int h = 0; h < 2; ++h)
        {
            float p = shPos + (float) h * W * 0.5f;
            if (p >= W) p -= W;
            const float s = std::sin (kPi * p / W);
            y += shift.read (W - p + 2.0f) * s * s;
        }
        shLp += (y - shLp) * onePoleFast (5200.0f); shHp += (shLp - shHp) * onePoleFast (260.0f);
        // the loop can only ever climb to a set level, so a long hall never runs away
        const float o = (shLp - shHp) * 1.5f;
        return 0.5f * o / std::sqrt (1.0f + 2.5f * o * o);
    }
    inline float onePoleFast (float hz) const { const float w = 2.0f * kPi * hz / (float) sr; return w / (1.0f + w); }

    double sr = 48000;
    WashSettings set;
    std::array<Line, N> tank;
    std::array<float, N> len {}, damp {}, loop {}, loopStep {}, lfo {}, modNow {}, modStep {};
    std::array<std::array<Line, 2>, 4> diff;
    std::array<std::array<int, 2>, 4> apLen {};
    std::array<Line, 2> echo, chorus;
    std::array<Grain, 2> grain;
    Line shift;
    std::array<float, 4> chPhase {}, chNow {}, chStep {};
    std::array<float, 2> hpZ {};
    float dampK = 0.3f, inK = 0.01f, putNow = 1, feedNow = 0.5f, chAmt = 0, chDepth = 0.35f, shAmt = 0;
    float shPos = 0, shLp = 0, shHp = 0, env = 0, peak = 0.05f, modePos = 1, modeStep = 0;
    float dampStep = 0, putStep = 0, feedStep = 0, chAmtStep = 0, shStep = 0;
    int modeNow = -1;
    bool half = true;
};
} // namespace wo
