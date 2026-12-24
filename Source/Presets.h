#pragma once

// Factory presets. Each lists only what differs from the defaults, in the units the controls show.
// Climb, bypass, freeze and the footswitch states are yours, so a preset never touches them.
#include <vector>

namespace presets
{
struct Set { const char* id; float v; };
struct Preset { const char* name; std::vector<Set> sets; };

inline const std::vector<Preset>& all()
{
    static const std::vector<Preset> list = {
        { "First Frost", {} },
        { "Slow Snowfall", { { "washmode", 1 }, { "decay", 0.71f }, { "depth", 0.3f }, { "warmth", 0.35f }, { "blend", 0.6f }, { "gain", 0.35f }, { "lowgain", 1 }, { "mix", 0.35f }, { "rise", 2.5f }, { "fall", 1.5f } } },
        { "Cathedral Collapse", { { "washmode", 2 }, { "decay", 0.7f }, { "depth", 0.45f }, { "warmth", 0.5f }, { "blend", 0.65f }, { "gain", 0.7f }, { "fuzz", 0.75f }, { "mix", 0.55f }, { "width", 0.8f }, { "rise", 1.2f } } },
        { "Velvet Violence", { { "mix", 0.85f }, { "fuzz", 0.8f }, { "tone", 0.35f }, { "voice", 2 }, { "bass", 4 }, { "blend", 0.35f }, { "warmth", 0.35f }, { "decay", 0.35f } } },
        { "Static Storm", { { "mix", 0.1f }, { "gain", 0.9f }, { "treble", 4 }, { "bass", 5 }, { "tight", 1 }, { "blend", 0.25f }, { "decay", 0.25f }, { "rise", 0.01f }, { "fall", 0.02f }, { "gate", 0.6f } } },
        { "Tremolo Tundra", { { "gain", 0.45f }, { "lowgain", 1 }, { "mix", 0.3f }, { "tone", 0.55f }, { "voice", 1 }, { "washmode", 0 }, { "decay", 0.75f }, { "depth", 0.55f }, { "blend", 0.6f }, { "warmth", 0.6f }, { "keepclean", 0.3f }, { "rise", 4.0f }, { "fall", 1.0f } } },
        { "Bass Blizzard", { { "input", 1 }, { "split", 110 }, { "mix", 0.6f }, { "fuzz", 0.65f }, { "gain", 0.5f }, { "bass", 0 }, { "tone", 0.4f }, { "voice", 1 }, { "blend", 0.3f }, { "decay", 0.4f }, { "warmth", 0.4f }, { "keepclean", 0.2f }, { "lift", 6.0f } } },
        { "Dusty Drums", { { "input", 3 }, { "split", 90 }, { "mix", 0.25f }, { "gain", 0.3f }, { "lowgain", 1 }, { "treble", -4 }, { "filter", 3500 }, { "blend", 0.3f }, { "decay", 0.2f }, { "warmth", 0.25f }, { "depth", 0.2f }, { "lift", 4.0f }, { "keepclean", 0.35f }, { "gate", 0.0f } } },
        { "Witch Winter", { { "input", 2 }, { "order", 1 }, { "washmode", 2 }, { "decay", 0.55f }, { "warmth", 0.2f }, { "depth", 0.2f }, { "mix", 0.7f }, { "fuzz", 0.55f }, { "tone", 0.25f }, { "voice", 1 }, { "blend", 0.6f }, { "filter", 5000 }, { "gate", 0.1f } } },
        { "Sleepy Snow", { { "washmode", 0 }, { "lowgain", 1 }, { "gain", 0.2f }, { "treble", -5 }, { "mix", 0.15f }, { "decay", 0.6f }, { "warmth", 0.15f }, { "depth", 0.7f }, { "blend", 0.65f }, { "keepclean", 0.5f }, { "lift", 3.0f }, { "rise", 1.5f }, { "fall", 1.5f } } },
        { "Backwards Blizzard", { { "washmode", 1 }, { "decay", 0.43f }, { "depth", 0.6f }, { "warmth", 0.6f }, { "blend", 0.75f }, { "gain", 0.7f }, { "fuzz", 0.8f }, { "mix", 0.6f }, { "width", 0.9f } } },
        { "Frozen Forever", { { "order", 1 }, { "washmode", 2 }, { "decay", 0.9f }, { "depth", 0.6f }, { "octave", 1 }, { "warmth", 0.55f }, { "blend", 0.7f }, { "gain", 0.6f }, { "fuzz", 0.75f }, { "mix", 0.5f }, { "width", 1.0f }, { "rise", 3.0f }, { "fall", 3.0f } } },
    };
    return list;
}
} // namespace presets
