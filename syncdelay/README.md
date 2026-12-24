# sync delay

Clean repeats in time with the tempo that bounce left and right. An effect for the OP-1 Field: pick it in a sound's effect list (**shift + T3**) or the master's on the mixer.

![sync delay](../docs/screens/syncdelay.gif)

| Knob | What it does | When picked |
| --- | --- | --- |
| blue: time | 1/32, 1/16t, 1/16, 1/8t, 1/16., 1/8, 1/4t, 1/8., 1/4, 1/4., 1/2 of the tempo (t triplet, . dotted). A new time fades in over 12 ms, with no click and no pitch slide | 1/8. |
| ochre: feedback | 0 to 95 % | 45 |
| grey: spread | 0 repeats in the middle, 100 bounces all the way left and right | 100 |
| red: mix | 0 the sound untouched, 100 repeats only | 30 |

**T3** on its page switches it off: the repeats ring out and nothing new goes in.

The page: Clawd claps when a sound comes in, and each small Clawd hops when its repeat sounds. They stand as far apart as the time is long, dimmer by the feedback, left repeats above and right ones below.

Notes: the repeats are kept at 16 bits (the dry sound stays at full depth). 512 KiB of working memory a place, 2.97 s a side; a time longer than that (a half note under 41 bpm) is halved so it stays in time. Stands on the unit's `delay`: without the pack a sound saved with it plays dry. The CPU figure in `recipe.json` (55,000 cycles a block) is an estimate from the compiled code, not a measurement.
