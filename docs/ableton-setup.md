# Setting up Whiteout in Ableton

1. Unzip `Whiteout-Windows.zip` and copy `Whiteout.vst3` to `C:\Program Files\Common Files\VST3`.
2. In Ableton, Settings, Plug-Ins: turn on VST3 and press Rescan.
3. Put Whiteout on a guitar, bass, synth or drum track and pick the matching INPUT. It has its own reverb, so it usually goes last.
4. Set the track's monitoring to In and play.

## Footswitches and expression

Whiteout reads your footswitch straight from its USB cable, so there's no MIDI track to set up.

1. Plug the footswitch in by USB.
2. In Ableton, Settings, Tempo and MIDI: find the footswitch under Input Ports and turn Track, Sync and Remote off. Windows only lets one program read a MIDI device at a time.
3. Open Whiteout. The strip says FOOTSWITCHES READY, and the PEDAL page shows a green dot next to FOOTSWITCHES.
4. On the PEDAL page, click EXPRESSION and choose Calibrate heel and toe, then rock the pedal heel to toe within six seconds. This also fixes a pedal that reads backwards. Calibration is shared with your other Flip Fella plugins.

The defaults are CC 20 to 23 for A to D and CC 11 for expression, the same as the rest of the family. If your footswitch sends something else, press LEARN on each card on the PEDAL page and tap the switch.

### If another plugin needs the footswitch through Ableton

If you keep Track on for the footswitch in Ableton (for example to drive another plugin from a MIDI track), Whiteout can't read it directly. On the PEDAL page, click FOOTSWITCHES and choose Only from a MIDI track in Ableton, then send a MIDI track with the footswitch as input to Whiteout's track.

## Kevin's setup

Chocolate Plus in CubeSuite Custom mode, A to D on CC 20 to 23, the expression jack on CC 11, switch on U for USB MIDI. It always sends on channel 1, which doesn't matter when it's read directly. The EX-P needs a 3.5 mm to 6.35 mm TRS adapter and reads backwards until you calibrate.
