#pragma once

// The wall: two distortions side by side, after the Reuss Plasmatron.
//   Grit  a high-gain distortion with strong bass and treble controls, voiced after the
//         Danelectro Fab Tone
//   Fuzz  two clipping stages in a row and a scooped tone control, after the op-amp Big Muff,
//         with the Keeley Loomer's three voices and sweepable filter added
// There's no published Plasmatron schematic, so this is built from what the two circuits it
// combines are known to do, not from a trace of the pedal. Clipping runs at four times the
// sample rate.

#include "Dsp.h"

namespace wo
{
enum FuzzVoice { VoiceFlat = 0, VoiceFull = 1, VoiceScoop = 2 };

struct WallSettings
{
    float gain = 0.55f, bassDb = 2.4f, trebleDb = 0.0f;
    bool lowGain = false;
    float fuzz = 0.7f, tone = 0.45f, filterHz = 12000.0f;
    int voice = VoiceFlat;
    bool tight = false;
    float inputHp = 80.0f;    // from the Input setting
    float preGain = 1.0f;     // from how loud you play
};

// everything worked out once per control step, shared by both channels
struct WallCoeffs
{
    float gGain = 0, gHp = 0, gLp1 = 0, gHp2 = 0, gLp2 = 0;
    float fGain = 0, fGain2 = 0, fHp = 0, fLp1 = 0, fHp2 = 0, fLp2 = 0;
    float tLo = 0, tHi = 0, toneLp = 0, toneHp = 0;
    Biquad bass, treble, body, voice, filt[2];
    float gOut = 1, fOut = 1, open = 1;

    void set (double sr, const WallSettings& s)
    {
        const double os = sr * 4.0;
        gHp = onePole (os, s.inputHp * 1.6); gLp1 = onePole (os, 9500.0); gHp2 = onePole (os, 170.0); gLp2 = onePole (os, 12000.0);
        gGain = s.preGain * (s.lowGain ? 0.16f : 1.0f) * 5.0f * std::pow (45.0f, s.gain);
        fHp = onePole (os, s.tight ? 210.0 : (double) s.inputHp * 1.3); fLp1 = onePole (os, 7000.0); fHp2 = onePole (os, 90.0); fLp2 = onePole (os, 10000.0);
        fGain = s.preGain * 7.0f * std::pow (45.0f, s.fuzz);
        fGain2 = 3.0f + 4.0f * s.fuzz;

        bass.shelf (sr, 130.0, s.bassDb, false);
        treble.shelf (sr, 2600.0, s.trebleDb, true);
        body.peak (sr, 1100.0, 0.5, 3.0);

        // the passive tone control: a low-pass and a high-pass that leave a body near 1 kHz between them
        toneLp = onePole (sr, 408.0); toneHp = onePole (sr, 1850.0);
        tLo = (1.0f - s.tone) * 1.5f; tHi = s.tone * 2.0f;
        static const float voiceDb[3] = { 5.5f, 11.5f, -3.0f };
        // how loud each voice comes out, measured, so changing voice keeps the level
        static const float voiceTrim[3] = { 1.0f, 0.72f, 1.14f };
        const int v = std::max (0, std::min (2, s.voice));
        voice.peak (sr, 1000.0, 0.6, voiceDb[v]);
        filt[0].lowPass (sr, s.filterHz, 0.62); filt[1].copyCoeffs (filt[0]);
        open = ramp (8000.0f, 11500.0f, s.filterHz);   // open means open: no filter in the way at all
        // less gain clips less, so it comes out quieter: put most of that back
        gOut = 0.72f + 0.36f * (1.0f - s.gain) * (1.0f - s.gain) + (s.lowGain ? 0.18f : 0.0f);
        fOut = 0.9f * voiceTrim[v] * (1.0f + 0.15f * (1.0f - s.fuzz)) * dbToGain (s.tone < 0.45f ? -4.8f * (0.45f - s.tone) / 0.45f : 5.5f * (s.tone - 0.45f) / 0.55f) * (s.filterHz < 6000.0f ? 1.0f + 0.35f * (1.0f - s.filterHz / 6000.0f) : 1.0f);
    }
};

class WallChannel
{
public:
    void reset()
    {
        os.reset(); osF.reset(); c1.reset(); c2.reset(); c3.reset(); c4.reset();
        for (auto& v : z) v = 0;
        for (auto* b : { &bass, &treble, &body, &voice, &f1, &f2 }) b->reset();
        dcG = dcF = 0;
    }
    void take (const WallCoeffs& k)
    {
        bass.copyCoeffs (k.bass); treble.copyCoeffs (k.treble); body.copyCoeffs (k.body); voice.copyCoeffs (k.voice);
        f1.copyCoeffs (k.filt[0]); f2.copyCoeffs (k.filt[1]);
    }

    // wantG and wantF: a side that can't be heard isn't worked out
    inline void process (float x, const WallCoeffs& k, bool wantG, bool wantF, float& g, float& f)
    {
        float v[4], gv[4], fv[4];
        os.up (x, v);
        g = f = 0;
        if (wantG)
        {
            for (int i = 0; i < 4; ++i)
            {
                z[0] += (v[i] - z[0]) * k.gHp;
                float a = c1.process ((v[i] - z[0]) * k.gGain + 0.22f);     // a little lopsided, for even harmonics
                z[1] += (a - z[1]) * k.gLp1; a = z[1];
                z[2] += (a - z[2]) * k.gHp2; a -= 0.55f * z[2];             // tighten before the second stage
                a = c2.process (a * 5.5f);
                z[3] += (a - z[3]) * k.gLp2;
                gv[i] = z[3];
            }
            g = os.down (gv);
            dcG += (g - dcG) * 0.0012f;
            g = treble.process (bass.process (body.process (g - dcG))) * k.gOut;
        }
        if (wantF)
        {
            for (int i = 0; i < 4; ++i)
            {
                z[4] += (v[i] - z[4]) * k.fHp;
                float a = c3.process ((v[i] - z[4]) * k.fGain);
                z[5] += (a - z[5]) * k.fLp1; a = z[5];
                z[6] += (a - z[6]) * k.fHp2;
                a = c4.process ((a - z[6]) * k.fGain2);
                z[7] += (a - z[7]) * k.fLp2;
                fv[i] = z[7];
            }
            f = osF.down (fv);
            dcF += (f - dcF) * 0.0012f;
            f -= dcF;
            z[8] += (f - z[8]) * k.toneLp;
            z[9] += (f - z[9]) * k.toneHp;
            f = voice.process (z[8] * k.tLo + (f - z[9]) * k.tHi + 0.25f * (z[9] - z[8]));
            const float swept = f2.process (f1.process (f));
            f = (swept + (f - swept) * k.open) * k.fOut;
        }
    }

private:
    Oversampler4 os, osF;
    Clipper c1, c2, c3, c4;
    std::array<float, 10> z {};
    Biquad bass, treble, body, voice, f1, f2;
    float dcG = 0, dcF = 0;
};
} // namespace wo
