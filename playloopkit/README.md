# playloop kit

A drum kit for the OP-1 Field, made as an [open-field](https://github.com/LaP0573/open-field) pack. It adds
**`playloop kit`** to the drum engine list. The 24 keys are four types of six sounds: kicks, snares, hats and
percussion, in the style of [PlayLoop FM](https://github.com/PerplexOn/playloop-fm)'s drum voices.

Every sound is **made by the pack while you play**: oscillators, noise, filters, envelopes and drive. There are no
samples in it. It was written for this pack using PlayLoop's idea of a drum voice; none of PlayLoop's code is in it.

It is the first of three PlayLoop modules. Each one works on its own with the OP-1 Field's other kits, synths and
sequencers. The other two (a sequencer and a punch-in effect) are still to come.

> **Status: not tried on a real OP-1 Field yet.** It builds with open-field's tools, and a test on a computer checks
> every key (see [What has been checked](#what-has-been-checked)).

## What you need

- An OP-1 Field on OS 1.7.3 with open-field installed, on a base new enough for a drum engine's own values
  (base 65 or later).
- `playloopkit.pack`, from this repository's [Actions](https://github.com/kingof9x/op1-field-code/actions) page.

## How to use it

1. Go to drum mode on a drum sound that uses the **drum sampler** (any kit works).
2. Hold **shift** and press **T1** to open the drum engine list, and pick **`playloop kit`**.
3. Play the keys. The kit underneath stays saved with the sound, but you won't hear it while `playloop kit` is picked.

The sound's level, effect (T3), LFO (T4), the sequencers and MIDI all work as they do with the drum sampler.

## The 24 keys

Keys are counted from the lowest (1) to the highest (24).

| Keys | Type | Sounds, in order |
| --- | --- | --- |
| 1–6 | Kicks | kick, long kick, zap kick, sub kick, punch kick, dirty kick |
| 7–12 | Snares | snare, clap, rim, dirty snare, tight snare, noise snare |
| 13–18 | Hats | closed hat, open hat, shaker, ride, pedal hat, crash |
| 19–24 | Percussion | cowbell, conga, zap, clave, tom, wood block |

**Hat choke.** A closed hat or pedal hat (keys 13 and 17) stops the open hat (key 14) on the same drum sound.

**Velocity is the accent.** Play harder (or with higher MIDI velocity) and the sound gets louder and brighter.

## Shaping each key

Each key keeps its own drum sampler settings. `playloop kit` uses them like this:

| Drum sampler setting | In `playloop kit` | What it changes |
| --- | --- | --- |
| pitch | **tune** | Higher or lower, up to 2 octaves each way |
| fade | **snap** | Above its middle, more of the attack: kicks, rim, cowbell the click; snares, clap, toms the noise; hats the metal or the hiss. At or below the middle, the designed sound |
| gain | gain | Volume of that key |
| pan | pan | Left or right |

**Start and end change nothing.** On the unit they are where each key's slice of the kit's sample starts and ends,
so every key of a real kit would have them somewhere different. The kit leaves them alone, and any kit underneath
gives the designed sounds.

Each key also keeps two settings of its own, saved with the sound:

| Setting | How to change it | What it does |
| --- | --- | --- |
| **crush** | On the T1 page, hold **shift** and turn the **blue** knob | Fewer bits and a lower sample rate, for a crunchier sound. 0 is off, 100 the crunchiest |
| **decay** | On the T1 page, hold **shift** and turn the **ochre** knob | How long the sound rings. 50 is the designed sound, 0 the shortest, 100 the longest |

Both change the key you struck last. Each click of the knob moves the value by 2. The sound's own LFO (T4) can
also move any key's crush.

## The T1 page

The kit as a grid: one column per type, the sound you struck last lit up, and its tune, decay and snap along the
bottom in the knobs' colours. Hold shift to see its crush and decay instead.

## Without the pack

A sound saved with `playloop kit` keeps its kit. Without this pack, or on an OP-1 Field without open-field, it plays
that kit. Put the pack back and `playloop kit` returns, with each key's crush and decay.

## What has been checked

| Check | Result |
| --- | --- |
| Builds with open-field's pack tool and its pinned compiler | Yes: `playloopkit.pack`, about 11 KB |
| The sound code makes no calls | Yes (checked in the compiled code by `tools/estimate_cycles.py`) |
| Computer test, every key | Every key makes sound, stays under full scale, has no DC offset, fades out on its own (longest: crash, about 2.2 s), and plays quieter when struck softly |
| Computer test, settings | Tune, decay, pan, snap and crush do what they say; a sliced kit's start, end and fade 0 leave every key as designed; crush 0 leaves the sound untouched; closed hats cut the open hat; shift and the blue knob on the page set crush |
| On a real OP-1 Field | **Not tested** |

The test also writes two WAV files to listen to: `playloopkit_tour.wav` (every key in turn) and
`playloopkit_beat.wav` (a short beat). GitHub Actions saves them, with pictures of the T1 page, as
**test-sounds-and-screens**.

**Processing cost.** The pack declares **40,000** cycles per voice, the most a drum engine may declare. A cautious
count from the compiled code gives about 37,000, and a likelier worst case is about 30,000. Only the device can say:
open-field writes the real figure to its log about every 17 seconds while the engine plays
(`drum voices: 'playloop kit' this period: ...`).

## Files

| File | What it is |
| --- | --- |
| `recipe.json` | The pack's description for open-field's tool: the engine, its cost, memory and the 48 saved values (crush and decay for each key) |
| `playloopkit.cpp` | The engine: the 24 sounds, crush and drive, and the T1 page |
| `playloopkit_tables.h` | Envelope and filter lookup tables, made by `tools/gen_tables.py` |
| `tools/estimate_cycles.py` | The processing cost estimate, from the compiled code |
| `tests/test_playloopkit.cpp` | The computer test, the kit tour and the demo beat |
| `NOTICE` | Licence and credits |
