#pragma once

// Small DSP building blocks for Whiteout's engine.
// Plain C++17, no JUCE and no platform code, so the engine builds for Windows x64 and Linux ARM64.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace wo
{
constexpr float kPi = 3.14159265358979f;

inline float dbToGain (float d) { return std::pow (10.0f, d / 20.0f); }
inline float gainToDb (float g) { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
inline float clamp01 (float v) { return std::min (1.0f, std::max (0.0f, v)); }
// a fade with no corners between a and b
inline float ramp (float a, float b, float x) { const float t = clamp01 ((x - a) / (b - a)); return t * t * (3.0f - 2.0f * t); }
inline float onePole (double sr, double hz) { return 1.0f - (float) std::exp (-2.0 * 3.14159265358979 * hz / sr); }
inline float perStep (double seconds, double tau) { return 1.0f - (float) std::exp (-seconds / tau); }

// RBJ biquad, transposed direct form II
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void lowPass (double sr, double f, double q = 0.70710678)
    {
        const double w = w0 (sr, f), c = std::cos (w), al = std::sin (w) / (2.0 * q);
        put ((1.0 - c) * 0.5, 1.0 - c, (1.0 - c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void highPass (double sr, double f, double q = 0.70710678)
    {
        const double w = w0 (sr, f), c = std::cos (w), al = std::sin (w) / (2.0 * q);
        put ((1.0 + c) * 0.5, -(1.0 + c), (1.0 + c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void peak (double sr, double f, double q, double db)
    {
        const double A = std::pow (10.0, db / 40.0), w = w0 (sr, f), c = std::cos (w), al = std::sin (w) / (2.0 * q);
        put (1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
    }
    void shelf (double sr, double f, double db, bool high)
    {
        const double A = std::pow (10.0, db / 40.0), w = w0 (sr, f), c = std::cos (w), s = std::sin (w) * 0.70710678, k = 2.0 * std::sqrt (A) * s;
        const double g = high ? -1.0 : 1.0;
        put (A * ((A + 1) - g * (A - 1) * c + k), g * 2 * A * ((A - 1) - g * (A + 1) * c), A * ((A + 1) - g * (A - 1) * c - k),
             (A + 1) + g * (A - 1) * c + k, g * -2 * ((A - 1) + g * (A + 1) * c), (A + 1) + g * (A - 1) * c - k);
    }
    void reset() { z1 = z2 = 0.0f; }
    // a filter whose settings glide borrows new coefficients but keeps its own memory
    void copyCoeffs (const Biquad& o) { b0 = o.b0; b1 = o.b1; b2 = o.b2; a1 = o.a1; a2 = o.a2; }
    inline float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    static double w0 (double sr, double f) { return 2.0 * 3.14159265358979 * std::min (f, sr * 0.45) / sr; }
    void put (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
};

// Linkwitz-Riley 4th-order crossover: the low and high outputs sum back flat
struct Crossover
{
    Biquad lp[2], hp[2];
    double freq = -1;
    void set (double sr, double f)
    {
        if (std::abs (f - freq) < 0.25) return;
        freq = f;
        Biquad l, h;
        l.lowPass (sr, f); h.highPass (sr, f);
        for (auto& b : lp) b.copyCoeffs (l);
        for (auto& b : hp) b.copyCoeffs (h);
    }
    void reset() { for (auto& b : lp) b.reset(); for (auto& b : hp) b.reset(); }
    inline void split (float x, float& lo, float& hi)
    {
        lo = lp[1].process (lp[0].process (x));
        hi = hp[1].process (hp[0].process (x));
    }
};

// A value that glides to its target over a set number of samples
struct Glide
{
    float value = 0, target = 0, step = 0;
    int left = 0;
    void snap (float v) { value = target = v; left = 0; }
    void to (float v, int samples)
    {
        target = v;
        if (samples <= 1) { value = v; left = 0; return; }
        step = (v - value) / (float) samples;
        left = samples;
    }
    inline float next()
    {
        if (left > 0) { value += step; if (--left == 0) value = target; }
        return value;
    }
};

// An on or off fade with no corners at either end
struct Fade
{
    Glide g;
    float shaped = 0;
    void snap (float v) { g.snap (v); shaped = shape (v); }
    void to (float v, int samples) { g.to (v, samples); }
    inline float next() { if (g.left > 0) shaped = shape (g.next()); return shaped; }
    static float shape (float v) { return v * v * (3.0f - 2.0f * v); }
};

// Two-path allpass halfband filters (elliptic, IIR), for oversampling with next to no delay.
// Inner has a tight transition for 1x to 2x, Outer a gentle one for 2x to 4x.
template <int N>
struct Halfband
{
    std::array<float, N> c {}, xa {}, ya {};
    void reset() { xa.fill (0); ya.fill (0); }
    // up: one sample in, two out
    inline void up (float x, float& first, float& second)
    {
        float a = x, b = x;
        run (a, b);
        first = a; second = b;
    }
    // down: two samples in, one out
    inline float down (float first, float second)
    {
        float a = second, b = first;
        run (a, b);
        return 0.5f * (a + b);
    }

private:
    inline void run (float& a, float& b)
    {
        for (int i = 0; i < N; i += 2)
        {
            const float ta = (a - ya[(size_t) i]) * c[(size_t) i] + xa[(size_t) i];
            xa[(size_t) i] = a; ya[(size_t) i] = ta; a = ta;
            const float tb = (b - ya[(size_t) i + 1]) * c[(size_t) i + 1] + xa[(size_t) i + 1];
            xa[(size_t) i + 1] = b; ya[(size_t) i + 1] = tb; b = tb;
        }
    }
};

struct Oversampler4
{
    Halfband<12> up1, down1;
    Halfband<8> up2, down2;
    Oversampler4()
    {
        up1.c = down1.c = { 0.036681502163648017f, 0.13654762463195771f, 0.2746317593794541f, 0.42313861743656667f, 0.56109896978791948f, 0.6775400499741616f,
                            0.769741833862266f, 0.839889624849638f, 0.8922608180038789f, 0.9315419599631839f, 0.962094548378084f, 0.9878163707328971f };
        up2.c = down2.c = { 0.07711507983241622f, 0.2659685265210946f, 0.4820706250610472f, 0.6651041532634957f,
                            0.7968204713315797f, 0.8841015085506159f, 0.9412514277740471f, 0.9820054141886075f };
    }
    void reset() { up1.reset(); down1.reset(); up2.reset(); down2.reset(); }
    inline void up (float x, float* four)
    {
        float a, b;
        up1.up (x, a, b);
        up2.up (a, four[0], four[1]);
        up2.up (b, four[2], four[3]);
    }
    inline float down (const float* four)
    {
        const float a = down2.down (four[0], four[1]);
        const float b = down2.down (four[2], four[3]);
        return down1.down (a, b);
    }
};

// A diode-style clipper, x / sqrt (1 + x squared), with first-order antiderivative anti-aliasing.
// Its antiderivative makes the usual divide-by-nothing case disappear, so it's cheap and never spits.
struct Clipper
{
    float x1 = 0, f1 = 1;
    void reset() { x1 = 0; f1 = 1; }
    inline float process (float x)
    {
        const float f = std::sqrt (1.0f + x * x);
        const float y = (x + x1) / (f + f1);
        x1 = x; f1 = f;
        return y;
    }
};

// A delay line that can be emptied at once: reads beyond what's been written since clear() are silent
struct Line
{
    std::vector<float> b;
    int mask = 0, w = 0, since = 0;
    void prepare (int maxDelay)
    {
        int n = 16;
        while (n < maxDelay + 8) n <<= 1;
        b.assign ((size_t) n, 0.0f);
        mask = n - 1; w = 0; since = 0;
    }
    void clear() { since = 0; }
    inline void write (float x) { w = (w + 1) & mask; b[(size_t) w] = x; if (since <= mask) ++since; }
    // whole samples back: 0 is the newest
    inline float at (int d) const { return d < since ? b[(size_t) ((w - d) & mask)] : 0.0f; }
    // four-point Hermite, for moving reads
    inline float read (float d) const
    {
        const int i = (int) d;
        const float f = d - (float) i;
        const float ym = at (std::max (0, i - 1)), y0 = at (i), y1 = at (i + 1), y2 = at (i + 2);
        const float c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }
};

// Leaves anything under -2.4 dBFS alone and never lets the output past -1.1 dBFS
inline float softCeiling (float x)
{
    constexpr float knee = 0.76f, top = 0.88f;
    const float a = std::abs (x);
    if (a <= knee) return x;
    const float y = knee + (top - knee) * std::tanh ((a - knee) / (top - knee));
    return x < 0.0f ? -y : y;
}
} // namespace wo
