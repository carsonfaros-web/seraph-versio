// Rings for Noise Engineering Versio.
//
// A port of Mutable Instruments Rings (resonator) to the Versio. The sound engine is Emilie Gillet's
// open-source Rings code (MIT licence), unchanged, in rings/ and stmlib/. This file and panel.h map it to the
// Versio panel. See README.md.
//
//   Knob 1  Frequency   5 octaves from C1. Its CV is 1 V/oct (0 to 5 V).
//   Knob 2  Structure   (also picks the chord in the sympathetic models and Disastrous Peace)
//   Knob 3  Brightness
//   Knob 4  Damping
//   Knob 5  Position
//   Knob 6  Model       12 steps: modal, sympathetic strings, string, FM voice, quantized sympathetic strings,
//                       string and reverb, then Disastrous Peace (string synth) with formant, chorus, reverb,
//                       formant 2, ensemble and reverb 2
//   Knob 7  Fine        +/- 1 semitone, centre is in tune
//   Switch 1  Voices     left 1, centre 4, right Silk (a smooth, Helical-style sine engine: silk.h)
//   Switch 2  Exciter    left Audio in, centre internal (strum with Tap), right internal + strum on new notes
//   Tap button / Tap jack: strum
//   Out L = Rings' ODD output, Out R = Rings' EVEN output
#include "daisy_versio.h"
#include "panel.h"

using namespace daisy;

// ---- set to 1 to show CPU load on LED 4 (green low, red high) while you test ----
#define RINGS_CPU_METER 0
#if RINGS_CPU_METER
#include "util/CpuLoadMeter.h"
static CpuLoadMeter gMeter;
static volatile float gLedCpu = 0.f;
#endif

// ---- output trim: lower if the module is too hot for your mixer. Rings' own limiter keeps it under full scale.
static const float kOutTrim = 0.8f;
// ---- set to true if you only patch Out L: with 2 or 4 voices Rings sends alternate voices to L and R, so a
//      mono patch from L alone would lose half the notes. true sends L+R (mono) to both outputs.
static const bool kMonoSum = false;

static DaisyVersio hw;
static rv::Panel   gPanel;
static uint16_t    gReverb[32768]; // shared reverb memory, 64 KB, in internal SRAM

static bool           gGatePrev = false;
static float          gFade     = 0.f;
static volatile float gLedPeak = 0.f, gLedStrum = 0.f, gLedIn = 0.f;
static volatile int   gLedModel = 0, gLedPoly = 1, gLedExc = 1;
static volatile bool  gLedSilk = false;
static volatile float gLedSpace = 0.f;

// The one place that reads a three-way switch: 0 left/up, 1 centre, 2 right/down (same as Seraph, which works).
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
#if RINGS_CPU_METER
    gMeter.OnBlockStart();
#endif
    hw.ProcessAllControls();
    hw.tap.Debounce(); // libDaisy does not debounce the Tap button in ProcessAllControls()

    rv::PanelIn pin;
    for(int i = 0; i < 7; i++)
        pin.knob[i] = hw.GetKnobValue(i);
    pin.sw[0] = SwPos(hw.sw[DaisyVersio::SW_0]);
    pin.sw[1] = SwPos(hw.sw[DaisyVersio::SW_1]);
    const bool g = hw.Gate();
    pin.strum    = hw.tap.RisingEdge() || (g && !gGatePrev);
    gGatePrev    = g;

    float  peak = 0.f, inPeak = 0.f;
    size_t done = 0;
    while(done < size)
    {
        const size_t n = size - done > rings::kMaxBlockSize ? rings::kMaxBlockSize : size - done;
        gPanel.Update(pin);
        pin.strum = false; // only the first sub-block gets the strum
        float x[rings::kMaxBlockSize], o[rings::kMaxBlockSize], a[rings::kMaxBlockSize];
        for(size_t i = 0; i < n; i++)
        {
            x[i]            = in[0][done + i] + in[1][done + i];
            const float ax  = fabsf(x[i]);
            inPeak          = ax > inPeak ? ax : inPeak;
        }
        gPanel.Process(x, o, a, n);
        for(size_t i = 0; i < n; i++)
        {
            gFade += (1.f - gFade) * 0.0001f; // fade in over about half a second after power-up
            float l = o[i] * kOutTrim * gFade;
            float r = a[i] * kOutTrim * gFade;
            if(kMonoSum)
                l = r = 0.5f * (l + r);
            l                 = l > 1.f ? 1.f : (l < -1.f ? -1.f : l);
            r                 = r > 1.f ? 1.f : (r < -1.f ? -1.f : r);
            out[0][done + i]  = l;
            out[1][done + i]  = r;
            const float m     = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
            peak              = m > peak ? m : peak;
        }
        done += n;
    }

    gLedPeak = gLedPeak * 0.95f > peak ? gLedPeak * 0.95f : peak;
    gLedIn   = gLedIn * 0.95f > inPeak ? gLedIn * 0.95f : inPeak;
    if(gPanel.TakeStrum())
        gLedStrum = 1.f;
    gLedModel = gPanel.model();
    gLedPoly  = gPanel.polyphony();
    gLedSilk  = gPanel.silk();
    gLedSpace = gPanel.space();
    gLedExc   = gPanel.exciter();
#if RINGS_CPU_METER
    gMeter.OnBlockEnd();
    gLedCpu = gMeter.GetAvgCpuLoad();
#endif
}

int main(void)
{
    hw.Init(true);               // full clock speed
    hw.SetAudioBlockSize(24);    // Rings' own block size: 0.5 ms at 48 kHz
    gPanel.Init(gReverb);
#if RINGS_CPU_METER
    gMeter.Init(hw.seed.AudioSampleRate(), hw.AudioBlockSize());
#endif
    hw.StartAdc();
    hw.StartAudio(Audio);

    // LED 3: model colour. Rings models are solid; the three bonus models pulse; Disastrous Peace is pink-violet.
    static const float kModelCol[12][3] = {
        {0.0f, 0.6f, 0.0f},  {0.6f, 0.45f, 0.0f}, {0.6f, 0.0f, 0.0f},  // modal green, sympathetic yellow, string red
        {0.0f, 0.6f, 0.0f},  {0.6f, 0.45f, 0.0f}, {0.6f, 0.0f, 0.0f},  // FM, quantized sympathetic, string+reverb (pulse)
        {0.6f, 0.0f, 0.3f},  {0.45f, 0.0f, 0.5f}, {0.25f, 0.0f, 0.6f}, // Disastrous Peace: formant, chorus, reverb
        {0.6f, 0.0f, 0.3f},  {0.45f, 0.0f, 0.5f}, {0.25f, 0.0f, 0.6f}, // formant 2, ensemble, reverb 2 (pulse)
    };
    uint32_t t = 0;
    while(1)
    {
        hw.DelayMs(5);
        t += 5;
        gLedStrum *= 0.88f;
        const float pulse = 0.55f + 0.45f * sinf((float)t * 0.008f);

        // LED 1: output level
        const float p = gLedPeak;
        hw.SetLed(DaisyVersio::LED_0, p * 0.5f, p * 0.7f, 0.08f + 0.9f * p);
        // LED 2: voices: green 1, red 4 (Rings' colours), soft white-blue for Silk
        const int poly = gLedPoly;
        if(gLedSilk)
            hw.SetLed(DaisyVersio::LED_1, 0.35f, 0.4f, 0.6f);
        else
            hw.SetLed(DaisyVersio::LED_1, poly >= 2 ? 0.6f : 0.f, poly <= 2 ? 0.5f : 0.f, 0.f);
        // LED 3: model; in Silk, Space: dim lavender (dry) to bright (full reverb)
        if(gLedSilk)
        {
            const float sp = gLedSpace;
            hw.SetLed(DaisyVersio::LED_2, 0.08f + 0.4f * sp, 0.05f + 0.25f * sp, 0.12f + 0.55f * sp);
        }
        else
        {
            const int   m = gLedModel < 0 ? 0 : (gLedModel > 11 ? 11 : gLedModel);
            const float k = (m == 3 || m == 4 || m == 5 || m >= 9) ? pulse : 1.f;
            hw.SetLed(DaisyVersio::LED_2, kModelCol[m][0] * k, kModelCol[m][1] * k, kModelCol[m][2] * k);
        }
        // LED 4: white flash on every strum; in Audio mode a blue glow shows the input level
        float s = gLedStrum, r = s, gg = s, b = s;
        if(gLedExc == rv::EXC_AUDIO)
            b += 0.05f + 0.7f * (gLedIn > 1.f ? 1.f : gLedIn);
#if RINGS_CPU_METER
        r  = gLedCpu;
        gg = 1.f - gLedCpu;
        b  = 0.f;
#endif
        hw.SetLed(DaisyVersio::LED_3, r > 1.f ? 1.f : r, gg > 1.f ? 1.f : gg, b > 1.f ? 1.f : b);
        hw.UpdateLeds();
    }
}
