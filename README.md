# op1-field-code

Four synth engines for the OP-1 Field, made as [open-field](https://github.com/LaP0573/open-field) packs. Each one
shows up in the synth engine list (**shift + T1** on a synth sound), beside the unit's own engines.

| Folder | Engine | What it is |
| --- | --- | --- |
| [acidrain](acidrain) | acid rain | A TB-303 voice (Open303, from Acid Rain for the OP-XY), with accent and slide. Its page is Clawd in the rain under a smiley umbrella |
| [blot](blot) | blot | The original OP-1's acid engine, from its released source, with its filter and waveshaper |
| [macroosc](macroosc) | macro osc | Mutable Instruments Braids' 47 models (Macro Osc for the OP-XY), with FM, bits, rate and drift |
| [timestretch](timestretch) | timestretch | Plays a clip lifted from the tape: like a tape, or timestretched to the project tempo |

Each folder's README lists its knobs and where it came from.

## Effects

Three effects in time with the tempo, in the unit's effect lists (**shift + T3** on a sound, or the master's on the mixer):

| Folder | Effect | What it is |
| --- | --- | --- |
| [syncdelay](syncdelay) | sync delay | Clean repeats that bounce left and right |
| [tapeecho](tapeecho) | tape echo | A tape echo: repeats that darken, pitch slides, a little wobble |
| [spew](spew) | spew | A glitch delay that jumps on every step to a metallic ring or a stutter |

Their sound code is `common/fxcore.h`, shared with the original OP-1 and OP-XY builds in
[op-1-synths-by-claude](https://github.com/kingof9x/op-1-synths-by-claude). Not yet run on a unit.

**Made for OS 1.7.3 with open-field installed.** open-field changes how the unit's firmware runs. It can stop the
unit from starting and void its warranty: use it at your own risk, and keep the
[open-field](https://github.com/LaP0573/open-field) instructions for getting back to stock at hand. Timestretch needs
an open-field base new enough to drop samples (base 39 or later); the other three run on the base that brings synth
engines.

## Installing

1. Open this repository's [Actions](https://github.com/kingof9x/op1-field-code/actions) page, open the latest green
   run, and download **op1-field-synth-packs** at the bottom. Unzip it: four `.pack` files.
2. Connect the OP-1 Field and open the open-field install page, https://lap0573.github.io/open-field/.
3. Add each `.pack` with **+**, then install as the page says.
4. Restart the unit. On a synth sound press **shift + T1**: the four engines are in the list. Their sounds are in the
   sound browser, each in a folder named after its engine.

## Checking them on the unit

The engines' CPU budgets are estimates until measured on a unit. open-field writes each engine's peak cycles per
block to its log (`engine: '<name>' this period: ...`). Save the log (see open-field's docs on logs) after playing
six-note chords on each engine, and compare the peaks with the `cycles` in each `recipe.json` (30000 each).

## Building

GitHub Actions builds the packs on every push ([.github/workflows/build.yml](.github/workflows/build.yml)): on
Windows, with the Blackfin toolchain open-xy fetches, against the open-field and open-xy commits pinned in
[open-field.json](open-field.json). A second job builds each engine's test for a PC, plays notes through it and
renders its page; it uploads the WAVs and pictures as **test-sounds-and-screens**.

On a Windows or macOS machine with Python 3 and git:

```
python build.py fetch      # open-field, open-xy and the toolchain, at the pinned commits
python build.py build      # out/<engine>.pack
python build.py test       # PC tests (Linux or macOS, g++ with -m32): out/test
```

`common/` holds what the engines share: the OP-XY SDK headers the ported engines use, the 44.1 to 88.2 kHz
upsampler (`port.h`), the page's drawing helpers (`screen.h`, and `clawd.h` for Clawd and the scenery) and the PC stand-ins for the tests.

## Licences

Each engine keeps its source's licence: acid rain and macro osc MIT, blot GPL-3.0-or-later (with the OP-1 firmware
permission in [blot/vendor/LICENSE](blot/vendor/LICENSE)), timestretch AGPL-3.0-only. `common/opxy` is the OP-XY SDK's,
MIT. The build script, workflow and the rest of `common/` have no licence chosen yet.
