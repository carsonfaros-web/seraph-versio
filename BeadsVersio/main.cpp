// Beads for Noise Engineering Versio.
//
// A port of Mutable Instruments Beads (granular texture synthesizer) to the Versio. The sound engine is Emilie
// Gillet's open-source Beads code (MIT licence), unchanged, in beads/ and stmlib/. This file and panel.h map it to
// the Versio panel. See README.md. Built for the Daisy bootloader (APP_TYPE = BOOT_SRAM): Beads plus libDaisy is
// too big for the 128 KB internal flash.
//
//   Knob 1 Time | 2 Size | 3 Shape | 4 Pitch (1 V/oct, centre = 0) | 5 Density | 6 Feedback |
//   7 Mix (dry to wet; reverb comes in over the right half). Every knob takes CV.
//   Switch 1  Randomness: off / some / lots
//   Switch 2  Quality: Hi-fi (48 kHz) / Vintage digital (32 kHz) / Dirty tape
//   Tap button: every press plays a grain (more while held); hold 1 s: Freeze on/off. Tap jack: gates seed grains.
//   With nothing coming into In L/R for 10 s, Beads' own wavetable synth plays, as on Beads.
#include "daisy_versio.h"
#include "panel.h"

using namespace daisy;

// ---- set to 1 to show CPU load on LED 4 (green low, red high) while you test ----
#define BEADS_CPU_METER 0
#if BEADS_CPU_METER
#include "util/CpuLoadMeter.h"
static CpuLoadMeter gMeter;
static volatile float gLedCpu = 0.f;
#endif

// ---- output trim: lower it if the module is too hot for your mixer ----
static const float kOutTrim = 0.8f;

static DaisyVersio hw;
static bv::Panel   gPanel;

// Beads' recording memory: 768 KB (4 s of stereo at 48 kHz), in the Versio's 64 MB SDRAM
static uint8_t DSY_SDRAM_BSS gBuf[3][256 * 1024];
// Beads' reverb memory, in fast internal RAM
static uint16_t gReverb[32768];

static volatile bool  gReconfigure = false;
static volatile float gLedPeak = 0.f, gLedIn = 0.f, gLedSeed = 0.f;
static volatile bool  gLedFrozen = false, gLedSynth = false, gLedGate = false;
static volatile int   gLedMedia = 3, gLedRandom = 0;

// The one place that reads a three-way switch: 0 left/up, 1 centre, 2 right/down (as in Rings and Seraph).
static int SwPos(Switch3& s)
{
    const int p = s.Read();
    if(p == Switch3::POS_UP)
        return 0;
    if(p == Switch3::POS_DOWN)
        return 2;
    return 1;
}

static void Audio(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
#if BEADS_CPU_METER
    gMeter.OnBlockStart();
#endif
    hw.ProcessAllControls();
    hw.tap.Debounce(); // libDaisy does not debounce the Tap button in ProcessAllControls()

    bv::PanelIn pin;
    for(int i = 0; i < 7; i++)
        pin.knob[i] = hw.GetKnobValue(i);
    pin.sw[0] = SwPos(hw.sw[DaisyVersio::SW_0]);
    pin.sw[1] = SwPos(hw.sw[DaisyVersio::SW_1]);
    pin.tap   = hw.tap.Pressed();
    pin.gate  = hw.Gate();

    float  peak = 0.f;
    size_t done = 0;
    while(done < size)
    {
        // one Beads block (sample rate / 4000 frames) at a time
        size_t n = (size_t)gPanel.block_size();
        if(n > size - done)
            n = size - done;
        gPanel.Update(pin);
        float ol[beads::kMaxCodecBlockSize], orr[beads::kMaxCodecBlockSize];
        gPanel.Process(in[0] + done, in[1] + done, ol, orr, n);
        for(size_t i = 0; i < n; i++)
        {
            const float l = ol[i] * kOutTrim, r = orr[i] * kOutTrim;
            out[0][done + i] = l;
            out[1][done + i] = r;
            const float m    = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
            peak             = m > peak ? m : peak;
        }
        done += n;
    }
    if(gPanel.needs_reconfigure())
        gReconfigure = true; // handled in the main loop: the codec must be stopped to change its rate

    gLedPeak   = gLedPeak * 0.97f > peak ? gLedPeak * 0.97f : peak;
    gLedIn     = gPanel.in_level();
    gLedSeed   = gPanel.seed_flash();
    gLedFrozen = gPanel.frozen();
    gLedSynth  = gPanel.synth_mode();
    gLedGate   = gPanel.gate_patched();
    gLedMedia  = gPanel.media();
    gLedRandom = gPanel.randomness();
#if BEADS_CPU_METER
    gMeter.OnBlockEnd();
    gLedCpu = gMeter.GetAvgCpuLoad();
#endif
}

// Stops audio, sets the codec to the rate the panel asks for (32 kHz for Vintage digital, else 48 kHz), and
// restarts it. Beads itself does the same when its quality changes.
static void Reconfigure()
{
    hw.StopAudio();
    const int sr = gPanel.desired_sample_rate();
    hw.SetAudioSampleRate(sr == 32000 ? SaiHandle::Config::SampleRate::SAI_32KHZ
                                      : SaiHandle::Config::SampleRate::SAI_48KHZ);
    hw.SetAudioBlockSize((size_t)(sr / bv::kBlockRate));
    gPanel.Reconfigure(sr);
#if BEADS_CPU_METER
    gMeter.Init(hw.seed.AudioSampleRate(), hw.AudioBlockSize());
#endif
    gReconfigure = false;
    hw.StartAudio(Audio);
}

int main(void)
{
    hw.Init(true); // full clock speed
    hw.SetAudioBlockSize(48000 / bv::kBlockRate);
    // SDRAM is not cleared at start-up: clear the recording memory so nothing old plays
    memset(gBuf, 0, sizeof(gBuf));
    memset(gReverb, 0, sizeof(gReverb));
    uint8_t* bufs[3] = {gBuf[0], gBuf[1], gBuf[2]};
    gPanel.Init(bufs, gReverb);
#if BEADS_CPU_METER
    gMeter.Init(hw.seed.AudioSampleRate(), hw.AudioBlockSize());
#endif
    hw.StartAdc();
    hw.StartAudio(Audio);

    // LED 2: quality, in Beads' own colours (Hi-fi white, Vintage teal, Dirty tape magenta)
    static const float kMediaCol[4][3] = {
        {0.50f, 0.00f, 0.19f}, // dirty tape
        {1.00f, 0.56f, 0.00f}, // clean tape (not on the panel)
        {0.00f, 1.00f, 0.75f}, // vintage digital
        {0.75f, 0.75f, 0.82f}, // hi-fi
    };
    uint32_t t = 0;
    while(1)
    {
        if(gReconfigure)
            Reconfigure();
        hw.DelayMs(5);
        t += 5;
        const float slow = 0.5f + 0.5f * sinf((float)t * 0.003f);

        // LED 1: output level
        const float p = gLedPeak;
        hw.SetLed(DaisyVersio::LED_0, p * 0.6f, p * 0.6f, 0.08f + 0.9f * p);
        // LED 2: quality colour
        const int m = gLedMedia < 0 ? 0 : (gLedMedia > 3 ? 3 : gLedMedia);
        hw.SetLed(DaisyVersio::LED_1, kMediaCol[m][0] * 0.5f, kMediaCol[m][1] * 0.5f, kMediaCol[m][2] * 0.5f);
        // LED 3: Freeze (icy white), synth mode (slow violet pulse), else randomness (off, dim amber, bright amber)
        if(gLedFrozen)
            hw.SetLed(DaisyVersio::LED_2, 0.55f, 0.75f, 1.0f);
        else if(gLedSynth)
            hw.SetLed(DaisyVersio::LED_2, 0.3f * slow, 0.05f * slow, 0.5f * slow);
        else
        {
            const float a = gLedRandom == 0 ? 0.f : (gLedRandom == 1 ? 0.2f : 0.6f);
            hw.SetLed(DaisyVersio::LED_2, a, a * 0.45f, 0.f);
        }
        // LED 4: white flash on Tap and gates, a green glow while gates come in, blue for the input level
        float s = gLedSeed, r = s, g = s, b = s;
        if(gLedGate)
            g += 0.15f;
        b += 0.6f * (gLedIn > 1.f ? 1.f : gLedIn);
#if BEADS_CPU_METER
        r = gLedCpu;
        g = 1.f - gLedCpu;
        b = 0.f;
#endif
        hw.SetLed(DaisyVersio::LED_3, r > 1.f ? 1.f : r, g > 1.f ? 1.f : g, b > 1.f ? 1.f : b);
        hw.UpdateLeds();
    }
}
