# Whiteout

Two distortions and three reverbs that climb from a whisper to a wall, for post-rock guitars. A VST3 for Ableton Live in the Flip Fella family, for guitar, bass, synth and drums.

- **Climb**: one control, on the expression pedal, brings everything in. Heel down is your clean sound. Then grit, then fuzz on top, then the whole wall, louder and wider than you started.
- **The wall**: a high-gain distortion (Grit) and a two-stage fuzz (Fuzz) side by side, with separate controls and a mix. Low Split keeps the bottom end clean on bass and drums.
- **The wash**: Focus (echoes into a dense reverb with a chorus), Reverse (backwards swells that dip in pitch when you dig in) and Hall (a very long tail that can keep climbing in octaves). It can run after the wall or before it.
- **The stop**: hold A and everything goes silent in about 5 ms, tail included.

## Download

- Windows VST3: [Whiteout-Windows.zip](https://github.com/kevinwkaye/whiteout/raw/builds/Whiteout-Windows.zip). Unzip and copy `Whiteout.vst3` to `C:\Program Files\Common Files\VST3`, then rescan plugins in Ableton.
- Linux ARM64 (VST3 and LV2, for the Pi rig): [Whiteout-Linux-ARM64.zip](https://github.com/kevinwkaye/whiteout/raw/builds-arm64/Whiteout-Linux-ARM64.zip).

Each Windows zip has `test-checklist.md` and `ableton-setup.md`. The measured results from each build are in `test-results-windows.md` and `test-results-arm64.md`.

## Footswitches

Defaults: momentary CC 20, 21, 22, 23 on channel 16 for A to D, expression on CC 11. Read straight from the footswitch's USB cable on any channel. Learn remaps anything on the PEDAL page.

| Footswitch | Tap | Hold |
| --- | --- | --- |
| A | On or off (when you let go) | Silence while it's down |
| B | The wall in, or out again | The wall only while it's down |
| C | Wash on or off | Next wash |
| D | Freeze the wash, tap to let go | |
| A+B | Next preset | |
| C+D | | 1 s: Keeper |
| Expression | Climb | |

B rises and falls at the Rise and Fall times on the DEEP page. If your foot is on the expression pedal as well, whichever is higher wins.

## Presets

First Frost, Slow Snowfall, Cathedral Collapse, Velvet Violence, Static Storm, Tremolo Tundra, Bass Blizzard, Dusty Drums, Witch Winter, Sleepy Snow, Backwards Blizzard, Frozen Forever.

A preset never moves Climb, so you can change sound in the middle of a build.

## Building

Everything builds through GitHub Actions on each push to `main`. Locally:

```
cmake -S . -B build
cmake --build build --config Release
build/Release/whiteout_render_test      # levels, aliasing, clicks, dead stop, freeze, runaway tails, CPU
```

`-DWHITEOUT_BUILD_SNAPSHOT=ON` also builds a tool that draws the panel to PNG files and checks every footswitch job. The DSP engine (`Source/engine`) is plain C++17 with no JUCE, so it builds for Windows x64 and Linux ARM64.

## Credits

Original code. The wall is voiced after the Reuss RF-01 Plasmatron, which combines a Danelectro Fab Tone and an op-amp Big Muff, and the wash after the Keeley Loomer. There's no public schematic of either pedal, so this is built from their manuals and what the circuits they're based on are known to do, not a copy of their insides. No brand names appear in the plugin. Font: Roboto Condensed (SIL Open Font Licence, `Resources/OFL.txt`).
