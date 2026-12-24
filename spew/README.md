# spew

A glitch delay that jumps on the beat, after the punch-in effect of the same name in the ACD-TRP app. An effect for the OP-1 Field: pick it in a sound's effect list (**shift + T3**) or the master's on the mixer.

![spew](../docs/screens/spew.gif)

A short feedback delay, its two sides feeding each other, soft-clipped inside the loop. On every step its time jumps, with no fade, to one drawn at random: a few milliseconds (a metallic ring) or a 32nd or 16th note (a stutter in time).

| Knob | What it does | When picked |
| --- | --- | --- |
| blue: chaos | How often a step draws a ring instead of a stutter (20 to 80 %), and the ring's pitch | 50 |
| ochre: feedback | 0.45 to 0.88 round the loop | 55 |
| grey: rate | The step: 1/8, 1/16 or 1/32 | 1/16 |
| red: mix | 0 the sound untouched. At 100 the dry sound ducks to 58 % and the effect comes in at 85 %, as in the app | 100 |

**T3** on its page is the punch-in. On: the input opens over 18 ms and a step falls at once. Off: the input closes over 65 ms, the feedback drops to 0.42, the dry sound is whole again and the loop rings out.

## What changed from the app

- **Stutters stay on the beat.** In the app, chaos scaled the 1/32 and 1/16 lengths too, which took them off the grid. Here chaos only moves the ring's pitch and how often a ring is drawn.
- **Rate is new**: the step can be an eighth or a thirty-second as well as a sixteenth.
- **The key latches.** The app's button is held; an effect here is switched on and off.
- **Steps count from the switch-on.** The unit tells an effect the tempo but not where the beat is. Switch it on on the beat and it stays there.
- **Dropped**: the app's 1.2 s tail limit and buffer clear. The tail dies by itself (the test checks silence within 4 s from the worst case).
- Kept as described: the five delay times, the soft clip in the loop, the two sides feeding each other, the envelope times, the feedback range and the release.

Notes: 128 KiB of working memory a place. The CPU figure in `recipe.json` (55,000 cycles a block) is an estimate.
