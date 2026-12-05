// Renders an audio demo of Rings for Versio through the same panel code the firmware runs (panel.h), as if
// someone were turning the knobs, flipping the switches and patching a sequencer, a gate and a drum loop.
// Build and run: see test/demo.sh. Writes a 48 kHz stereo float WAV.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../panel.h"

static uint16_t  gRev[32768];
static rv::Panel gP;

static const float SR = 48000.f;
static std::vector<float> gL, gR;
static rv::PanelIn gIn;
static float       gKnobTarget[7];
static float       gGlide = 0.f; // seconds for knob moves

// one 24-sample block
static void Block(float (*input)(size_t), bool strum)
{
    static size_t t = 0;
    const float   a = gGlide > 0.f ? 1.f - expf(-24.f / (gGlide * SR)) : 1.f;
    for(int i = 0; i < 7; i++)
        gIn.knob[i] += a * (gKnobTarget[i] - gIn.knob[i]);
    gIn.strum = strum;
    gP.Update(gIn);
    float x[24], l[24], r[24];
    for(int i = 0; i < 24; i++)
        x[i] = input ? input(t + i) : 0.f;
    gP.Process(x, l, r, 24);
    for(int i = 0; i < 24; i++)
    {
        gL.push_back(l[i] * 0.8f);
        gR.push_back(r[i] * 0.8f);
    }
    t += 24;
}

static size_t Now() { return gL.size(); }

// play for `sec` seconds, strumming at the given times (seconds from now)
static void Run(float sec, std::vector<float> strums = {}, float (*input)(size_t) = nullptr)
{
    const size_t start = Now(), end = start + (size_t)(sec * SR);
    size_t       si    = 0;
    while(Now() < end)
    {
        bool s = false;
        while(si < strums.size() && start + (size_t)(strums[si] * SR) <= Now())
        {
            s = true;
            si++;
        }
        Block(input, s);
    }
}

static float K(float midi) { return (midi - rv::kLowestNote) / rv::kSemitonesPerRange; }
static void  Model(int m) { gKnobTarget[5] = gIn.knob[5] = (m + 0.5f) / rv::kNumModels; }
static void  Set(int knob, float v, bool now = false)
{
    gKnobTarget[knob] = v;
    if(now)
        gIn.knob[knob] = v;
}

// a sequence: pitch changes and a strum on each step
static void Seq(const std::vector<float>& notes, float step, int repeats, bool strum = true)
{
    for(int r = 0; r < repeats; r++)
        for(float n : notes)
        {
            Set(0, K(n), true);
            Run(step, strum ? std::vector<float>{0.f} : std::vector<float>{});
        }
}

// ---- a little drum loop for the Audio-input section: 104 bpm kick, snare-ish noise, hats ----
static float Drums(size_t t)
{
    const float  beat = 60.f / 104.f * SR;
    const float  ph   = fmodf((float)t, beat * 4.f);
    const int    b    = (int)(ph / beat);
    const float  tb   = fmodf(ph, beat) / SR; // seconds into this beat
    const float  te   = fmodf(ph, beat * 0.5f) / SR;
    float        s    = 0.f;
    static unsigned rng = 1;
    rng               = rng * 1664525u + 1013904223u;
    const float n     = ((rng >> 9) / 4194304.f) - 1.f;
    if(b == 0 || b == 2) // kick
        s += 0.9f * sinf(2.f * (float)M_PI * (50.f * tb + 60.f * (1.f - expf(-tb * 30.f)) / 30.f)) * expf(-tb * 9.f);
    if(b == 1 || b == 3) // snare
        s += 0.5f * n * expf(-tb * 22.f);
    s += 0.15f * n * expf(-te * 80.f); // hats on eighths
    return s;
}

int main(int argc, char** argv)
{
    const char* path = argc > 1 ? argv[1] : "rings_demo.wav";
    srand(7);
    gP.Init(gRev);
    // starting panel: Structure, Brightness, Damping, Position, Fine centred
    float init[7] = {K(48), 0.4f, 0.5f, 0.6f, 0.3f, 0.5f / 12.f, 0.5f};
    for(int i = 0; i < 7; i++)
        gIn.knob[i] = gKnobTarget[i] = init[i];
    gIn.sw[0] = 0;              // 1 voice
    gIn.sw[1] = rv::EXC_GATE;   // internal exciter, strummed by Tap
    gIn.strum = false;

    std::vector<std::pair<float, const char*>> marks;
    auto Mark = [&](const char* s) { marks.push_back({Now() / SR, s}); };

    // 1. Modal, 1 voice: a plucked pentatonic line, Brightness opens up
    Mark("Modal resonator, 1 voice, Gate mode: plucked line, Brightness opening");
    Model(0);
    gGlide = 3.f;
    Set(2, 0.85f);
    Seq({45, 48, 50, 52, 55, 57, 55, 52}, 0.3f, 2);

    // 2. Modal: Structure sweep from wood to bell to glass
    Mark("Modal: Structure sweep (wood -> bell -> glass), Damping longer");
    gGlide = 4.f;
    Set(1, 0.95f);
    Set(3, 0.8f);
    Seq({45, 52, 57, 52}, 0.45f, 3);

    // 3. Sympathetic strings, 4 voices, chords via Structure
    Mark("Sympathetic strings, 4 voices: chords picked by Structure");
    Model(1);
    gIn.sw[0] = 2;
    gGlide    = 0.2f;
    Set(1, 0.25f);
    Set(2, 0.55f);
    Set(3, 0.75f);
    Set(4, 0.5f);
    for(float st : {0.25f, 0.45f, 0.65f, 0.85f})
    {
        Set(1, st);
        Seq({40, 47, 52}, 0.6f, 1);
    }

    // 4. String model, 2 voices, Note mode: a sequencer with no gate, Position moving
    Mark("String, 2 voices, Note mode: sequencer pitch only (no gate), Position sweeping");
    Model(2);
    gIn.sw[0] = 1;
    gIn.sw[1] = rv::EXC_NOTE;
    Set(1, 0.25f, true);
    Set(2, 0.6f);
    Set(3, 0.7f);
    gGlide = 5.f;
    Set(4, 0.95f);
    Seq({36, 43, 48, 46, 43, 48, 51, 50}, 0.25f, 3, false);

    // 5. FM voice
    Mark("FM voice (bonus model), 1 voice, Gate mode: Structure moves the FM ratio");
    Model(3);
    gIn.sw[0] = 0;
    gIn.sw[1] = rv::EXC_GATE;
    gGlide    = 6.f;
    Set(1, 0.2f, true);
    Set(1, 0.7f);
    Set(2, 0.5f);
    Set(3, 0.6f);
    Seq({48, 55, 51, 58, 53, 55}, 0.4f, 2);

    // 6. String and reverb: slow and spacious
    Mark("String and reverb (bonus model), 4 voices: slow plucks into the reverb");
    Model(5);
    gIn.sw[0] = 2;
    gGlide    = 0.3f;
    Set(1, 0.3f, true);
    Set(2, 0.45f);
    Set(3, 0.85f);
    Set(4, 0.7f);
    Seq({43, 50, 55, 62, 59, 55}, 0.7f, 1);
    Run(2.0f);

    // 7. Audio mode: a drum loop into the inputs strums and excites sympathetic strings
    Mark("Audio mode: a drum loop patched into In L excites sympathetic strings, 4 voices");
    Model(1);
    gIn.sw[1] = rv::EXC_AUDIO;
    gGlide    = 4.f;
    Set(0, K(40), true);
    Set(1, 0.5f, true);
    Set(2, 0.4f, true);
    Set(2, 0.8f);
    Set(3, 0.6f, true);
    Set(4, 0.5f, true);
    Run(4.6f, {}, Drums);
    Set(0, K(45), true);
    Set(1, 0.7f);
    Run(4.6f, {}, Drums);

    // 8. Disastrous Peace: string synth chords with the ensemble effect, Structure walks the chords
    Mark("Disastrous Peace (hidden string synth), ensemble effect: Structure walks through chords");
    Model(10);
    gIn.sw[1] = rv::EXC_GATE;
    gIn.sw[0] = 1;
    gGlide    = 0.05f;
    Set(0, K(43), true);
    Set(2, 0.6f, true);
    Set(3, 0.6f, true);
    Set(4, 0.5f, true);
    for(float st : {0.0f, 0.3f, 0.5f, 0.8f})
    {
        Set(1, st);
        Run(1.6f, {0.f});
    }
    Set(3, 0.2f);
    Run(3.0f);

    // fade the last second
    const size_t n = gL.size(), f = (size_t)SR;
    for(size_t i = 0; i < f; i++)
    {
        gL[n - f + i] *= 1.f - (float)i / f;
        gR[n - f + i] *= 1.f - (float)i / f;
    }

    // write float WAV
    FILE*          w     = fopen(path, "wb");
    const uint32_t data  = (uint32_t)(n * 2 * 4);
    auto           u32   = [&](uint32_t v) { fwrite(&v, 4, 1, w); };
    auto           u16   = [&](uint16_t v) { fwrite(&v, 2, 1, w); };
    fwrite("RIFF", 1, 4, w);
    u32(36 + data);
    fwrite("WAVEfmt ", 1, 8, w);
    u32(16);
    u16(3);
    u16(2);
    u32(48000);
    u32(48000 * 8);
    u16(8);
    u16(32);
    fwrite("data", 1, 4, w);
    u32(data);
    float peak = 0;
    for(size_t i = 0; i < n; i++)
    {
        fwrite(&gL[i], 4, 1, w);
        fwrite(&gR[i], 4, 1, w);
        peak = std::max(peak, std::max(std::fabs(gL[i]), std::fabs(gR[i])));
    }
    fclose(w);
    printf("%.1f s, peak %.3f\n", n / SR, peak);
    for(auto& m : marks)
        printf("%d:%02d  %s\n", (int)m.first / 60, (int)m.first % 60, m.second);
    return 0;
}
