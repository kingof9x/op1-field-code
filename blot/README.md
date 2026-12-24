# blot

A TB-303 style synth for the OP-1 Field, ported from **blot** by pcppcp, part of
[op1r](https://github.com/pcppcp/op1r) (custom firmware for the original OP-1;
source in [op1r-src](https://github.com/pcppcp/op1r-src/tree/main/synth_sdk/plugins/blot)).
A saw or square into the TB-303 ladder of Robin Schmidt's Open303, with a decaying filter envelope and accent.

Pick it on a synth sound with **shift + T1**, then **blot**. Its sounds are in the sound browser, in the folder
**blot**, after the next restart: `blot`, `squelch` and `square`.

| Knob | Turn | Shift + turn |
| --- | --- | --- |
| blue | cutoff (30 Hz to 15 kHz) | wave: saw to square |
| ochre | resonance | accent amount |
| grey | env mod (0 to 5 octaves) | drive (1x to 3x) |
| red | decay (40 to 640 ms) | (nothing) |

**Accent** is how hard you play: notes at velocity 100 and up sweep the filter further, decay faster and play louder.
**Slide** is the OP-1's own portamento. Its sounds use legato play mode with a short glide, so overlapping notes slide.

The page is Clawd painting an ink blot. Cutoff is the blot's size, resonance how far its arms reach, wave the shape of
the arms from saw to square, and drive how thick the ink is. The newest note's own filter envelope swells it, as far as
env mod lets it, and an accented note turns its heart red.

![The blot page](../docs/screens/blot.gif)

## How it is ported

blot ran at 88.2 kHz in blocks of 128 on the original OP-1, as an open-field engine does, so its sound code
([blot_dsp.h](blot_dsp.h)) is blot's own with the OP-1 hooks swapped for open-field's (marked "OP-1 Field port"):
the pitch and velocity come from the voice block, two divisions are done by shifts, and the C oscillator stands in for
blot's hand-written Blackfin pass. blot's smiley-face page comes later; this is the basic page.

Licence: **GPL-3.0-or-later with the OP-1 firmware permission**, as blot's ([LICENSE](vendor/LICENSE),
[NOTICE](vendor/NOTICE)). This folder is under that licence.
