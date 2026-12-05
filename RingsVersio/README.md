# Rings for Noise Engineering Versio

An unofficial port of **Mutable Instruments Rings** to the Versio. The sound engine is Emilie Gillet's own open-source Rings code, copied unchanged: all six Rings models, plus the hidden *Disastrous Peace* string synth. Only the panel mapping is new (`panel.h`, `main.cpp`).

The Versio has no attenuverters and cannot sense which jacks are patched. Rings uses both, so two things work differently here: the exciter is chosen with a switch (Rings picks it from what is plugged in), and Frequency doubles as the V/Oct input.

## Panel

**Knobs** (each knob's CV is added to it: 0 to 5 V covers the whole range)

| Knob | Does |
|---|---|
| 1 Frequency | Pitch, 5 octaves from C1 (32.7 Hz). Its CV is **1 V/oct**. To play it from a sequencer, turn the knob fully left and patch pitch CV into it. A voice keeps the note it was strummed on, as on Rings. |
| 2 Structure | As on Rings. In the sympathetic-strings models and Disastrous Peace it also picks the chord (11 chords). |
| 3 Brightness | As on Rings. |
| 4 Damping | As on Rings. |
| 5 Position | As on Rings. |
| 6 Model | 12 steps, left to right: **modal**, **sympathetic strings**, **string**, then Rings' bonus models **FM voice**, **quantized sympathetic strings**, **string and reverb**, then **Disastrous Peace** with its six effects: formant, chorus, reverb, formant 2, ensemble, reverb 2. |
| 7 Fine | Fine tune, ±1 semitone. Centre is in tune, with a small dead zone. |

**Switches**

| Switch | Left | Centre | Right |
|---|---|---|---|
| 1 Polyphony | 1 voice | 2 voices | 4 voices |
| 2 Exciter | **Audio**: In L + In R excite the resonator. Loud hits in the input also strum (Rings' onset detector). | **Gate**: Rings' internal exciter. Strummed only by the Tap button or a gate on the Tap jack. | **Note**: internal exciter. It is strummed by Tap, and also by every new pitch on knob 1's CV, so a sequencer needs no gate. |

**Tap button and Tap jack:** strum. Works in every mode.

**Outputs:** Out L is Rings' ODD output and Out R is its EVEN output. With 2 or 4 voices, Rings sends alternate notes to each side, so use both outputs. If you only patch Out L, set `kMonoSum = true` in `main.cpp`. On Rings, plugging in only one output does this for you; the Versio cannot detect it.

## LEDs

| LED | Shows |
|---|---|
| 1 | Output level |
| 2 | Polyphony: green 1, yellow 2, red 4 (Rings' colours) |
| 3 | Model: green modal, yellow sympathetic, red string. The bonus models use the same colours but pulse. Disastrous Peace is pink to violet (solid for the first three effects, pulsing for the last three). |
| 4 | White flash on every strum. In Audio mode, a blue glow shows the input level. |

## Patch ideas

- **Classic Rings:** Exciter on Gate, a clock or gate into Tap, a sequencer's pitch into knob 1 (knob fully left).
- **No gate needed:** Exciter on Note, sequencer pitch into knob 1. Every new note plucks.
- **Resonate a drum loop:** Exciter on Audio, drums into In L. Each hit strums a new voice; try the sympathetic-strings model with 4 voices.
- **Chords:** Disastrous Peace (knob 6, right half), Structure picks the chord.

## Building

Every push builds in GitHub Actions. On `main`, the build puts `Rings.bin` (and `Seraph.bin`) on the release "latest". To build it yourself, run `make` here with libDaisy next to this folder (see the Makefile). Flash with https://flash.daisy.audio/ (Chrome, File Upload tab). As with Seraph, power the case off and unplug the ribbon before you connect USB.

## Verified on a computer (`test/run.sh`, 455 checks, also under address and undefined-behaviour sanitizers)

- All 108 combinations of model × polyphony × exciter make sound, with no NaN and a peak below full scale (worst 0.95).
- Pitch: each 0.2 of knob 1 (1 V) is one octave, within 1 to 4 cents up to 370 Hz. Fine fully right gives +100 cents.
- Gate mode with no strum is silent. Audio mode with only a noise floor stays silent (Rings' noise gate). Six drum-like hits give six strums.
- Note mode strums on every pitch change and Gate mode does not. The Model knob does not flutter on a step edge.
- Three minutes of random knobs (including values outside 0 to 1, and NaN), switches, strums and wild input (full-scale noise, DC, 1e30) give no NaN and stay under full scale.
- Every Rings file in `rings/` and `stmlib/` is byte-identical to Mutable's repository.

## Not verified yet (needs the module)

- How it sounds and responds on the Versio, and CPU load (Rings ran on a 168 MHz chip, the Versio's Daisy runs at 480 MHz, so it should fit easily). Set `RINGS_CPU_METER` to 1 in `main.cpp` to show the load on LED 4.
- 1 V/oct accuracy depends on the Versio's CV input really spanning 0 to 5 V (Noise Engineering's spec). If octaves come out wide or narrow, change `kSemitonesPerRange` in `panel.h`. There is no calibration routine.
- Input and output levels. `kOutTrim` in `main.cpp` sets the output level.

## Licence

`rings/` and `stmlib/` are Mutable Instruments code under the MIT licence (see `LICENSE-MUTABLE.txt`). This is an unofficial port, not made or supported by Mutable Instruments or Noise Engineering.
