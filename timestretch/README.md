# timestretch

Plays a piece of your tape as a synth sound, two ways: **repitch** like a tape (faster is higher), or
**timestretch**, where the clip keeps to the project's tempo and the keys set its pitch on their own.

Pick it on a synth sound with **shift + T1**, then **timestretch**. Its sounds are in the sound browser, in the folder
**timestretch**, after the next restart: `tape` (repitch), `stretch` (timestretch) and `reverse` (repitch, reversed, once).

## Loading a clip

1. In tape mode, mark a piece of tape and **lift** it, as you would for the stock sampler.
2. Go to the synth sound playing timestretch, open its page (T1), and press **drop**.
3. The clip's outline appears. Middle C plays it at its own pitch.

The clip is saved with the sound, as the stock sampler's is, and comes back about 4 seconds after a restart.
Mono and stereo sounds both work (a stereo clip plays as mono). Up to 12 s (mono) or 6 s (stereo).

| Knob | Turn | Shift + turn |
| --- | --- | --- |
| blue | start marker | play: loop / once |
| ochre | end marker | reverse: off / on |
| grey | pitch, -24 to +24 semitones | mode: repitch / timestretch |
| red | tempo: the clip's own tempo, 40 to 240 bpm | volume |

**Tempo** is the tempo the clip was played at. When the project runs at another tempo the clip is played to fit it:
in repitch mode it speeds up or slows down like a tape, in timestretch mode only its timing changes. Set it to the
project's tempo to hear the clip as it was.

The page draws the clip itself: each of 432 columns runs from the lowest to the highest of every frame in its span, so
no peak is missed. A long clip's outline fills in over a second or so after a drop. The start marker is blue, the end
marker ochre and the playhead red. Clawd holds the markers apart: it widens with the part in stretch, and in repitch it
is big for low pitches and small for high ones.

![The timestretch page](../docs/screens/timestretch.png)

## How it is made

Timestretch on the OP-XY ([etcetc000/open-xy-core-machines](https://github.com/etcetc000/open-xy-core-machines/tree/2751a69b03737b423009ea466126c4aab8d6345a/machines/timestretch))
is a drum sampler machine built on the OP-XY's sample engine, which the OP-1 Field does not have, so it is not
copied file for file. This engine plays the synth sound's own sample buffer through open-field's sample drop
(base 39) and keeps Timestretch's splice: two playheads, one keeping time and one reading at the pitch, joined by
a 40 ms smoothstep crossfade whenever they drift more than 40 ms apart, the incoming grain seated half a fade on
the far side of the time clock (`stretch.h`, after [Capicola](https://github.com/heavylight-industries/capicola)).
Timestretch's keyframe analysis, which picks where a splice lands, is not carried over: a splice here starts as
soon as the drift passes the budget. Expect a little graininess on sustained notes when stretching far.

Licence: AGPL-3.0-only, as Timestretch's stretch code and Capicola are ([vendor/LICENSE](vendor/LICENSE)).
