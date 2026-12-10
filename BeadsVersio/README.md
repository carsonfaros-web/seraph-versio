# Beads for Noise Engineering Versio

An unofficial port of **Mutable Instruments Beads** (granular texture synthesizer) to the Versio. The sound engine is Emilie Gillet's own open-source Beads code, copied unchanged: the granular processor, the delay mode Beads switches into at long grain sizes, all its quality settings, its reverb, and its built-in wavetable synth. Only the panel mapping is new (`panel.h`, `main.cpp`).

This is a separate firmware from Rings + Silk. It needs the **Daisy bootloader** (see "Flashing"), because Beads plus libDaisy is about 265 KB and the Versio's internal flash holds 128 KB.

## Panel

**Knobs** (each knob's CV is added to it: 0 to 5 V covers the whole range)

| Knob | Does |
|---|---|
| 1 Time | Where in the recording grains are taken from: now (left) to about 4 s ago (right), as on Beads |
| 2 Size | Grain length. Fully right, Beads turns into its delay mode, as on the real module. |
| 3 Shape | Grain envelope: clicky square, smooth, reversed, and so on, as on Beads |
| 4 Pitch | Transposition, ±30 semitones. The CV is **1 V/oct**. The centre is no change, and the knob settles exactly on semitones. |
| 5 Density | Grains per second. Centre: none (only Tap and gates make grains). Right: random grains, more and more. Left: regular grains, faster and faster. This is Beads' own law. |
| 6 Feedback | Output fed back into the recording |
| 7 Mix | Dry (left) to wet (right). The reverb comes in over the right half and is at its biggest fully right. |

**Switches**

| Switch | Left | Centre | Right |
|---|---|---|---|
| 1 Randomness | Off | Some | Lots |
| 2 Quality | Hi-fi (48 kHz) | Vintage digital (32 kHz, Clouds-like) | Dirty tape (saturated, lo-fi) |

Randomness is Beads' own randomness (its attenuverters turned left): each grain picks its own Time, Size and Shape around the knob setting, and Pitch wanders slowly around the knob setting (by up to about ¾ semitone at "some" and 3½ at "lots").

**Tap button:** every press plays a grain at once, and grains keep coming at the Density rate while you hold it (as on Beads' SEED button). With Density at the centre, Tap alone plays the grains. **Hold for 1 second: Freeze** on or off. Frozen, Beads stops recording and keeps playing what it has.
**Tap jack:** gates make grains, like Beads' SEED input. While gates arrive (and for 5 s after the last), Density works as Beads' divider and probability control: left of centre divides the gates (1 to 16), right of centre plays each gate with a growing probability, and the centre plays none.

**Inputs:** In L and In R. With only In L patched, it feeds both sides. Beads' automatic input gain is on.
**With nothing coming in for 10 seconds, Beads' own wavetable synth plays,** as on the real module. Feedback picks the wavetable bank, and the other knobs work as usual. Any input brings the granular processor back. A frozen buffer or a long tail that is still sounding does not count as silence.

## LEDs

| LED | Shows |
|---|---|
| 1 | Output level |
| 2 | Quality, in Beads' colours: Hi-fi white, Vintage teal, Dirty tape magenta |
| 3 | Icy white when frozen; a slow violet pulse in synth mode; otherwise randomness (off, dim amber, bright amber) |
| 4 | White flash on Tap and on gates; green glow while gates are coming in; blue for the input level |

## Differences from a real Beads

- There are no attenuverters. Randomness is one switch for all four parameters, and Beads' smooth random-walk modulation (attenuverters turned right) is not used.
- Beads' SEED button has a locked and an unlocked state; here Tap always adds grains to what Density is doing, and the centre of Density is the manual-only setting.
- Pitch is ±30 semitones at 1 V/oct. Beads' pitch knob snaps to musical intervals; this one settles on semitones.
- Clean tape (one of Beads' four qualities) is not on the switch.
- The Versio cannot sense which jacks are patched. "Nothing patched" is worked out from silence, and "Tap jack patched" from gates arriving.
- No assignable CV input, no manual input gain, and Freeze is not saved through power-off.

## Flashing (Daisy bootloader)

This firmware runs from the Daisy bootloader. The bootloader sits in the internal flash and loads `Beads.bin` from the Versio's 8 MB external flash into RAM at power-up. I have not done this on a Versio myself, so go carefully, and you can always go back to Noise Engineering's firmware with their updater.

1. **Install the bootloader (once).** Put the Versio's Daisy in DFU mode the same way you did to flash Rings or Seraph. At https://flash.daisy.audio/ (Chrome), click Connect, then under Advanced choose **Flash Bootloader Image**.
2. **Flash Beads.** Power-cycle the Versio with USB connected. For 2.5 seconds after start-up the bootloader waits for a program, and the Daisy's LED pulses. Pressing the Daisy's BOOT button during that time keeps it waiting indefinitely (it confirms with a few quick blinks). While it waits, flash `Beads.bin` from the web programmer's File Upload tab.
3. Power-cycle. After the 2.5 s wait, Beads starts.

**Going back to Rings + Silk:** flash `Rings.bin` the normal way (built-in DFU mode). That replaces the bootloader in the internal flash. To return to Beads, do step 1 again; `Beads.bin` is still in the external flash, so step 2 is only needed if it was overwritten.

## Building

Every push builds in GitHub Actions; on `main` the build puts `Beads.bin` on the release "latest", next to `Rings.bin`. To build it yourself, run `make` here with libDaisy next to this folder. The Makefile sets `APP_TYPE = BOOT_SRAM`. Memory: 265 KB of program in the 480 KB SRAM region, 111 KB of the 128 KB DTCM, and the 768 KB recording in SDRAM.

## Verified on a computer (`test/run.sh`, 77 checks, also under address and undefined-behaviour sanitizers)

- Every quality × randomness setting makes sound with no NaN, at the right sample rate (32 kHz for Vintage, 48 kHz for the others).
- Mix fully left is exactly the input (correlation 1.000); fully right is the grains (0.095).
- With Density at the centre there are no grains without Tap, and a tap every 0.5 s plays them.
- Holding Tap for 1 s freezes; the frozen buffer keeps playing after the input stops; a second hold unfreezes; a short tap does not freeze.
- 10 s of silence starts the synth (it sounds; before 10 s it is silent); input brings the processor back at the right rate; a frozen buffer playing on its own does not start the synth.
- Only In L patched still reaches both outputs. Pitch: centre 0, 1 V = 12 semitones, settles on semitones.
- Gates on the Tap jack are recognised and forgotten 5 s after the last one.
- Quality changes reconfigure exactly when needed (4 times for 4 real changes).
- Three minutes of random knobs (including NaN and out-of-range), switches, taps, gates and wild input (noise, DC, 1e30, NaN, infinity) give no NaN and stay under full scale. Like the real Beads, the output is clamped to full scale; Beads' own peaks reach about 1.14 in loud settings.
- Every Mutable file in `beads/` and `stmlib/` is byte-identical to Mutable's repository, except `beads/drivers/codec.h`, which is a stand-in for the hardware driver header.
- The cloud build compiles against the real libDaisy and checks that the binary is linked to run from SRAM.

## Not verified yet (needs the module)

- The bootloader steps on a Versio, CPU load (Beads ran on a 480 MHz H7 like the Daisy, but its recording was in internal RAM and here it is in SDRAM; set `BEADS_CPU_METER` to 1 in `main.cpp` to see the load on LED 4), the silence threshold against the real input noise floor (`kSilence` in `panel.h`), the sound of the 32 kHz switch-over, and input/output levels (`kOutTrim` in `main.cpp`).

## Licence

`beads/` and `stmlib/` are Mutable Instruments code under the MIT licence (see `LICENSE-MUTABLE.txt`). This is an unofficial port, not made or supported by Mutable Instruments or Noise Engineering.
