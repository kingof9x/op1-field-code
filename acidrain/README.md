# acid rain

A TB-303 voice for the OP-1 Field, ported from
[Acid Rain](https://github.com/frankoooooooo/acid-rain) (OP-XY, commit `346a0de`) by frankoooooooo.
The sound is Robin Schmidt's [Open303](https://github.com/RobinSchmidt/Open303), in fixed point.

Pick it on a synth sound with **shift + T1**, then **acid rain**. Its sounds are in the sound browser,
in the folder **acid rain**, after the next restart: `rain`, `squelch` and `downpour`.

| Knob | Turn | Shift + turn |
| --- | --- | --- |
| blue | cutoff (220 Hz to 5.6 kHz) | accent: off, on, auto |
| ochre | reso | slide: off, on, auto |
| grey | env mod | pH: 7.0 is clean, turn down for acid |
| red | decay (0.2 to 2 s) | dew: how often it rains |

`auto` hands accents and slides to the rain, which listens only to when notes start, pH and dew.
Acid Rain's [README](https://github.com/frankoooooooo/acid-rain/blob/346a0de/README.md) explains the rain.

**Play it mono.** Its sounds set the play mode to mono with no portamento: Acid Rain slides by itself.
Accent, slide and the rain share one state across every sound that plays acid rain, so play it on one sound at a time.

The page is Clawd in the rain under a smiley umbrella. Each note makes it hop and sends a ring out over the water:
cutoff sets the rings' spacing, reso how many, decay how long they last. Dew thickens the rain, env mod slants it, and
an accented note strikes lightning.

![The acid rain page](../docs/screens/acidrain.png)

## How it is ported

`vendor/` is Acid Rain's DSP as it was made for the OP-XY, changed in one line (its one divide, done by shifts:
a pack links no division). It runs at the OP-XY's rate, 64 frames at 44.1 kHz a block, and
[`common/port.h`](../common/port.h) brings each block up to the OP-1's 128 frames at 88.2 kHz.

Licences: MIT. Acid Rain's [LICENSE](vendor/LICENSE) and Open303's notice ([NOTICE](vendor/NOTICE)).
