// Host tests for Rings on Versio. Build: see test/run.sh
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../panel.h"

static uint16_t   gRev[32768];
static rv::Panel  gP;
static int        gFail = 0, gPass = 0;
#define CHECK(c, ...)                         \
    do                                        \
    {                                         \
        if(c)                                 \
            gPass++;                          \
        else                                  \
        {                                     \
            gFail++;                          \
            printf("FAIL %s:%d ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);              \
            printf("\n");                     \
        }                                     \
    } while(0)

struct Out
{
    std::vector<float> l, r;
    float              peak = 0;
    bool               nan  = false;
    int                strums = 0;
};

static rv::PanelIn Knobs(float f, float st, float br, float da, float po, int model, float fine, int poly, int exc)
{
    rv::PanelIn in;
    in.knob[0] = f;
    in.knob[1] = st;
    in.knob[2] = br;
    in.knob[3] = da;
    in.knob[4] = po;
    in.knob[5] = (model + 0.5f) / rv::kNumModels;
    in.knob[6] = fine;
    in.sw[0]   = poly;
    in.sw[1]   = exc;
    in.strum   = false;
    return in;
}

// Renders `seconds`, strumming every `strum_every` seconds (0 = never). input(i) gives the audio input.
template <class F>
static Out Render(rv::PanelIn in, float seconds, float strum_every, F input)
{
    Out          o;
    const size_t N    = 24;
    const int    blocks = (int)(seconds * 48000.f / N);
    int          next = 0;
    size_t       t    = 0;
    for(int b = 0; b < blocks; b++)
    {
        in.strum = false;
        if(strum_every > 0 && (int)(b * N) >= next)
        {
            in.strum = true;
            next += (int)(strum_every * 48000.f);
        }
        gP.Update(in);
        float x[N], l[N], r[N];
        for(size_t i = 0; i < N; i++)
            x[i] = input(t + i);
        gP.Process(x, l, r, N);
        if(gP.TakeStrum())
            o.strums++;
        for(size_t i = 0; i < N; i++)
        {
            if(!std::isfinite(l[i]) || !std::isfinite(r[i]))
                o.nan = true;
            o.peak = std::max(o.peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
            o.l.push_back(l[i]);
            o.r.push_back(r[i]);
        }
        t += N;
    }
    return o;
}
static float Silence(size_t) { return 0.f; }

static float Rms(const std::vector<float>& v, size_t a, size_t b)
{
    double s = 0;
    b        = std::min(b, v.size());
    for(size_t i = a; i < b; i++)
        s += v[i] * v[i];
    return b > a ? (float)std::sqrt(s / (b - a)) : 0.f;
}

// Fundamental by autocorrelation between 25 and 2000 Hz.
static float Pitch(const std::vector<float>& v, size_t a, size_t n)
{
    int    best  = 0;
    double bestc = -1e30;
    std::vector<double> c(48000 / 25 + 1);
    for(int lag = 48000 / 2000; lag <= 48000 / 25; lag++)
    {
        double s = 0, e0 = 0, e1 = 0;
        for(size_t i = a; i < a + n; i++)
        {
            s += v[i] * v[i + lag];
            e0 += v[i] * v[i];
            e1 += v[i + lag] * v[i + lag];
        }
        c[lag] = s / std::sqrt(e0 * e1 + 1e-20);
    }
    // first lag whose correlation is within 0.9 of the max (avoids picking an octave below)
    for(int lag = 48000 / 2000; lag <= 48000 / 25; lag++)
        if(c[lag] > bestc)
            bestc = c[lag];
    for(int lag = 48000 / 2000 + 1; lag < 48000 / 25; lag++)
        if(c[lag] > 0.9 * bestc && c[lag] >= c[lag - 1] && c[lag] >= c[lag + 1])
        {
            best = lag;
            break;
        }
    if(best == 0)
        return 0;
    // parabolic interpolation
    const double y0 = c[best - 1], y1 = c[best], y2 = c[best + 1];
    const double d  = 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2);
    return (float)(48000.0 / (best + d));
}

static void Fresh() { gP.Init(gRev); }

namespace rings
{
extern const float lut_sine_flash_unused[]; // Mutable's original table, still compiled on the host
}

int main()
{
    // 0. the sine table computed at start-up matches Mutable's original
    {
        gP.Init(gRev);
        float worst = 0;
        for(int i = 0; i < LUT_SINE_SIZE; i++)
            worst = std::max(worst, std::fabs(rings::lut_sine[i] - rings::lut_sine_flash_unused[i]));
        printf("sine table: largest difference from Mutable's %.2e\n", worst);
        CHECK(worst < 1e-6f, "sine table differs by %g", worst);
    }

    const char* names[12] = {"modal", "sympathetic", "string", "fm", "symp-quant", "string+reverb",
                             "DP formant", "DP chorus", "DP reverb", "DP formant2", "DP ensemble", "DP reverb2"};

    // 1. every model x polyphony x exciter: sound, no NaN, under full scale
    srand(1);
    auto noise_hits = [](size_t t) {
        // a short noise burst every 0.5 s, like a drum hit
        const size_t ph = t % 24000;
        return ph < 1200 ? 0.6f * ((rand() / (float)RAND_MAX) * 2.f - 1.f) * (1.f - ph / 1200.f) : 0.f;
    };
    float worst_peak = 0;
    for(int m = 0; m < 12; m++)
        for(int p = 0; p < 3; p++)
            for(int e = 0; e < 3; e++)
            {
                Fresh();
                rv::PanelIn in = Knobs(0.4f, 0.4f, 0.6f, 0.6f, 0.4f, m, 0.5f, p, e);
                Out o = e == rv::EXC_AUDIO ? Render(in, 3.f, 0.7f, noise_hits) : Render(in, 3.f, 0.7f, Silence);
                const float rms = Rms(o.l, 0, o.l.size()) + Rms(o.r, 0, o.r.size());
                CHECK(!o.nan, "%s poly%d exc%d NaN", names[m], p, e);
                CHECK(o.peak <= 1.0f, "%s poly%d exc%d peak %.3f", names[m], p, e, o.peak);
                CHECK(rms > 0.005f, "%s poly%d exc%d silent (rms %.5f)", names[m], p, e, rms);
                CHECK(gP.model() == m, "model knob gave %d want %d", gP.model(), m);
                worst_peak = std::max(worst_peak, o.peak);
            }
    printf("all 108 model/(1, 4, Silk)/exciter combos: worst peak %.3f\n", worst_peak);

    // 2. silence in Gate mode with no strum -> silence (no self-oscillation, no noise)
    {
        Fresh();
        Out o = Render(Knobs(0.4f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0.5f, 0, rv::EXC_GATE), 2.f, 0.f, Silence);
        CHECK(o.peak < 1e-4f, "no strum but output peak %.6f", o.peak);
    }
    // 3. Audio mode with an idle (tiny noise) input stays silent thanks to the noise gate
    {
        Fresh();
        Out o = Render(Knobs(0.4f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0.5f, 0, rv::EXC_AUDIO), 2.f, 0.f,
                       [](size_t) { return 0.0005f * ((rand() / (float)RAND_MAX) * 2.f - 1.f); });
        CHECK(o.peak < 0.01f, "noise floor input gave peak %.5f", o.peak);
    }
    // 4. Audio mode: onsets in the input strum
    {
        Fresh();
        Out o = Render(Knobs(0.4f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0.5f, 1, rv::EXC_AUDIO), 3.f, 0.f, noise_hits);
        CHECK(o.strums >= 4 && o.strums <= 8, "6 hits gave %d strums", o.strums);
        printf("audio mode: 6 noise hits -> %d strums\n", o.strums);
    }
    // 5. pitch tracking: string model at Structure 0.25 (harmonic; higher Structure adds Rings' stiffness), mono, knob steps of 0.2 (= 1 V = 1 octave)
    {
        float prev = 0;
        for(int i = 0; i <= 4; i++)
        {
            Fresh();
            const float k  = 0.1f + 0.2f * i;
            Out         o  = Render(Knobs(k, 0.25f, 0.5f, 0.8f, 0.3f, 2, 0.5f, 0, rv::EXC_GATE), 1.0f, 2.f, Silence);
            std::vector<float> mono(o.l.size());
            for(size_t j = 0; j < mono.size(); j++)
                mono[j] = o.l[j] + o.r[j];
            const float f      = Pitch(mono, 4800, 9600);
            const float expect = 440.f * powf(2.f, (rv::kLowestNote + k * 60.f - 69.f) / 12.f);
            const float cents  = 1200.f * log2f(f / expect);
            printf("knob %.1f (%.1f V): %.2f Hz, expected %.2f Hz, %+.1f cents\n", k, k * 5.f, f, expect, cents);
            CHECK(std::fabs(cents) < 15.f, "pitch off by %.1f cents at knob %.1f", cents, k);
            if(prev > 0)
                CHECK(std::fabs(1200.f * log2f(f / prev) - 1200.f) < 15.f, "octave step wrong");
            prev = f;
        }
    }
    // 6. fine knob: full right = +1 semitone
    {
        Fresh();
        Out a = Render(Knobs(0.5f, 0.25f, 0.5f, 0.8f, 0.3f, 2, 0.5f, 0, rv::EXC_GATE), 1.f, 2.f, Silence);
        Fresh();
        Out b = Render(Knobs(0.5f, 0.25f, 0.5f, 0.8f, 0.3f, 2, 1.0f, 0, rv::EXC_GATE), 1.f, 2.f, Silence);
        std::vector<float> ma(a.l.size()), mb(b.l.size());
        for(size_t j = 0; j < ma.size(); j++)
        {
            ma[j] = a.l[j] + a.r[j];
            mb[j] = b.l[j] + b.r[j];
        }
        const float c = 1200.f * log2f(Pitch(mb, 4800, 9600) / Pitch(ma, 4800, 9600));
        printf("fine full right: %+.1f cents\n", c);
        CHECK(std::fabs(c - 100.f) < 10.f, "fine gave %.1f cents", c);
    }
    // 7. Note mode: changing knob-1 pitch strums by itself; Gate mode it does not
    {
        for(int e = 1; e <= 2; e++)
        {
            Fresh();
            rv::PanelIn in = Knobs(0.3f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0.5f, 0, e);
            int         strums = 0;
            for(int step = 0; step < 8; step++)
            {
                in.knob[0] = 0.3f + 0.05f * (step % 4); // 3-semitone steps
                Out o      = Render(in, 0.25f, 0.f, Silence);
                strums += o.strums;
            }
            printf("%s mode, 8 pitch changes: %d strums\n", e == 1 ? "Gate" : "Note", strums);
            if(e == 2)
                CHECK(strums >= 6, "note mode strums %d", strums);
            else
                CHECK(strums == 0, "gate mode strums %d", strums);
        }
    }
    // 8. model knob hysteresis: resting on a boundary does not flutter
    {
        Fresh();
        rv::PanelIn in = Knobs(0.4f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0.5f, 0, 1);
        in.knob[5]     = 3.0f / 12.f;
        int changes = 0, last = -1;
        for(int i = 0; i < 2000; i++)
        {
            in.knob[5] = 3.0f / 12.f + 0.004f * ((rand() / (float)RAND_MAX) * 2.f - 1.f);
            gP.Update(in);
            if(gP.model() != last)
                changes++;
            last = gP.model();
        }
        CHECK(changes == 1, "model fluttered %d times", changes);
    }
    // 9. polyphony switch, chord follows structure
    {
        Fresh();
        rv::PanelIn in = Knobs(0.4f, 0.0f, 0.5f, 0.5f, 0.5f, 1, 0.5f, 2, 1);
        gP.Update(in);
        CHECK(gP.silk(), "switch 1 right is Silk");
        in.sw[0] = 1;
        gP.Update(in);
        CHECK(gP.polyphony() == 4 && !gP.silk(), "poly %d", gP.polyphony());
        in.sw[0] = 0;
        gP.Update(in);
        CHECK(gP.polyphony() == 1, "poly %d", gP.polyphony());
        CHECK(gP.chord() == 0, "chord %d", gP.chord());
        in.knob[1] = 1.f;
        gP.Update(in);
        CHECK(gP.chord() == rings::kNumChords - 1, "chord %d", gP.chord());
    }
    // 10. random everything for 3 minutes: knobs out of range, NaN knobs, switches, strums, wild input
    {
        Fresh();
        rv::PanelIn in = Knobs(0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0.5f, 0, 1);
        float       peak = 0;
        bool        nan  = false;
        for(int b = 0; b < 180 * 2000; b++)
        {
            if(rand() % 200 == 0)
                in.knob[rand() % 7] = (rand() / (float)RAND_MAX) * 1.4f - 0.2f;
            if(rand() % 50000 == 0)
                in.knob[rand() % 7] = NAN;
            if(rand() % 4000 == 0)
                in.sw[rand() % 2] = rand() % 3;
            in.strum = rand() % 300 == 0;
            gP.Update(in);
            float x[24], l[24], r[24];
            const int kind = (b / 20000) % 4;
            for(int i = 0; i < 24; i++)
                x[i] = kind == 0 ? 0.f
                       : kind == 1 ? (rand() / (float)RAND_MAX) * 2.f - 1.f
                       : kind == 2 ? 3.9f
                                   : ((rand() % 1000 == 0) ? 1e30f : 0.1f);
            gP.Process(x, l, r, 24);
            for(int i = 0; i < 24; i++)
            {
                if(!std::isfinite(l[i]) || !std::isfinite(r[i]))
                    nan = true;
                peak = std::max(peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
            }
        }
        CHECK(!nan, "random run NaN");
        CHECK(peak <= 1.0f + 1e-4f, "random run peak %.6f", peak);
        printf("3 minutes random input: peak %.6f, nan %d\n", peak, nan);
    }
    // 12. Silk: the Helical-style engine
    {
        // amplitude of harmonic h of f in v[a, a+n)
        auto harm = [](const std::vector<float>& v, size_t a, size_t n, float f) {
            double re = 0, im = 0;
            for(size_t i = 0; i < n; i++)
            {
                const double w = 0.5 - 0.5 * cos(2 * M_PI * i / n); // Hann
                re += v[a + i] * w * cos(2 * M_PI * f * i / 48000.0);
                im += v[a + i] * w * sin(2 * M_PI * f * i / 48000.0);
            }
            return (float)(2 * sqrt(re * re + im * im) / (n * 0.5));
        };
        // (a) single note, Brightness 0, Space 0: a pure sine, all of it on one side
        Fresh();
        rv::PanelIn in = Knobs(0.5f, 0.0f, 0.0f, 0.3f, 0.0f, 0, 0.5f, 2, rv::EXC_GATE);
        in.knob[5]     = 0.f; // shape: Round
        in.knob[6]     = 0.f; // Space: dry
        Out o          = Render(in, 1.0f, 2.f, Silence);
        const float f0 = 440.f * powf(2.f, (rv::kLowestNote + 30.f - 69.f) / 12.f);
        const float h1 = harm(o.l, 2400, 9600, f0), h2 = harm(o.l, 2400, 9600, 2 * f0), h3 = harm(o.l, 2400, 9600, 3 * f0);
        const float rr = Rms(o.r, 0, o.r.size());
        printf("Silk pure: fundamental %.3f, 2nd %.1f dB, 3rd %.1f dB, other side rms %.6f, peak %.3f\n", h1,
               20 * log10f(h2 / h1 + 1e-9f), 20 * log10f(h3 / h1 + 1e-9f), rr, o.peak);
        CHECK(h1 > 0.05f, "silk silent");
        CHECK(h2 < h1 * 0.003f && h3 < h1 * 0.003f, "silk not pure");
        CHECK(rr < 1e-5f, "first note not hard panned");
        // (b) second strum goes to the other side
        Fresh();
        Out o2 = Render(in, 1.0f, 0.5f, Silence);
        CHECK(Rms(o2.l, 0, 24000) > 0.01f && Rms(o2.r, 24000, 48000) > 0.01f, "voices do not alternate sides");
        // (c) strike: with Brightness full, the note starts rounded and rings down toward a sine
        Fresh();
        in.knob[2] = 1.f;
        in.knob[3] = 0.35f;
        Out o3       = Render(in, 3.0f, 5.f, Silence);
        const float early = harm(o3.l, 0, 4800, 2 * f0) / harm(o3.l, 0, 4800, f0);
        const float late  = harm(o3.l, 72000, 4800, 2 * f0) / harm(o3.l, 72000, 4800, f0);
        printf("Silk strike: 2nd harmonic %.1f dB at the start, %.1f dB 1.5 s later\n", 20 * log10f(early),
               20 * log10f(late + 1e-9f));
        CHECK(early > 0.1f && late < early * 0.3f, "no ring-down to sine");
        // (d) fades all the way to silence (Damping 0.6 = about 1 s)
        Fresh();
        in.knob[3] = 0.6f;
        Out o4 = Render(in, 3.0f, 5.f, Silence);
        CHECK(Rms(o4.l, 96000, 144000) < 1e-5f, "does not reach silence");
        // (e) no clicks: 12 strums a second on 8 voices, chords, Space 0. The second difference of a click is large;
        //     that of a 92 Hz to 1 kHz tone of this level is tiny.
        Fresh();
        rv::PanelIn in5 = Knobs(0.25f, 0.6f, 0.4f, 0.0f, 0.0f, 0, 0.5f, 2, rv::EXC_GATE);
        in5.knob[5]     = 0.f;
        in5.knob[6]     = 0.f;
        Out   o5        = Render(in5, 4.f, 1.f / 12.f, Silence);
        float d2        = 0;
        for(size_t i = 2; i < o5.l.size(); i++)
        {
            d2 = std::max(d2, std::fabs(o5.l[i] - 2 * o5.l[i - 1] + o5.l[i - 2]));
            d2 = std::max(d2, std::fabs(o5.r[i] - 2 * o5.r[i - 1] + o5.r[i - 2]));
        }
        printf("Silk, 12 strums/s with voice stealing: peak %.3f, largest second difference %.4f\n", o5.peak, d2);
        CHECK(d2 < 0.02f, "click on voice reuse (%.4f)", d2);
        CHECK(!o5.nan && o5.peak <= 1.f, "silk peak %.3f", o5.peak);
        // (f) Space (knob 7 in Silk) adds reverb (longer tail)
        Fresh();
        rv::PanelIn in6 = Knobs(0.4f, 0.0f, 0.2f, 0.8f, 0.0f, 0, 0.5f, 2, rv::EXC_GATE);
        in6.knob[5]     = 0.f;
        in6.knob[6]     = 0.f;
        Out dry         = Render(in6, 2.f, 3.f, Silence);
        Fresh();
        in6.knob[6] = 1.f;
        Out wet     = Render(in6, 2.f, 3.f, Silence);
        const float tail_dry = Rms(dry.l, 48000, 96000) + Rms(dry.r, 48000, 96000);
        const float tail_wet = Rms(wet.l, 48000, 96000) + Rms(wet.r, 48000, 96000);
        printf("Silk Space: tail 1 to 2 s after a short note, dry %.6f, full Space %.6f\n", tail_dry, tail_wet);
        CHECK(tail_wet > 10 * tail_dry + 1e-5f, "space adds no tail");
        // (g) every shape type: amount 0 is a pure sine; full amount adds harmonics; loudness levelled; no NaN
        const char* sn[9] = {"round", "sine fold", "tri fold", "saturate", "hard clip", "rectify", "harm sweep", "phase dist", "crush"};
        for(int t = 0; t < 9; t++)
        {
            float lv[2], th[2];
            for(int a = 0; a < 2; a++)
            {
                Fresh();
                rv::PanelIn in7 = Knobs(0.4f, 0.f, a ? 1.f : 0.f, 0.0f, 0.f, 0, 0.f, 2, rv::EXC_GATE);
                in7.knob[5]     = t / 8.f;
                Out o7          = Render(in7, 0.6f, 2.f, Silence);
                const float f7  = 440.f * powf(2.f, (rv::kLowestNote + 24.f - 69.f) / 12.f);
                const float fu  = harm(o7.l, 1200, 9600, f7);
                double      tot = 0;
                for(int h = 2; h <= 16; h++)
                {
                    const float hh = harm(o7.l, 1200, 9600, h * f7);
                    tot += hh * hh;
                }
                lv[a] = Rms(o7.l, 1200, 10800);
                th[a] = (float)sqrt(tot) / (fu + 1e-9f);
                CHECK(!o7.nan && o7.peak <= 1.f, "%s peak %.3f", sn[t], o7.peak);
            }
            printf("Silk shape %-10s amount 0: harmonics %.1f dB | amount 1: harmonics %+.1f dB, level %+.1f dB vs amount 0\n", sn[t],
                   20 * log10f(th[0] + 1e-9f), 20 * log10f(th[1] + 1e-9f), 20 * log10f(lv[1] / lv[0]));
            CHECK(th[0] < 0.003f, "%s not pure at amount 0", sn[t]);
            CHECK(th[1] > 0.05f || t == 5, "%s adds nothing", sn[t]);
            CHECK(fabsf(20 * log10f(lv[1] / lv[0])) < 3.5f, "%s level jumps", sn[t]);
        }
    }
    // 11. speed: worst case (4 voices, sympathetic, DP ensemble) on this computer
    {
        for(int m : {0, 1, 2, 5, 10, -1})
        {
            Fresh();
            rv::PanelIn in = m < 0 ? Knobs(0.5f, 0.9f, 0.8f, 0.0f, 0.5f, 11, 0.5f, 2, 1)
                                   : Knobs(0.5f, 0.7f, 0.8f, 0.9f, 0.5f, m, 0.5f, 1, 1);
            auto        t0 = std::chrono::steady_clock::now();
            Render(in, 10.f, 0.1f, Silence);
            auto t1 = std::chrono::steady_clock::now();
            printf("%-14s 4 voices: %.1f%% of real time on this computer\n", m < 0 ? "Silk (8x4)" : names[m],
                   100.0 * std::chrono::duration<double>(t1 - t0).count() / 10.0);
        }
    }

    printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
