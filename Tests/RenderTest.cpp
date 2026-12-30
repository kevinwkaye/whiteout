// Offline engine test, no JUCE: levels, aliasing, clicks, the dead stop, freeze, runaway tails,
// reverb behaviour, stability and CPU. Writes test-results.md. A failed check fails the build.
#define _USE_MATH_DEFINES
#include "WhiteoutEngine.h"
#include "../Source/Presets.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>

using namespace wo;
using Buf = std::vector<float>;
static int failures = 0;
static std::ostringstream md;

static void check (const char* what, bool ok, const char* fmt, double a = 0, double b = 0, double c = 0)
{
    char t[256];
    std::snprintf (t, sizeof t, fmt, a, b, c);
    std::printf ("%s  %-46s %s\n", ok ? "ok  " : "FAIL", what, t);
    md << "| " << what << " | " << t << " | " << (ok ? "pass" : "**FAIL**") << " |\n";
    if (! ok) ++failures;
}
static double db (double v) { return 20.0 * std::log10 (std::max (v, 1e-12)); }
static double rms (const Buf& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return std::sqrt (s / (double) (b - a)); }
static double peak (const Buf& x) { double p = 0; for (float v : x) p = std::max (p, (double) std::abs (v)); return p; }
static bool finite (const Buf& x) { for (float v : x) if (! std::isfinite (v)) return false; return true; }
static double tone (const Buf& x, size_t a, size_t n, double f, double sr)
{
    double re = 0, im = 0, w = 0;
    for (size_t i = 0; i < n; ++i) { const double h = 0.5 - 0.5 * std::cos (2 * M_PI * (double) i / (double) n), p = 2 * M_PI * f * (double) i / sr; re += h * x[a + i] * std::cos (p); im += h * x[a + i] * std::sin (p); w += h; }
    return 2 * std::sqrt (re * re + im * im) / w;
}

// picked chords and single notes, a second and a half each
static Buf guitar (double sr, double secs, double level)
{
    static const double chords[4][3] = { { 110, 164.8, 220 }, { 130.8, 196, 261.6 }, { 98, 146.8, 196 }, { 146.8, 220, 293.7 } };
    Buf x ((size_t) (secs * sr));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / sr, tt = std::fmod (t, 0.75);
        const int k = (int) (t / 0.75) % 4;
        double v = 0;
        for (double f : chords[k]) for (int h = 1; h < 9; ++h) v += std::sin (2 * M_PI * f * h * tt * (1 + 0.0002 * h * h)) / h * std::exp (-tt * (0.8 + 0.5 * h));
        x[i] = (float) (level * v * std::min (1.0, tt * 500) * std::min (1.0, (0.75 - tt) * 200));
    }
    return x;
}

struct Out { Buf l, r; double cpu = 0; };
static Out render (const Buf& in, EngineParams p, double sr, int block = 128, const std::function<void (double, EngineParams&, Engine&)>& move = {})
{
    Engine e;
    e.prepare (sr);
    Out o { in, in, 0 };
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < in.size(); i += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, in.size() - i);
        if (move) move ((double) i / sr, p, e);
        e.process (&o.l[i], &o.r[i], &o.l[i], &o.r[i], n, p);
    }
    o.cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / ((double) in.size() / sr) * 100;
    return o;
}

// the biggest jump the slope makes in one sample, against how much it normally moves: a click stands out
static double corner (const Buf& x, size_t a, size_t b) { double m = 0; for (size_t i = a + 2; i < b; ++i) m = std::max (m, (double) std::abs (x[i] - 2 * x[i - 1] + x[i - 2])); return m; }

static EngineParams preset (const presets::Preset& ps)
{
    EngineParams p;
    p.liftDb = 10; p.rise = 0.35f;
    auto pick = [&] (const char* id, float def) { for (auto& s : ps.sets) if (! std::strcmp (s.id, id)) return s.v; return def; };
    p.input = (int) pick ("input", 0); p.split = pick ("split", kSplitOff); p.mix = pick ("mix", 0.5f); p.width = pick ("width", 0.6f);
    p.wall.gain = pick ("gain", 0.55f); p.wall.bassDb = pick ("bass", 2.4f); p.wall.trebleDb = pick ("treble", 0); p.wall.lowGain = pick ("lowgain", 0) > 0.5f;
    p.wall.fuzz = pick ("fuzz", 0.7f); p.wall.tone = pick ("tone", 0.45f); p.wall.filterHz = pick ("filter", 12000); p.wall.voice = (int) pick ("voice", 0); p.wall.tight = pick ("tight", 0) > 0.5f;
    p.wash.mode = (int) pick ("washmode", 0); p.wash.decay = pick ("decay", 0.55f); p.wash.warmth = pick ("warmth", 0.45f); p.wash.depth = pick ("depth", 0.35f); p.wash.twoOctaves = pick ("octave", 0) > 0.5f;
    p.blend = pick ("blend", 0.5f); p.order = (int) pick ("order", 0); p.keepClean = pick ("keepclean", 0.08f); p.liftDb = pick ("lift", 10); p.gate = pick ("gate", 0.5f);
    p.rise = pick ("rise", 0.35f); p.fall = pick ("fall", 0.6f);
    return p;
}

int main()
{
    const double sr = 48000;
    const Buf in = guitar (sr, 9, 0.1);
    const size_t A = (size_t) (3 * sr), B = in.size();
    const double inRms = rms (in, A, B);
    md << "# Whiteout engine results\n\n| Check | Measured | Result |\n| --- | --- | --- |\n";

    // ---- clean, and the climb ----
    EngineParams dry; dry.washOn = false; dry.climb = 0;
    { auto o = render (in, dry, sr); double d = 0; for (size_t i = 0; i < B; ++i) d = std::max (d, (double) std::abs (o.l[i] - (i < 6 ? 0.0f : in[i - 6]))); check ("Heel, wash off: your sound untouched, 6 samples later", d < 1e-5, "biggest difference %.1f dBFS", db (d)); }
    {
        double last = -99, first = 0; bool rising = true; std::string line;
        for (int k = 0; k <= 10; ++k) { auto p = dry; p.climb = (float) k / 10; auto o = render (in, p, sr); const double v = db (rms (o.l, A, B) / inRms); if (v < last - 0.8) rising = false; last = v; if (k == 0) first = v; char t[16]; std::snprintf (t, 16, "%+.1f ", v); line += t; }
        std::printf ("      climb 0 to 100%%, dB against your clean level: %s\n", line.c_str());
        md << "| Climb 0 to 100% in tenths, dB against clean | " << line << " | |\n";
        check ("Climb gets louder all the way", rising && last - first > 7 && last - first < 16, "%.1f dB from heel to toe", last - first);
    }
    {
        double v[3]; int k = 0;
        for (double lev : { 0.02, 0.1, 0.25 }) { auto i2 = guitar (sr, 9, lev); auto p = dry; p.climb = 0.7f; auto o = render (i2, p, sr); v[k++] = db (rms (o.l, A, B) / rms (i2, A, B)); }
        check ("Quiet and loud guitars get the same wall", std::abs (v[0] - v[1]) < 3 && std::abs (v[2] - v[1]) < 3, "%+.1f, %+.1f, %+.1f dB over clean", v[0], v[1], v[2]);
    }

    // ---- aliasing: everything that isn't a harmonic of the note, up to 20 kHz ----
    for (int side = 0; side < 2; ++side)
    {
        double worst = -200;
        for (double f0 : { 660.0, 1318.0, 2637.0 })
        {
            const size_t N = 1 << 15; const double f = std::round (f0 * (double) N / sr) * sr / (double) N;
            Buf s (N * 4); for (size_t i = 0; i < s.size(); ++i) s[i] = (float) (0.2 * std::sin (2 * M_PI * f * (double) i / sr));
            auto p = dry; p.climb = 1; p.mix = (float) side; p.wall.gain = p.wall.fuzz = 1; p.keepClean = 0; p.width = 0; p.liftDb = 0; p.gate = 0;
            auto o = render (s, p, sr);
            // project out the harmonics, then what's left is aliasing
            Buf r (o.l.end() - (long) N, o.l.end()); const double all = rms (r, 0, N);
            for (double h = 0; h < 24000; h += f)
            {
                double re = 0, im = 0; for (size_t i = 0; i < N; ++i) { const double a = 2 * M_PI * h * (double) i / sr; re += r[i] * std::cos (a); im += r[i] * std::sin (a); }
                re *= (h == 0 ? 1.0 : 2.0) / (double) N; im *= 2.0 / (double) N;
                for (size_t i = 0; i < N; ++i) { const double a = 2 * M_PI * h * (double) i / sr; r[i] -= (float) (re * std::cos (a) + im * std::sin (a)); }
            }
            Biquad lp[2]; for (auto& b : lp) b.lowPass (sr, 20000);
            for (auto& v : r) v = lp[1].process (lp[0].process (v));
            worst = std::max (worst, db (rms (r, N / 4, N) / all));
        }
        check (side ? "Aliasing, fuzz flat out" : "Aliasing, grit flat out", worst < -45, "worst %.1f dB under the note", worst);
    }

    // ---- tone: against a plain clipper with no filters, which loses nothing ----
    {
        auto band = [&] (const Buf& x, double lo, double hi) { Biquad h[2], l[2]; for (auto& b : h) b.highPass (sr, lo); for (auto& b : l) b.lowPass (sr, hi); double s = 0; for (size_t i = 0; i < x.size(); ++i) { const float v = l[1].process (l[0].process (h[1].process (h[0].process (x[i])))); if (i >= A) s += (double) v * v; } return 10 * std::log10 (s); };
        Buf flat = in; { Oversampler4 o; Clipper k; float hp = 0; for (auto& v : flat) { float q[4]; o.up (v, q); for (auto& s : q) { hp += (s - hp) * onePole (sr * 4, 120); s = k.process ((s - hp) * 60); } v = o.down (q); } }
        // each band against the whole sound
        auto shape = [&] (const Buf& x, double lo, double hi) { return band (x, lo, hi) - band (x, 40, 16000); };
        for (int side = 0; side < 3; ++side)
        {
            auto p = dry; p.climb = 1; p.width = 0; p.mix = 0.5f * (float) side; auto o = render (in, p, sr);
            const double mids = shape (o.l, 500, 2500) - shape (flat, 500, 2500), top = shape (o.l, 4000, 9000) - shape (flat, 4000, 9000), low = shape (o.l, 50, 160) - shape (flat, 50, 160);
            static const char* nm[3] = { "Tone, grit", "Tone, grit and fuzz", "Tone, fuzz" };
            check (nm[side], mids > -0.3 && top > -3.0 && low < 1.0, "mids %+.1f, treble %+.1f, lows %+.1f dB against a plain clipper", mids, top, low);
        }
        // the clean sound and the distortion overlap as you climb, so they have to add up, not cancel
        double worst = 9;
        for (double f : { 1000.0, 2000.0, 4000.0, 6000.0 })
        {
            Buf s ((size_t) sr); for (size_t i = 0; i < s.size(); ++i) s[i] = (float) (0.05 * std::sin (2 * M_PI * f * (double) i / sr));
            auto p = dry; p.climb = 1; p.mix = 0; p.width = 0; p.gate = 0; p.liftDb = 0; p.wall.gain = 0; p.wall.lowGain = true; p.keepClean = 1;
            auto q = p; q.keepClean = 0;
            const size_t n = s.size() / 2; const double both = tone (render (s, p, sr).l, n, n, f, sr), dirt = tone (render (s, q, sr).l, n, n, f, sr);
            worst = std::min (worst, both / (dirt + 0.05));
        }
        check ("Clean and distortion add up, 1 to 6 kHz", worst > 0.9, "worst is %.0f%% of a perfect sum", worst * 100);
        auto p = dry; p.climb = 1; p.washOn = true; p.width = 0; auto o = render (in, p, sr);
        check ("Tone, with the wash", shape (o.l, 500, 2500) - shape (flat, 500, 2500) > -0.3 && shape (o.l, 4000, 9000) - shape (flat, 4000, 9000) > -4.0, "mids %+.1f, treble %+.1f dB", shape (o.l, 500, 2500) - shape (flat, 500, 2500), shape (o.l, 4000, 9000) - shape (flat, 4000, 9000));
    }

    // ---- mono ----
    {
        auto p = dry; p.climb = 1; p.width = 1; auto o = render (in, p, sr); Buf m (B); double c = 0; for (size_t i = 0; i < B; ++i) { m[i] = 0.5f * (o.l[i] + o.r[i]); c += i >= A ? o.l[i] * o.r[i] : 0; }
        const double L = rms (o.l, A, B), R = rms (o.r, A, B), M = rms (m, A, B);
        check ("Full width is wide, and safe in mono", db (M / std::sqrt ((L * L + R * R) / 2)) > -3.5, "correlation %.2f, mono loses %.1f dB", c / (double) (B - A) / (L * R), -db (M / std::sqrt ((L * L + R * R) / 2)));
    }

    // ---- low split ----
    {
        Buf s ((size_t) (4 * sr)); for (size_t i = 0; i < s.size(); ++i) s[i] = (float) (0.2 * std::sin (2 * M_PI * 41.2 * (double) i / sr) + 0.05 * std::sin (2 * M_PI * 659.3 * (double) i / sr));
        auto p = dry; p.input = InBass; p.split = 110; p.climb = 1; p.gate = 0; auto o = render (s, p, sr); const size_t n = (size_t) sr;
        const double g = db (tone (o.l, s.size() - n, n, 41.2, sr) / 0.2); check ("Bass, low E stays solid at the wall", std::abs (g) < 2, "%+.1f dB at 41 Hz", g);
    }

    // ---- footswitches: no clicks, and a proper dead stop ----
    {
        Buf s ((size_t) (4 * sr)); for (size_t i = 0; i < s.size(); ++i) s[i] = (float) (0.25 * std::min (1.0, (double) i / (0.2 * sr)) * std::sin (2 * M_PI * 110 * (double) i / sr));
        const double base = corner (s, 100, s.size());
        struct Move { const char* name; std::function<void (double, EngineParams&, Engine&)> f; };
        const Move moves[] = {
            { "bypass", [] (double t, EngineParams& p, Engine&) { p.bypass = std::fmod (t, 0.5) > 0.25; } },
            { "silence", [] (double t, EngineParams& p, Engine&) { p.silence = std::fmod (t, 0.5) > 0.25; } },
            { "wash on and off", [] (double t, EngineParams& p, Engine&) { p.washOn = std::fmod (t, 0.5) > 0.25; } },
            { "wash mode", [] (double t, EngineParams& p, Engine&) { p.wash.mode = (int) (t / 0.4) % 3; } },
            { "freeze", [] (double t, EngineParams& p, Engine&) { p.wash.freeze = std::fmod (t, 0.6) > 0.3; } },
            { "order", [] (double t, EngineParams& p, Engine&) { p.order = std::fmod (t, 0.5) > 0.25; } },
            { "low split", [] (double t, EngineParams& p, Engine&) { p.split = std::fmod (t, 0.5) > 0.25 ? 100 : kSplitOff; } },
        };
        for (auto& m : moves)
        {
            EngineParams p; p.climb = 0; p.gate = 0;
            auto o = render (s, p, sr, 64, m.f);
            const double c = corner (o.l, (size_t) sr / 2, s.size()) / base;
            check ((std::string ("No click: ") + m.name).c_str(), c < 6, "sharpest corner %.1f times the note's own", c);
        }
        // the dead stop from full height, frozen wash and all
        EngineParams p; p.climb = 1; p.wash.freeze = false;
        auto o = render (in, p, sr, 64, [] (double t, EngineParams& q, Engine&) { q.wash.freeze = t > 3; q.silence = t >= 5; });
        size_t k = (size_t) (5 * sr); double after = 0; size_t quietAt = 0;
        for (size_t i = B - 1; i > k; --i) if (std::abs (o.l[i]) > 1e-4) { quietAt = i; break; }
        for (size_t i = k + 480; i < B; ++i) after = std::max (after, (double) std::abs (o.l[i]));
        check ("Dead stop", after == 0 && (double) (quietAt - k) / sr < 0.006, "silent %.1f ms after the press", (double) (quietAt - k) / sr * 1000);
        Buf half = in; for (size_t i = (size_t) (5 * sr); i < B; ++i) half[i] = 0;
        auto o2 = render (half, p, sr, 64, [] (double t, EngineParams& q, Engine&) { q.silence = t >= 5 && t < 6; });
        check ("Nothing left over when you let go", rms (o2.l, (size_t) (6.05 * sr), (size_t) (7 * sr)) < 1e-4, "%.0f dBFS a second later", db (rms (o2.l, (size_t) (6.05 * sr), (size_t) (7 * sr))));
    }

    // ---- footswitch B: rise and fall take the time they say ----
    {
        auto p = dry; p.rise = 1; p.fall = 0.5f; float at1 = 0, at2 = 0, at3 = 0;
        render (in, p, sr, 64, [&] (double t, EngineParams& q, Engine& e) { q.wallIn = t >= 1 && t < 3; if (t < 1.5) at1 = e.climbHeight(); if (t < 2.02) at2 = e.climbHeight(); if (t < 3.52) at3 = e.climbHeight(); });
        check ("B rises and falls on time", at1 > 0.4f && at1 < 0.6f && at2 > 0.99f && at3 < 0.01f, "half way %.2f, top %.2f, back %.2f", at1, at2, at3);
    }
    // ---- expression: coarse MIDI steps come out smooth, and land quickly ----
    {
        float prev = 0, jump = 0, landed = 0; int cc = 0;
        auto p = dry; render (in, p, sr, 32, [&] (double t, EngineParams&, Engine& e) { const int v = std::min (127, (int) (t / 1.0 * 32) * 4); if (v != cc) { cc = v; e.climbCc ((float) v / 127.0f, 0); } const float c = e.climbHeight(); if (t > 0.1 && t < 0.95) jump = std::max (jump, std::abs (c - prev)); prev = c; });
        check ("Expression has no staircase", jump < 0.006f, "biggest step %.4f, from MIDI steps of 0.031", jump);
        double when = 0; render (in, p, sr, 32, [&] (double t, EngineParams&, Engine& e) { if (t >= 1 && landed == 0) { e.climbCc (1.0f, 0); landed = 1; } if (t > 1 && when == 0 && e.climbHeight() > 0.95f) when = t - 1; });
        check ("Expression lands quickly", when < 0.065, "a stamp to the toe arrives in %.0f ms", when * 1000);
    }

    // ---- the wash ----
    {
        Buf ping ((size_t) (14 * sr)); for (size_t i = 0; i < (size_t) (0.4 * sr); ++i) ping[i] = (float) (0.3 * std::sin (2 * M_PI * 440 * (double) i / sr) * std::sin (M_PI * (double) i / (0.4 * sr)));
        auto t60 = [&] (int mode, float decay) { EngineParams p; p.climb = 0; p.gate = 0; p.blend = 1; p.wash.mode = mode; p.wash.decay = decay; p.wash.depth = 0; p.wash.warmth = 1; auto o = render (ping, p, sr);
            const double a = db (rms (o.l, (size_t) (1.5 * sr), (size_t) (2.0 * sr))), b = db (rms (o.l, (size_t) (3.5 * sr), (size_t) (4.0 * sr))); return -60.0 * 2.0 / (b - a); };
        const double h0 = t60 (WashHall, 0.3f), h1 = t60 (WashHall, 0.8f);
        check ("Hall decay is what the knob says", std::abs (h0 / washSeconds (WashHall, 0.3f) - 1) < 0.25 && std::abs (h1 / washSeconds (WashHall, 0.8f) - 1) < 0.25, "%.1f and %.1f s", h0, h1);
        EngineParams p; p.gate = 0; p.blend = 1; p.wash.mode = WashReverse; p.wash.decay = 1; p.wash.depth = 0;
        Buf hit ((size_t) (2 * sr)); for (size_t i = 0; i < 480; ++i) hit[i + 4800] = (float) (0.4 * std::sin (2 * M_PI * 880 * (double) i / sr));
        auto o = render (hit, p, sr); const double early = rms (o.l, 4800 + 960, 4800 + 4800), late = rms (o.l, 4800 + 9600, 4800 + 28800);
        check ("Reverse swells after the note", late > early, "%.0f dB just after, %.0f dB later", db (early), db (late));
        p.wash.mode = WashHall; p.wash.decay = 0.7f; p.wash.depth = 1; p.wash.warmth = 1; auto o1 = render (ping, p, sr); p.wash.depth = 0; auto o0 = render (ping, p, sr);
        const size_t a = (size_t) (2 * sr), n = (size_t) (2 * sr);
        const double u1 = db (tone (o1.l, a, n, 880, sr)), u0 = db (tone (o0.l, a, n, 880, sr));
        check ("Hall's Depth grows an octave", u1 > u0 + 20, "octave up is %.0f dB, %.0f with Depth off", u1, u0);
        // freeze
        Buf held = guitar (sr, 34, 0.16); for (size_t i = (size_t) (4 * sr); i < held.size(); ++i) held[i] = 0;
        for (int m = 0; m < 3; ++m)
        {
            EngineParams q; q.climb = 0; q.blend = 1; q.wash.mode = m; auto f = render (held, q, sr, 128, [] (double t, EngineParams& r, Engine&) { r.wash.freeze = t > 3.6; });
            const double x = db (rms (f.l, (size_t) (6 * sr), (size_t) (8 * sr))), y = db (rms (f.l, (size_t) (32 * sr), (size_t) (34 * sr)));
            static const char* nm[3] = { "Freeze holds, Focus", "Freeze holds, Reverse", "Freeze holds, Hall" };
            check (nm[m], std::abs (x - y) < 6 && x > -60, "%.1f dB, then %.1f dB 26 s later", x, y);
        }
        // the longest, brightest, most octaves: a minute of playing then the tail must fall
        Buf longIn = guitar (sr, 80, 0.3); for (size_t i = (size_t) (60 * sr); i < longIn.size(); ++i) longIn[i] = 0;
        for (int oct = 0; oct < 2; ++oct)
        {
            EngineParams q; q.climb = 1; q.blend = 1; q.gate = 0; q.wash.mode = WashHall; q.wash.decay = 1; q.wash.depth = 1; q.wash.warmth = 1; q.wash.twoOctaves = oct; auto f = render (longIn, q, sr);
            const double x = db (rms (f.l, (size_t) (50 * sr), (size_t) (60 * sr))), y = db (rms (f.l, (size_t) (76 * sr), (size_t) (80 * sr)));
            check (oct ? "No runaway, two octaves flat out" : "No runaway, one octave flat out", finite (f.l) && peak (f.l) < 0.95 && y < x - 3, "%.1f dB playing, %.1f dB 16 s after", x, y);
        }
    }

    // ---- noise, silence, every preset, sample rates ----
    {
        Buf hiss ((size_t) (8 * sr)); unsigned r = 1; for (size_t i = 0; i < hiss.size(); ++i) { r = r * 1664525u + 1013904223u; hiss[i] = (float) ((double) r / 4294967296.0 - 0.5) * 0.0006f + (i < (size_t) (4 * sr) ? in[i] : 0.0f); }
        auto p = dry; p.climb = 1; auto o = render (hiss, p, sr); const double q = db (rms (o.l, (size_t) (6 * sr), (size_t) (8 * sr)));
        check ("The gate shuts on hiss at the wall", q < -70, "%.0f dBFS between phrases", q);
        Buf none ((size_t) (4 * sr)); auto z = render (none, EngineParams(), sr); check ("Silence in, silence out", peak (z.l) < 1e-6, "%.0f dBFS", db (peak (z.l)));
    }
    md << "\n| Preset | Heel | Toe | Peak | Mono loss |\n| --- | --- | --- | --- | --- |\n";
    bool ok = true; double loMin = 99, loMax = -99;
    for (auto& ps : presets::all())
    {
        double v[2], pk = 0, ml = 0;
        for (int c = 0; c < 2; ++c) { auto p = preset (ps); p.climb = (float) c; auto o = render (in, p, sr); if (! finite (o.l) || ! finite (o.r)) ok = false; pk = std::max ({ pk, peak (o.l), peak (o.r) });
            Buf m (B); for (size_t i = 0; i < B; ++i) m[i] = 0.5f * (o.l[i] + o.r[i]); const double s = std::sqrt ((std::pow (rms (o.l, A, B), 2) + std::pow (rms (o.r, A, B), 2)) / 2); v[c] = db (s / inRms); ml = std::max (ml, db (s / rms (m, A, B))); }
        std::printf ("      %-20s heel %+5.1f  toe %+5.1f  peak %.2f  mono loss %.1f dB\n", ps.name, v[0], v[1], pk, ml);
        char t[160]; std::snprintf (t, 160, "| %s | %+.1f dB | %+.1f dB | %.2f | %.1f dB |\n", ps.name, v[0], v[1], pk, ml); md << t;
        if (pk > 0.95 || v[0] < -4 || v[0] > 4 || v[1] < v[0] || ml > 4.5) ok = false;
        loMin = std::min (loMin, v[1]); loMax = std::max (loMax, v[1]);
    }
    md << "\n| Check | Measured | Result |\n| --- | --- | --- |\n";
    check ("Presets: sane levels, no overs, mono safe", ok, "toe is %+.1f to %+.1f dB over clean", loMin, loMax);
    for (double r : { 44100.0, 96000.0 }) { auto i2 = guitar (r, 6, 0.16); EngineParams p; p.climb = 0.8f; auto o = render (i2, p, r); const double v = db (rms (o.l, (size_t) (3 * r), i2.size()) / rms (i2, (size_t) (3 * r), i2.size())); auto i3 = guitar (sr, 6, 0.16); auto q = render (i3, p, sr); const double w = db (rms (q.l, (size_t) (3 * sr), i3.size()) / rms (i3, (size_t) (3 * sr), i3.size())); check (r < 48000 ? "Same at 44.1 kHz" : "Same at 96 kHz", finite (o.l) && std::abs (v - w) < 1.5, "%+.1f dB, %+.1f at 48 kHz", v, w); }

    // ---- CPU ----
    {
        md << "\n| CPU, percent of one core at 48 kHz | 64 samples | 128 samples |\n| --- | --- | --- |\n";
        double worst = 0;
        for (auto& row : std::initializer_list<std::pair<const char*, int>> { { "Clean, wash on", 0 }, { "Wall and wash, mono in", 1 }, { "Wash into wall, Hall, all up", 2 } })
        {
            EngineParams p; p.climb = row.second ? 1 : 0; if (row.second == 2) { p.order = 1; p.wash.mode = WashHall; p.wash.depth = 1; }
            double c[2]; int k = 0; for (int b : { 64, 128 }) { double best = 1e9; for (int t = 0; t < 3; ++t) best = std::min (best, render (in, p, sr, b).cpu); c[k++] = best; worst = std::max (worst, best); }
            char t[160]; std::snprintf (t, 160, "| %s | %.2f%% | %.2f%% |\n", row.first, c[0], c[1]); md << t; std::printf ("      CPU %-30s 64: %.2f%%  128: %.2f%%\n", row.first, c[0], c[1]);
        }
        md << "\n| Check | Measured | Result |\n| --- | --- | --- |\n";
        check ("CPU", worst < 15, "worst %.1f%% of a core", worst);
    }
    std::ofstream ("test-results.md") << md.str();
    std::printf ("%s\n", failures ? "FAILED" : "All passed");
    return failures ? 1 : 0;
}
