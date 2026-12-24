#pragma once

#include "engine/WhiteoutEngine.h"
#include "Presets.h"
#include <juce_audio_processors/juce_audio_processors.h>

// Every control, footswitch action and Keeper action is a parameter in this one list,
// so a remote controller (the Pi rig's phone page) can read and set all of it.
namespace ParamIDs
{
inline constexpr const char *climb = "climb", *gain = "gain", *bass = "bass", *treble = "treble", *lowGain = "lowgain",
                            *fuzz = "fuzz", *tone = "tone", *filter = "filter", *voice = "voice", *tight = "tight",
                            *mix = "mix", *level = "level", *width = "width", *split = "split",
                            *washMode = "washmode", *blend = "blend", *decay = "decay", *warmth = "warmth", *depth = "depth",
                            *order = "order", *washOn = "washon", *freeze = "freeze", *wallIn = "wallin", *silence = "silence",
                            *input = "input", *preset = "preset", *bypass = "bypass", *keeper = "keeper",
                            *rise = "rise", *fall = "fall", *gate = "gate", *keepClean = "keepclean", *lift = "lift",
                            *octave = "octave", *output = "output";
} // namespace ParamIDs

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    using namespace ParamIDs;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto choice = [&] (const char* id, const char* name, StringArray c, int def)
    { p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, c, def)); };
    auto flag = [&] (const char* id, const char* name, bool def)
    { p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto real = [&] (const char* id, const char* name, NormalisableRange<float> r, float def, const char* unit,
                     std::function<String (float, int)> text, std::function<float (const String&)> back = {})
    {
        auto a = AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction (std::move (text));
        if (back) a = a.withValueFromStringFunction (std::move (back));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, a));
    };
    auto pct = [] (float v, int) { return String (roundToInt (v * 100.0f)) + "%"; };
    auto unpct = [] (const String& s) { return s.getFloatValue() / 100.0f; };
    auto ten = [] (float v, int) { return String (v * 10.0f, 1); };
    auto unten = [] (const String& s) { return s.getFloatValue() / 10.0f; };
    auto dbs = [] (float v, int) { return std::abs (v) < 0.25f ? String ("FLAT") : (v > 0 ? "+" : "") + String (v, 1) + " DB"; };
    auto secs = [] (float v, int) { return v < 1.0f ? String (roundToInt (v * 1000.0f)) + " MS" : String (v, 1) + " S"; };
    auto unsecs = [] (const String& s) { return s.containsIgnoreCase ("ms") ? s.getFloatValue() / 1000.0f : s.getFloatValue(); };
    auto skewed = [] (float lo, float hi, float mid) { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (mid); return r; };
    const NormalisableRange<float> unit { 0.0f, 1.0f };

    StringArray names;
    for (auto& s : presets::all()) names.add (s.name);
    choice (preset, "Preset", names, 0);
    choice (input, "Input", { "Guitar", "Bass", "Synth", "Drums" }, 0);
    real (climb, "Climb", unit, 0.0f, "", pct, unpct);

    // the wall
    real (gain, "Grit Gain", unit, 0.55f, "", ten, unten);
    real (bass, "Grit Bass", { -12.0f, 12.0f }, 2.4f, "dB", dbs);
    real (treble, "Grit Treble", { -12.0f, 12.0f }, 0.0f, "dB", dbs);
    flag (lowGain, "Low Gain", false);
    real (fuzz, "Fuzz", unit, 0.7f, "", ten, unten);
    real (tone, "Fuzz Tone", unit, 0.45f, "", [] (float v, int) { return v < 0.3f ? "DARK" : (v < 0.6f ? "MIDDLE" : "BRIGHT"); });
    real (filter, "Fuzz Filter", skewed (500.0f, 12000.0f, 2500.0f), 12000.0f, "Hz", [] (float v, int) { return v > 11500.0f ? String ("OPEN") : String (v / 1000.0f, 1) + " KHZ"; });
    choice (voice, "Fuzz Voice", { "Flat", "Full", "Scoop" }, 0);
    flag (tight, "Tight", false);
    real (mix, "Mix", unit, 0.5f, "", [] (float v, int) { return v < 0.03f ? "ALL GRIT" : v < 0.47f ? "MORE GRIT" : v <= 0.53f ? "BOTH" : v <= 0.97f ? "MORE FUZZ" : "ALL FUZZ"; });
    real (level, "Level", { 0.0f, 10.0f }, 6.0f, "", [] (float v, int) { return String (v, 1); });
    real (width, "Width", unit, 0.6f, "", [] (float v, int) { return v < 0.03f ? String ("MONO") : String (roundToInt (v * 100.0f)) + "%"; });
    real (split, "Low Split", skewed (wo::kSplitOff, 250.0f, 100.0f), wo::kSplitOff, "Hz",
          [] (float v, int) { return v <= wo::kSplitOff + 1.0f ? String ("OFF") : String (roundToInt (v)) + " HZ"; });

    // the wash
    choice (washMode, "Wash Mode", { "Focus", "Reverse", "Hall" }, 0);
    real (blend, "Blend", unit, 0.5f, "", pct, unpct);
    real (decay, "Decay", unit, 0.55f, "", ten, unten);   // the panel shows it as seconds or milliseconds for the mode
    real (warmth, "Warmth", unit, 0.45f, "", [] (float v, int) { return v < 0.35f ? "WARM" : (v < 0.65f ? "SOFT" : "BRIGHT"); });
    real (depth, "Depth", unit, 0.35f, "", pct, unpct);
    choice (order, "Order", { "Wall into wash", "Wash into wall" }, 0);

    // the footswitches
    flag (wallIn, "Wall In", false);
    flag (washOn, "Wash On", true);
    flag (freeze, "Freeze", false);
    flag (silence, "Silence", false);

    // the Deep page
    real (rise, "Rise", skewed (0.005f, 8.0f, 0.8f), 0.35f, "s", secs, unsecs);
    real (fall, "Fall", skewed (0.005f, 8.0f, 0.8f), 0.6f, "s", secs, unsecs);
    real (keepClean, "Keep Clean", unit, 0.08f, "", pct, unpct);
    real (lift, "Lift", { 0.0f, 16.0f }, 10.0f, "dB", [] (float v, int) { return "+" + String (v, 1) + " DB"; });
    real (gate, "Gate", unit, 0.5f, "", [] (float v, int) { return v <= 0.01f ? String ("OFF") : String (v * 10.0f, 1); });
    choice (octave, "Hall Octave", { "One up", "Two up" }, 0);
    real (output, "Output", { -12.0f, 6.0f }, 0.0f, "dB", dbs);

    flag (bypass, "Bypass", false);
    flag (keeper, "Keeper", false);
    return { p.begin(), p.end() };
}
