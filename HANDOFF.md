# Versio firmware: handoff

State as of 2026-12-10. Use this to continue in a new chat. The repo holds three firmwares for the Noise Engineering Versio (Daisy Seed inside): **Rings + Silk** (current main firmware since 2026-12-05), **Beads** (a separate firmware, added 2026-12-10, needs the Daisy bootloader) and **Seraph** (earlier, below, kept and still builds). All are on branch `rings` (not merged to `main` yet; the user has not answered whether to merge).

# Rings for Versio (current)

## What it is
A port of Mutable Instruments Rings. Emilie Gillet's open-source Rings DSP (MIT) is copied **unchanged** into `RingsVersio/rings/` and `RingsVersio/stmlib/` (eurorack f4cfa76, stmlib d18def8; checked byte-identical when copied; `LICENSE-MUTABLE.txt` has the licence). New code: `panel.h` (all panel logic, no libDaisy, host-testable) and `main.cpp` (Versio I/O, LEDs). `wrap/*.cpp` include the `.cc` files because libDaisy's Makefile only compiles `.cpp`.

## Where things are
- Branch `rings` (not merged to `main` yet as of this note). CI builds both firmwares on every push; on `main` the release "latest" gets `Rings.bin` and `Seraph.bin`. On other branches the bins are an Actions artifact named `firmware`.
- Browser demo (playable panel, the firmware's own panel.h + Rings DSP compiled to WebAssembly with clang, no Emscripten; output matches the native build exactly): https://claude.ai/artifact/Gp675T5se9HzZDGn894oQU . Source in `RingsVersio/web/` (`build.sh` makes `index.html`). Extras on the page: clock into Tap, random-walk sequencer into CV 1, computer keyboard, presets, audio-in sources (drum loop, noise hits, bowed noise, user file). `test/demo.cpp` renders a scripted audio demo.
- Flash fit: 123,272 of 131,072 bytes at -O2. To fit, Rings' 20 KB sine table is computed into RAM at start-up (`wrap/resources.cpp` renames the flash copy so the linker drops it; values match Mutable's within 6e-8). -Os saves about 5 KB more if needed.

## Controls
- Knob 1 Frequency: 5 octaves from C1 (MIDI 24), goes into Rings' V/Oct path (`ps.note`, tonic fixed 24), so its CV is 1 V/oct assuming NE's 0-5 V CV span (`kSemitonesPerRange` 60 in panel.h). Knob 2 Structure (also chord, hysteresis as Rings), 3 Brightness, 4 Damping, 5 Position (smoothed with Rings' CV coefficients), 6 Model (12 steps: 6 Rings models, then Disastrous Peace fx 0-5), 7 Fine +/-1 semitone into `ps.fm`.
- Switch 1: Rings 1 voice / Rings 4 voices / **Silk** (2-voice Rings removed to make room, 2026-12-05). Silk (`silk.h`, new code) is a Helical-style engine the user asked for ("silky smooth, pleasant, like Helical"): 8 voices hard L/R alternating, each note a sine + up to 3 Chebyshev harmonics (Brightness) that ring down to a pure sine (bri x fade^3), smoothstep attack (Position: 2 ms to 2 s) x cubic fade to silence (Damping: 20 s to 0.15 s, centre about 1.7 s), Structure = 11 chords (single note first), Model knob = Space (Rings reverb, ensemble only in last quarter), clean gain-riding limiter (Rings' soft clip added a -49 dB 3rd harmonic). Same strum sources as Rings via the Exciter switch. Switch 2 exciter: left Audio (In L+R, Rings noise gate, onset strum), centre Gate (internal exciter, Tap strums only), right Note (internal exciter, strum also on pitch change > 0.4 st). Tap button or Tap jack rising edge always strums.
- Out L = ODD, Out R = EVEN. `kMonoSum` in main.cpp for mono patching. `kOutTrim` 0.8. Block size 24.
- LEDs: 1 level, 2 polyphony (green/yellow/red), 3 model colour (bonus models pulse, Disastrous Peace pink-violet), 4 strum flash + blue input level in Audio mode. `RINGS_CPU_METER` shows CPU on LED 4.
- Why: Versio cannot detect patched jacks (Rings' normalisation probe) and has no attenuverters, so exciter source is a switch and Frequency doubles as V/Oct.

## Tested (`RingsVersio/test/run.sh`, 465 checks, plain and ASan/UBSan, also runs in CI)
Silk (10 checks): pure sine <-120 dB harmonics, hard pan alternating, ring-down -8 to -22 dB 2nd harmonic, true silence, no clicks at 12 strums/s, Space adds tail. Sine table matches; all 108 model x polyphony x exciter combos sound, no NaN, peak <= 0.95; pitch within 1-4 cents up to 370 Hz per volt step (Structure 0.25, harmonic) and Fine = +100 cents; silence without strum; noise floor stays silent in Audio mode; 6 hits = 6 strums; Note mode strums on pitch changes, Gate mode does not; Model knob has no flutter; polyphony and chord mapping; 3 minutes random input incl. NaN knobs and 1e30 audio. Host CPU: modal x4 about 7% of real time on x86.

## Not verified
Nothing tested on the module yet: sound, CPU load (should be fine, H7 at 480 MHz vs Rings' 168 MHz F4), 1 V/oct accuracy (no calibration routine), input/output levels.

# Beads for Versio (separate firmware, `BeadsVersio/`)

## Why separate, why bootloader
User wanted Beads "on another switch position". Rings+Silk uses 127.7 of 128 KB internal flash and Beads+libDaisy is about 265 KB, so Beads needs the Daisy bootloader in any form. User chose a separate Beads firmware (2026-12-05), keeping Rings+Silk flashable as before. Makefile `APP_TYPE = BOOT_SRAM`: 265 KB of the 480 KB SRAM region, DTCM 111/128 KB, recording 768 KB in SDRAM (`DSY_SDRAM_BSS`, cleared at start-up). CI checks reset vector 0x24xxxxxx.

## Panel (user picked "randomness on switch 1")
Knobs: 1 Time, 2 Size, 3 Shape, 4 Pitch (60 semitones across, 1 V/oct, centre 0, snaps within 0.15 st), 5 Density (Beads law), 6 Feedback, 7 Mix (dry_wet = knob, reverb = (knob-0.5)*2*0.8 over the right half). SW1 randomness off/some/lots = attenuverter -0.3/-0.7 on Time/Size/Shape, -0.03/-0.15 on Pitch (pitch uses Beads' random walk). SW2 quality Hi-fi (MEDIA_DIGITAL 48k) / Vintage digital (32k) / Dirty tape; Clean tape left out. Tap: each press = one block of SEED_BUTTON_STATE_OFF then ON (rising edge = grain), otherwise LOCKED; hold 1 s toggles Freeze. Tap jack: GateFlags to Beads' seed input while a gate was seen in the last 5 s (divider/probability mode). 10 s of input silence (and Beads output quiet, as Beads does) starts Beads' wavetable synth (48 kHz); input returns to the processor. Only one input patched: copied to both sides. Codec rate changes (32k <-> 48k) happen in the main loop: StopAudio, SetAudioSampleRate, block = sr/4000, panel.Reconfigure, StartAudio; 0.25 s mute.
Beads files unchanged (checked byte-identical) except new `beads/drivers/codec.h` stand-in (frame type for gain_control). Beads declares `Synth::Reset()` but never defines it: the port calls `Synth::Init` instead. Host tests need `-include cstdio` (Beads prints under TEST).

## Tested (`BeadsVersio/test/run.sh`, 77 checks, plain and ASan/UBSan, also in CI)
All quality x randomness, dry/wet, freeze hold, synth after 10 s, frozen buffer blocks synth, Tap at centre density, mono input, pitch mapping, gate memory, reconfiguration count, 3 min random abuse. Output clamped at full scale like Beads (Beads' own peaks up to ~1.14).

## Not verified
Never run on hardware: the bootloader flashing steps on a Versio (README has them: flash.daisy.audio Advanced > Flash Bootloader Image, then flash Beads.bin in the 2.5 s grace period or hold the Daisy BOOT button), CPU (recording in SDRAM, Beads had it in internal RAM; `BEADS_CPU_METER`), silence threshold `kSilence` 0.003, levels. Flashing Rings.bin the normal way overwrites the bootloader.

# Seraph (earlier firmware)

## What it is
Drone and ambient firmware for a Noise Engineering Yester Versio (Daisy Seed inside), built from measurements of *Seraphim* by How To Disappear Completely. Twelve voices of two detuned copies, a dark low-pass, a sub sine, and an eight-line reverb. Since 2026-11-21 the panel and note logic copy the Sdkc Instruments Helical, because the earlier scheme "did not feel intuitive" and "took too long to react".

## Where things are
- Repo: https://github.com/carsonfaros-web/seraph-versio (public). `main` holds the firmware in `SeraphVersio/` (`main.cpp`, `seraph.h`, `Makefile`, `README.md`).
- Every push to `main` builds in GitHub Actions and replaces the release "latest" with `Seraph.bin`: https://github.com/carsonfaros-web/seraph-versio/releases/tag/latest
- Branch `timbre-experiment` holds parked work (Warp, Shift, Fold). It predates the Helical redesign and would need rework to merge.
- Faceplate guide: https://claude.ai/artifact/9jmgdG25f1zfGQgWac8J8i
- Browser simulator (JS port of the firmware, with test inputs and file input): https://claude.ai/artifact/Qv25mmCeNqTAQwkCEPuZYb
- Code walkthrough for learning (section by section): https://claude.ai/artifact/GRMrGomjkgjgDw4giVC9de
- Old manual doc https://claude.ai/artifact/KQTdxg8uDKuA618fGqri6H still describes the removed Setup pages: outdated.

## Controls (current main, Helical-style, one flat panel, no Setup pages)
- Knobs, all live and all take CV: 1 Root, 2 Scale (8 scales, dark to bright; major replaced major pentatonic), 3 Voices (1 to 12), 4 Rate (note length 0.12 to 48 s free; with a clock patched in, a 13-step multiple of the clock period, 1/4 to 32 times), 5 Glide (0.01 to 12 s), 6 Spread (root only to three octaves), 7 Wave (left = clean struck sine like the Helical recording, right = soft round triangle with up to 6 cents of shimmer and a touch of sub and air; no saw. Loudness levelled within 0.5 dB). Changed 2026-11-22 because the saw/dense-drone end ("album drone") was not liked.
- Switch 1 = Env (left soft, centre even, right pluck). Switch 2 = Space (left room, almost dry ~2 s, centre hall ~10 s, right vast ~30 s).
- Tap: short = new seed (every voice starts a new note), hold 0.8 s or more = Lock (voices repeat pitch and length; Scale and Spread still work). Clock in (Tap jack, changed 2026-11-22; before this each pulse started the next voice's note): pulses set the tempo. The period is measured between rising edges (edges under 10 ms apart ignored, gaps over 12 s rejected, smoothed 0.4 if within 0.6 to 1.6 times the current period, otherwise it jumps), a clock counts after 2 pulses, and it times out after max(2 s, 2.5 periods) back to free Rate. While clocked, Rate = period x {1/4,1/2,1,1.5,2,3,4,6,8,12,16,24,32} (knob steps with hysteresis), clamped 0.05 to 120 s. Pulses never start notes and note starts are not aligned to the clock; only the timescale follows it (a clock-aligned start would be a separate feature). Code: ClockEdge/ClockTimeout in main.cpp.
- Note logic: when a note ends, next pitch comes from the last note's length, next length from the new pitch (sqrt of pitch ratio). Same seed, same pattern. Rate is applied as a phase speed, so it works mid-note.
- LEDs: 1 level, 2 note activity, 3 scale colour, 4 events (white new seed, green flash on each clock pulse, faint green while a clock is followed, amber pulse while Locked).
- Engine is now 12 voices x 2 copies (was 6 x 4), every voice hard left or right, and each note starts at the Wave timbre and rings down to a pure sine ("strike"). This came from measuring the Helical "First play 1" mp3 (pure sines, instant attack, cubic-ish decay to silence, ~6 notes sounding, 2.8 notes/s, hard-panned, E major E2 to E5). Knob positions that approximate it are in the README.
- Audio in (In L/R) steers the drones, no knob: loudness (relative to the input's own peak) swells the voices down to 30%, brightness (share above ~800 Hz) moves timbre by up to +/-0.5 (sine toward triangle) and the filter by up to +/-0.15. Auto-engages above 0.004 peak (kInGate), holds 1.5 s, off in ~2.5 s. LED 4 glows violet. Code: InputAnalysis() and the block after the fixed values in main.cpp; kInAmount = 0 turns it off. Silent input = bit-identical to before.
- Removed on purpose: Setup pages, pick-up, audio input mix into the sound (P.inLevel stays 0), cluster/drift/wow/tune/width/level knobs (fixed at album values).

## Tested
PC build with ASan and UBSan: a scripted simulation of the Versio control logic (41 checks), note behaviour (16 checks: rate reacts at once, spread range, lock, scale change while locked, determinism, length follows pitch, no short loops, voices fade), loudness across the Wave knob (within ~1 dB), worst-case peak below the limiter, audio-input steering (silent input is bit-identical to before, noise floor ignored, NaN/inf/1e30/DC input safe, browser port within 0.3 dB of C++), random and extreme settings, out-of-range values, 30-minute runs, sample rates 32 to 192 kHz, block sizes 1 to 1024, 3 minutes of random knob, switch, tap and gate input, and the clock input (29 checks: tempo detection, jitter, tempo changes, glitch rejection, timeout, all 13 ratios, clamps, counter wrap; JS port matches). The cloud build compiles against the real libDaisy.

## Not verified
- Audio-input steering on hardware: input scaling vs kInGate, noise floor with nothing patched in.
- How the firmware sounds and behaves on a real Versio. Nobody has flashed the Helical-style build yet.
- Versio DFU entry method (check Noise Engineering's manual), real output voltage scaling, CPU load (`SERAPH_CPU_METER` 1 shows it on LED 4), which physical knob is "knob 1", switch directions, and whether the Tap jack reads as a gate (the clock feature depends on `hw.Gate()` seeing the pulses; if it does not, the whole feature is dead and the fallback is the free Rate knob).
- Flash with https://flash.daisy.audio/ (Chrome, File Upload tab). Power the case off and unplug the ribbon before connecting USB.
