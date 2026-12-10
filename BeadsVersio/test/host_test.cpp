// Host tests for Beads on Versio. Build: see test/run.sh
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../panel.h"

static uint8_t   gA[256 * 1024], gB[256 * 1024], gC[256 * 1024];
static uint16_t  gRev[32768];
static bv::Panel gP;
static int       gFail = 0, gPass = 0;
#define CHECK(c, ...)                                  \
    do                                                 \
    {                                                  \
        if(c)                                          \
            gPass++;                                   \
        else                                           \
        {                                              \
            gFail++;                                   \
            printf("FAIL %s:%d ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                       \
            printf("\n");                              \
        }                                              \
    } while(0)

struct Out
{
    std::vector<float> l, r;
    float              peak = 0;
    bool               bad  = false;
    int                reconfigs = 0;
};

static void Fresh()
{
    uint8_t* b[3] = {gA, gB, gC};
    gP.Init(b, gRev);
}

static bv::PanelIn Panel(float t, float sz, float sh, float pi, float de, float fb, float mix, int rnd, int q)
{
    bv::PanelIn in = {{t, sz, sh, pi, de, fb, mix}, {rnd, q}, false, false};
    return in;
}

// Renders `seconds` of audio, doing what the firmware's main loop does when the panel asks for a reconfiguration.
// input(t, sr, &l, &r) gives the audio in; tap(t)/gate(t) the button and jack.
template <class In, class Tap, class Gate>
static Out Render(bv::PanelIn in, float seconds, In input, Tap tap, Gate gate)
{
    Out    o;
    double t = 0;
    while(t < seconds)
    {
        in.tap  = tap(t);
        in.gate = gate(t);
        gP.Update(in);
        if(gP.needs_reconfigure())
        {
            gP.Reconfigure(gP.desired_sample_rate());
            o.reconfigs++;
        }
        const int n  = gP.block_size();
        const int sr = gP.sample_rate();
        float     il[24], ir[24], ol[24], orr[24];
        for(int i = 0; i < n; i++)
            input(t + (double)i / sr, sr, &il[i], &ir[i]);
        gP.Process(il, ir, ol, orr, n);
        for(int i = 0; i < n; i++)
        {
            if(!std::isfinite(ol[i]) || !std::isfinite(orr[i]))
                o.bad = true;
            o.peak = std::max(o.peak, std::max(std::fabs(ol[i]), std::fabs(orr[i])));
            o.l.push_back(ol[i]);
            o.r.push_back(orr[i]);
        }
        t += (double)n / sr;
    }
    return o;
}
static bool Never(double) { return false; }
static void Silent(double, int, float* l, float* r) { *l = *r = 0.f; }
// a short phrase that repeats: a plucked 220/330/440 Hz pattern, 4 notes a second
static void Phrase(double t, int, float* l, float* r)
{
    static const float f[4] = {220.f, 330.f, 440.f, 330.f};
    const double       ph   = fmod(t, 1.0);
    const int          k    = (int)(ph * 4);
    const double       tt   = ph - k * 0.25;
    const float        s    = 0.5f * (float)(sin(2 * M_PI * f[k] * t) * exp(-tt * 8));
    *l = s;
    *r = s;
}
static float Rms(const std::vector<float>& v, size_t a, size_t b)
{
    double s = 0;
    b        = std::min(b, v.size());
    for(size_t i = a; i < b; i++)
        s += v[i] * v[i];
    return b > a ? (float)std::sqrt(s / (b - a)) : 0.f;
}
static float Corr(const std::vector<float>& a, const std::vector<float>& b, size_t s, size_t n)
{
    double ab = 0, aa = 0, bb = 0;
    for(size_t i = s; i < s + n && i < a.size(); i++)
    {
        ab += a[i] * b[i];
        aa += a[i] * a[i];
        bb += b[i] * b[i];
    }
    return (float)(ab / std::sqrt(aa * bb + 1e-20));
}

int main()
{
    const char* qn[3] = {"Hi-fi", "Vintage", "Dirty tape"};
    // 1. every quality x randomness, granular mode with a phrase in: sound, no NaN, under full scale, right rate
    for(int q = 0; q < 3; q++)
        for(int r = 0; r < 3; r++)
        {
            Fresh();
            Out o = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.3f, 0.7f, r, q), 4.f, Phrase, Never, Never);
            const float rms = Rms(o.l, o.l.size() / 2, o.l.size());
            CHECK(!o.bad, "%s rnd%d NaN", qn[q], r);
            CHECK(o.peak <= 1.f, "%s rnd%d peak %.3f", qn[q], r, o.peak);
            CHECK(rms > 0.01f, "%s rnd%d silent %.4f", qn[q], r, rms);
            CHECK(gP.sample_rate() == (q == 1 ? 32000 : 48000), "%s at %d Hz", qn[q], gP.sample_rate());
            CHECK(gP.media() == (q == 0 ? 3 : (q == 1 ? 2 : 0)), "%s media %d", qn[q], gP.media());
            printf("%-10s random %d: rms %.3f peak %.3f (Beads' own peak %.3f), %d reconfigurations\n", qn[q], r, rms, o.peak,
                   gP.raw_peak(), o.reconfigs);
        }
    // 2. Mix fully left = dry: output follows the input; Mix right = wet differs from the input
    {
        Fresh();
        Out o = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.f, 0.f, 0, 0), 3.f, Phrase, Never, Never);
        std::vector<float> in(o.l.size());
        for(size_t i = 0; i < in.size(); i++)
        {
            float l, r;
            Phrase((double)i / 48000, 48000, &l, &r);
            in[i] = l;
        }
        const float c = Corr(o.l, in, 96000, 48000);
        printf("Mix left: correlation with the input %.3f\n", c);
        CHECK(c > 0.95f, "dry not dry (%.3f)", c);
        Fresh();
        Out w = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.f, 1.f, 0, 0), 3.f, Phrase, Never, Never);
        const float cw = Corr(w.l, in, 96000, 48000);
        printf("Mix right: correlation with the input %.3f\n", cw);
        CHECK(cw < 0.8f, "wet looks dry (%.3f)", cw);
    }
    // 3. Freeze: hold Tap 1 s, then stop the input; the frozen buffer keeps sounding. Hold again: unfreeze.
    {
        Fresh();
        auto in_then_silence = [](double t, int sr, float* l, float* r) {
            if(t < 3.0)
                Phrase(t, sr, l, r);
            else
                *l = *r = 0.f;
        };
        auto hold = [](double t) { return t > 1.5 && t < 2.8; };
        Out  o    = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.8f, 0.f, 1.f, 0, 0), 6.f, in_then_silence, hold, Never);
        const float late = Rms(o.l, (size_t)(4.5 * 48000), (size_t)(6 * 48000));
        printf("Freeze: %s, output 1.5 to 3 s after the input stopped: rms %.4f\n", gP.frozen() ? "on" : "off", late);
        CHECK(gP.frozen(), "hold did not freeze");
        CHECK(late > 0.01f, "frozen buffer silent");
        Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.8f, 0.f, 1.f, 0, 0), 1.3f, Silent, [](double t) { return t < 1.2; },
               Never);
        CHECK(!gP.frozen(), "second hold did not unfreeze");
        // a short tap does not freeze
        Fresh();
        Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.8f, 0.f, 1.f, 0, 0), 1.f, Phrase, [](double t) { return t < 0.3; },
               Never);
        CHECK(!gP.frozen(), "short tap froze");
    }
    // 4. synth mode: 10 s of silence starts Beads' synth (it makes sound with nothing in); input brings back the
    //    processor; Vintage quality returns to 32 kHz afterwards
    {
        Fresh();
        Out o = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.3f, 0.6f, 0, 1), 13.f, Silent, Never, Never);
        CHECK(gP.synth_mode(), "no synth after 10 s silence");
        CHECK(gP.sample_rate() == 48000, "synth not at 48 kHz");
        const float s = Rms(o.l, o.l.size() - 72000, o.l.size()); // the last 1.5 s (48 kHz in synth mode)
        printf("Synth mode after 10 s of silence: %s, rms %.3f\n", gP.synth_mode() ? "on" : "off", s);
        CHECK(s > 0.01f, "synth silent");
        CHECK(Rms(o.l, (size_t)(9.5 * 32000), (size_t)(9.9 * 32000)) < 1e-4f, "not silent before 10 s");
        Out o2 = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.3f, 0.6f, 0, 1), 2.f, Phrase, Never, Never);
        CHECK(!gP.synth_mode() && gP.sample_rate() == 32000, "input did not end synth mode (%d Hz)", gP.sample_rate());
        CHECK(!o2.bad && o2.peak <= 1.f, "transition bad");
    }
    // 4b. a frozen buffer keeps playing with nothing coming in: no synth mode (as on Beads)
    {
        Fresh();
        auto in_then_silence = [](double t, int sr, float* l, float* r) {
            if(t < 3.0)
                Phrase(t, sr, l, r);
            else
                *l = *r = 0.f;
        };
        Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.8f, 0.f, 1.f, 0, 0), 16.f, in_then_silence,
               [](double t) { return t > 1.5 && t < 2.8; }, Never);
        CHECK(gP.frozen() && !gP.synth_mode(), "frozen buffer replaced by synth");
    }
    // 4c. Tap makes grains: Density at the centre makes none; each press of Tap plays some
    {
        Fresh();
        bv::PanelIn in = Panel(0.3f, 0.3f, 0.3f, 0.5f, 0.5f, 0.f, 1.f, 0, 0);
        Out quiet = Render(in, 3.f, Phrase, Never, Never);
        const float q = Rms(quiet.l, 96000, 144000);
        Out tapped = Render(in, 3.f, Phrase, [](double t) { return fmod(t, 0.5) < 0.05; }, Never);
        const float g = Rms(tapped.l, 48000, 144000);
        printf("Density centre: wet output %.4f without Tap, %.4f with a tap every 0.5 s\n", q, g);
        CHECK(q < 0.003f, "grains without Tap at centre density (%.4f)", q);
        CHECK(g > 0.02f, "Tap makes no grains (%.4f)", g);
    }
    // 5. only In L patched: the input reaches both sides of the output
    {
        Fresh();
        auto left_only = [](double t, int sr, float* l, float* r) {
            Phrase(t, sr, l, r);
            *r = 0.f;
        };
        Out o = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.f, 0.f, 0, 0), 2.f, left_only, Never, Never);
        CHECK(Rms(o.r, 48000, 96000) > 0.5f * Rms(o.l, 48000, 96000), "mono input not on the right");
    }
    // 6. pitch knob: centre is 0, 1 V (0.2) is 12 semitones, settles on semitones
    {
        CHECK(bv::Panel::PitchSemitones(0.5f) == 0.f, "centre not 0");
        CHECK(bv::Panel::PitchSemitones(0.7f) == 12.f, "0.2 is %.3f", bv::Panel::PitchSemitones(0.7f));
        CHECK(bv::Panel::PitchSemitones(0.3f) == -12.f, "-0.2");
        CHECK(bv::Panel::PitchSemitones(0.5f + 7.1f / 60.f) == 7.f, "snap");
        CHECK(fabsf(bv::Panel::PitchSemitones(0.5f + 7.5f / 60.f) - 7.5f) < 1e-4f, "between semitones");
    }
    // 7. gates on the Tap jack: Beads sees the jack as patched while gates come, and forgets it 5 s later
    {
        Fresh();
        auto clock = [](double t) { return t < 3.0 && fmod(t, 0.25) < 0.01; };
        Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.f, 1.f, 0, 0), 2.f, Phrase, Never, clock);
        CHECK(gP.gate_patched(), "gates not seen");
        Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.f, 1.f, 0, 0), 6.f, Phrase, Never, Never);
        CHECK(!gP.gate_patched(), "gate memory did not expire");
    }
    // 8. quality changes mid-run reconfigure cleanly (and only when needed)
    {
        Fresh();
        Out o = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.3f, 0.6f, 1, 0), 1.f, Phrase, Never, Never);
        int total = o.reconfigs;
        for(int q : {1, 2, 0, 1, 1, 1})
        {
            Out p = Render(Panel(0.5f, 0.4f, 0.5f, 0.5f, 0.75f, 0.3f, 0.6f, 1, q), 0.5f, Phrase, Never, Never);
            total += p.reconfigs;
            CHECK(!p.bad && p.peak <= 1.f, "switch to %d bad", q);
        }
        printf("quality changes left-centre-right-left-centre x3: %d reconfigurations (want 4)\n", total);
        CHECK(total == 4, "reconfigured %d times", total);
    }
    // 9. three minutes of random knobs (out of range, NaN), switches, taps, gates and wild input
    {
        Fresh();
        srand(3);
        bv::PanelIn in = Panel(0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0);
        bool  bad  = false;
        float peak = 0;
        double t   = 0;
        int    kind = 0;
        while(t < 180)
        {
            if(rand() % 100 == 0)
                in.knob[rand() % 7] = (rand() / (float)RAND_MAX) * 1.4f - 0.2f;
            if(rand() % 20000 == 0)
                in.knob[rand() % 7] = NAN;
            if(rand() % 3000 == 0)
                in.sw[rand() % 2] = rand() % 3;
            if(rand() % 500 == 0)
                in.tap = !in.tap;
            in.gate = rand() % 50 == 0;
            if(rand() % 8000 == 0)
                kind = rand() % 5;
            gP.Update(in);
            if(gP.needs_reconfigure())
                gP.Reconfigure(gP.desired_sample_rate());
            const int n = gP.block_size();
            float     il[24], ir[24], ol[24], orr[24];
            for(int i = 0; i < n; i++)
            {
                const float w = (rand() / (float)RAND_MAX) * 2.f - 1.f;
                il[i] = kind == 0 ? 0.f : kind == 1 ? w : kind == 2 ? 3.f : kind == 3 ? (rand() % 500 ? 0.2f * w : 1e30f) : NAN;
                ir[i] = kind == 4 ? INFINITY : il[i];
            }
            gP.Process(il, ir, ol, orr, n);
            for(int i = 0; i < n; i++)
            {
                if(!std::isfinite(ol[i]) || !std::isfinite(orr[i]))
                    bad = true;
                peak = std::max(peak, std::max(std::fabs(ol[i]), std::fabs(orr[i])));
            }
            t += (double)n / gP.sample_rate();
        }
        printf("3 minutes random input: peak %.3f, bad %d, NaN caught inside %d\n", peak, bad, gP.nan_count());
        CHECK(!bad && peak <= 1.f, "random run bad %d peak %.3f", bad, peak);
        CHECK(gP.nan_count() == 0, "engine produced NaN %d times", gP.nan_count());
    }
    printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
