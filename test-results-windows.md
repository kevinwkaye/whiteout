# Whiteout engine results

| Check | Measured | Result |
| --- | --- | --- |
| Heel, wash off: your sound untouched, 6 samples later | biggest difference -240.0 dBFS | pass |
| Climb 0 to 100% in tenths, dB against clean | +0.0 +0.1 +1.4 +1.5 +2.6 +3.0 +4.5 +5.7 +8.4 +12.1 +12.5  | |
| Climb gets louder all the way | 12.5 dB from heel to toe | pass |
| Quiet and loud guitars get the same wall | +5.3, +5.7, +5.5 dB over clean | pass |
| Aliasing, grit flat out | worst -66.7 dB under the note | pass |
| Aliasing, fuzz flat out | worst -67.1 dB under the note | pass |
| Tone, grit | mids +2.4, treble +2.9, lows -1.8 dB against a plain clipper | pass |
| Tone, grit and fuzz | mids +1.9, treble +2.4, lows -1.1 dB against a plain clipper | pass |
| Tone, fuzz | mids +1.4, treble +5.3, lows -0.5 dB against a plain clipper | pass |
| Clean and distortion add up, 1 to 6 kHz | worst is 100% of a perfect sum | pass |
| Tone, with the wash | mids +2.7, treble +2.5 dB | pass |
| Full width is wide, and safe in mono | correlation 0.48, mono loses 1.3 dB | pass |
| Bass, low E stays solid at the wall | -0.1 dB at 41 Hz | pass |
| No click: bypass | sharpest corner 1.5 times the note's own | pass |
| No click: silence | sharpest corner 1.4 times the note's own | pass |
| No click: wash on and off | sharpest corner 1.5 times the note's own | pass |
| No click: wash mode | sharpest corner 1.8 times the note's own | pass |
| No click: freeze | sharpest corner 2.5 times the note's own | pass |
| No click: order | sharpest corner 1.0 times the note's own | pass |
| No click: low split | sharpest corner 1.9 times the note's own | pass |
| Dead stop | silent 4.9 ms after the press | pass |
| Nothing left over when you let go | -185 dBFS a second later | pass |
| B rises and falls on time | half way 0.50, top 1.00, back 0.00 | pass |
| Expression has no staircase | biggest step 0.0007, from MIDI steps of 0.031 | pass |
| Expression lands quickly | a stamp to the toe arrives in 44 ms | pass |
| Hall decay is what the knob says | 2.8 and 8.0 s | pass |
| Reverse swells after the note | -240 dB just after, -44 dB later | pass |
| Hall's Depth grows an octave | octave up is -65 dB, -147 with Depth off | pass |
| Freeze holds, Focus | -18.9 dB, then -20.1 dB 26 s later | pass |
| Freeze holds, Reverse | -18.7 dB, then -19.7 dB 26 s later | pass |
| Freeze holds, Hall | -18.0 dB, then -18.8 dB 26 s later | pass |
| No runaway, one octave flat out | -10.5 dB playing, -50.8 dB 16 s after | pass |
| No runaway, two octaves flat out | -10.5 dB playing, -64.7 dB 16 s after | pass |
| The gate shuts on hiss at the wall | -97 dBFS between phrases | pass |
| Silence in, silence out | -240 dBFS | pass |

| Preset | Heel | Toe | Peak | Mono loss |
| --- | --- | --- | --- | --- |
| First Frost | +0.6 dB | +9.5 dB | 0.88 | 1.2 dB |
| Slow Snowfall | +0.3 dB | +9.0 dB | 0.87 | 0.9 dB |
| Cathedral Collapse | +1.1 dB | +9.3 dB | 0.88 | 2.1 dB |
| Velvet Violence | +0.2 dB | +9.3 dB | 0.87 | 1.1 dB |
| Static Storm | +0.0 dB | +10.1 dB | 0.88 | 0.9 dB |
| Tremolo Tundra | +0.6 dB | +9.0 dB | 0.88 | 1.6 dB |
| Bass Blizzard | +0.1 dB | +8.8 dB | 0.85 | 0.8 dB |
| Dusty Drums | -0.0 dB | +6.0 dB | 0.70 | 0.6 dB |
| Witch Winter | +0.5 dB | +11.3 dB | 0.82 | 2.1 dB |
| Sleepy Snow | -0.5 dB | +5.1 dB | 0.82 | 1.7 dB |
| Backwards Blizzard | -2.3 dB | +8.7 dB | 0.88 | 1.6 dB |
| Frozen Forever | +1.6 dB | +12.0 dB | 0.82 | 3.3 dB |

| Check | Measured | Result |
| --- | --- | --- |
| Presets: sane levels, no overs, mono safe | toe is +5.1 to +12.0 dB over clean | pass |
| Same at 44.1 kHz | +5.1 dB, +5.2 at 48 kHz | pass |
| Same at 96 kHz | +5.5 dB, +5.2 at 48 kHz | pass |

| CPU, percent of one core at 48 kHz | 64 samples | 128 samples |
| --- | --- | --- |
| Clean, wash on | 1.36% | 1.36% |
| Wall and wash, mono in | 2.79% | 2.80% |
| Wash into wall, Hall, all up | 4.15% | 4.15% |

| Check | Measured | Result |
| --- | --- | --- |
| CPU | worst 4.1% of a core | pass |
