# Whiteout foot control plan

Whiteout copies `PedalControl` (with `DirectMidiInput`) and `Keeper` from Quack. One addition to `PedalControl`, which the other plugins can take up unchanged: `FootswitchLogic::holdSeconds` sets the hold time per switch. A is 0.2 s here (0.45 s elsewhere), so the dead stop lands on time.

| Event | What happens | When |
| --- | --- | --- |
| A tap | Bypass on or off. The wash rings on | On release |
| A held | Silence, tails cleared | 0.2 s after the press, then about 5 ms |
| B tap | The wall latches in, or drops out | On the press |
| B held | The wall is in until you let go | On the press and release |
| C tap | Wash on or off | On release |
| C held | Next wash | 0.45 s |
| D | Freeze or let go | On the press |
| A+B | Next preset (B's press is taken back) | On the second press |
| C+D held 1 s | Keeper (D's press is taken back) | 1 s |

B+C is switched off, so B then C quickly is two jobs.

Expression (CC 11) is Climb, on the audio thread, gliding between MIDI steps over the gap they arrived in (2 to 30 ms), then the shared smoothing setting. The last 2% at each end snaps to exactly heel or toe. The Climb parameter follows, so the panel, the phone and a saved set agree. B's rise and the pedal don't fight: the higher one wins.
