# tape echo

A tape echo in time with the tempo. An effect for the OP-1 Field: pick it in a sound's effect list (**shift + T3**) or the master's on the mixer.

![tape echo](../docs/screens/tapeecho.gif)

| Knob | What it does | When picked |
| --- | --- | --- |
| blue: time | The same eleven note lengths as sync delay. A new time is slid to, as a tape machine changes speed: the repeats bend in pitch on the way | 1/8. |
| ochre: feedback | 0 to 98 %. The loop soft-clips, so a lot of it thickens instead of clipping | 55 |
| grey: tone | What each trip round the loop does: 0 dark (the top goes), 50 open, 100 thin (the bottom goes) | 35 |
| red: mix | 0 the sound untouched, 100 echo only | 35 |

The tape's speed wanders a little by itself (wow and flutter). **T3** on its page switches it off: the repeats ring out.

The page: Clawd in headphones at a tape machine. Each sound is a mark on the tape at the record head; it reaches the play head when its repeat sounds. The loop is as long as the time, and tone colours the tape.

How it differs from sync delay: one echo in the middle instead of left and right, repeats that change colour, pitch slides on a time change, and a loop that saturates. Feedback stops at 98 %, so it cannot run away.

Notes: 256 KiB of working memory a place (2.97 s). The CPU figure in `recipe.json` (45,000 cycles a block) is an estimate.
