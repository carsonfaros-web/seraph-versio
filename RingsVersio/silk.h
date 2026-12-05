// Silk: a smooth, gentle voice engine added to Rings for Versio (switch 1, right).
//
// Modelled on the sound of the Sdkc Instruments Helical, as measured for Seraph from a recording of it: almost pure
// sine tones, an instant start, a smooth fade all the way to silence, every note hard left or hard right, no chorus.
// Each note starts a little rounder (Brightness) and rings down to a pure sine as it fades, like a struck bar.
// A note is a sine plus at most three soft harmonics (2nd to 4th), so the wave stays round at any setting.
// Notes are played by the same strums as Rings (Tap, gates, input hits or new pitches); each strum starts a note
// (or a chord, from Structure) on the quietest of 8 voices, alternating sides.
//
//   Frequency  pitch, as in Rings (1 V/oct)
//   Structure  what each strum plays: single note (left, as on the Helical), octave, fifth, triads, sevenths,
//              open voicings (11 steps)
//   Brightness how round each note starts before it rings down to a sine: pure sine (left) to warm (right)
//   Damping    how long notes ring: about 20 s (left) to 0.15 s (right). Centre is about 1.7 s, near the Helical.
//   Position   attack: instant strike (left, as on the Helical) to a 2 s swell (right)
//   Model      Space: dry (left), then reverb, then at the far right a light ensemble shimmer as well
//   Fine       fine tune
//
// New code (not from Mutable Instruments). Uses Rings' sine table, ensemble and reverb.
#pragma once

#include <cmath>
#include <cstdint>

#include "rings/dsp/dsp.h"
#include "rings/dsp/fx/ensemble.h"
#include "rings/dsp/fx/reverb.h"
#include "rings/dsp/patch.h"
#include "rings/dsp/performance_state.h"
#include "rings/resources.h"

namespace rv
{

class Silk
{
  public:
    static const int kVoices = 8;
    static const int kChordNotes = 4;

    void Init(uint16_t* reverb_buffer)
    {
        reverb_.Init(reverb_buffer);
        ensemble_.Init(ensemble_buffer_);
        peak_ = 0.f;
        gain_ = 1.f;
        for(int v = 0; v < kVoices; v++)
        {
            Voice& vo = voice_[v];
            vo.atk = 1.f;
            vo.dec = 0.f;
            vo.amp = 0.f;
            vo.count = 1;
            for(int n = 0; n < kChordNotes; n++)
            {
                vo.phase[n] = 0.f;
                vo.freq[n] = vo.freq_target[n] = 0.001f;
            }
            vo.lfo = (float)v / kVoices;
            vo.lfo_rate = (0.17f + 0.045f * v) / rings::kSampleRate; // 0.17 to 0.4 Hz, all different
            vo.pan = v & 1 ? 1.f : 0.f; // hard left or hard right, as on the Helical
        }
        next_ = 0;
        bright_ = 0.f;
    }

    // ps.strum starts a chord on the quietest voice. space: 0..1 (the Model knob).
    void Process(const rings::PerformanceState& ps, const rings::Patch& p, float space, float* out, float* aux,
                 size_t size)
    {
        const float sr = rings::kSampleRate;
        if(ps.strum)
            Strike(ps);

        // ---- shared parameters for this block ----
        const float attack_s = 0.002f * powf(2.0f / 0.002f, p.position * p.position); // 2 ms .. 2 s
        const float decay_s  = 20.f * powf(0.15f / 20.f, p.damping);                   // 20 s .. 0.15 s
        const float a_step   = 1.f / (attack_s * sr);
        const float d_step   = 1.f / (decay_s * sr);
        const float glide    = 1.f - expf(-1.f / (0.006f * sr)); // 6 ms, no zipper on pitch moves
        const float smooth   = 1.f - expf(-1.f / (0.002f * sr)); // 2 ms, no click when a voice is reused
        bright_ += 0.05f * (p.brightness - bright_);
        const float fm_ratio = rings::SemitonesToRatio(ps.fm);

        for(size_t i = 0; i < size; i++)
            out[i] = aux[i] = 0.f;

        for(int v = 0; v < kVoices; v++)
        {
            Voice& vo = voice_[v];
            if(vo.dec <= 0.f && vo.amp < 1e-6f)
                continue; // silent voice: skip
            // a trace of vibrato (under 1 cent), so long notes are not static
            vo.lfo += vo.lfo_rate * size;
            if(vo.lfo >= 1.f)
                vo.lfo -= 1.f;
            const float vib = 1.f + 0.0005f * Sin(vo.lfo);
            // the strike: the note starts with Brightness's harmonics and rings down to a pure sine as it fades
            const float d   = vo.dec > 0.f ? vo.dec : 0.f;
            const float bri = bright_ * d * d * d; // the overtones die away faster than the note
            float       buf[rings::kMaxBlockSize];
            for(size_t i = 0; i < size; i++)
                buf[i] = 0.f;
            for(int n = 0; n < vo.count; n++)
            {
                const float f0 = vo.freq_target[n] * fm_ratio * vib;
                // eased off for high notes so the top stays pure
                const float hz = f0 * sr;
                const float b  = bri * (hz < 1200.f ? 1.f : (hz > 4000.f ? 0.f : (4000.f - hz) / 2800.f));
                const float a2 = 0.42f * b, a3 = 0.26f * b * b, a4 = 0.14f * b * b * b;
                const float norm = 1.f / sqrtf(1.f + a2 * a2 + a3 * a3 + a4 * a4);
                const float g    = (n == 0 ? 1.f : 0.72f) * norm;
                float       ph   = vo.phase[n];
                float       f    = vo.freq[n];
                for(size_t i = 0; i < size; i++)
                {
                    f += glide * (f0 - f);
                    ph += f;
                    if(ph >= 1.f)
                        ph -= 1.f;
                    const float x  = Cos(ph);
                    const float x2 = x * x;
                    // Chebyshev polynomials: cos(2t), cos(3t), cos(4t) from cos(t). The 2nd harmonic is subtracted, which
                    // rounds the top of the wave instead of making it peaky.
                    const float y = x - a2 * (2.f * x2 - 1.f) + a3 * (4.f * x2 * x - 3.f * x)
                                    - a4 * (8.f * x2 * x2 - 8.f * x2 + 1.f);
                    buf[i] += g * y;
                }
                vo.phase[n] = ph;
                vo.freq[n]  = f;
            }
            // envelope: attack ramp (smoothstep) times a cubic fade from the strike to silence, as measured on the
            // Helical; then a 2 ms smoother so reusing a voice never clicks
            const float level = 0.3f;
            const float gl = 1.f - vo.pan, gr = vo.pan;
            for(size_t i = 0; i < size; i++)
            {
                if(vo.atk < 1.f)
                    vo.atk = vo.atk + a_step > 1.f ? 1.f : vo.atk + a_step;
                if(vo.dec > 0.f)
                    vo.dec -= d_step;
                const float dd     = vo.dec > 0.f ? vo.dec : 0.f;
                const float a      = vo.atk * vo.atk * (3.f - 2.f * vo.atk);
                const float target = a * dd * dd * dd * level;
                vo.amp += smooth * (target - vo.amp);
                out[i] += buf[i] * vo.amp * gl;
                aux[i] += buf[i] * vo.amp * gr;
            }
        }

        // ---- space: reverb growing with the Model knob, plus an ensemble shimmer in the last quarter ----
        if(space > 0.75f)
        {
            ensemble_.set_amount((space - 0.75f) * 2.f);
            ensemble_.set_depth(0.3f);
            ensemble_.Process(out, aux, size);
        }
        reverb_.set_amount(0.5f * space);
        reverb_.set_time(0.5f + 0.47f * space);
        reverb_.set_diffusion(0.7f);
        reverb_.set_input_gain(0.2f);
        reverb_.set_lp(0.55f + 0.15f * (1.f - space));
        reverb_.Process(out, aux, size);
        // A clean limiter: it turns the level down instead of bending the wave (Rings' limiter soft-clips a little,
        // which would add a faint 3rd harmonic to the pure sines). A hard clip at full scale is only a safety net.
        for(size_t i = 0; i < size; i++)
        {
            const float pk = fabsf(out[i]) > fabsf(aux[i]) ? fabsf(out[i]) : fabsf(aux[i]);
            peak_ = pk > peak_ ? peak_ + 0.5f * (pk - peak_) : peak_ * 0.99995f;
            const float g = peak_ > 0.85f ? 0.85f / peak_ : 1.f;
            gain_ += (g < gain_ ? 0.05f : 0.0002f) * (g - gain_);
            out[i] = Clip(out[i] * gain_);
            aux[i] = Clip(aux[i] * gain_);
        }
    }

    // 0..1, how much is sounding (for the LED)
    float Activity() const
    {
        float a = 0.f;
        for(int v = 0; v < kVoices; v++)
            a += voice_[v].dec > 0.f ? voice_[v].dec : 0.f;
        return a / kVoices;
    }

  private:
    struct Voice
    {
        float phase[kChordNotes], freq[kChordNotes], freq_target[kChordNotes];
        int   count;
        float atk, dec, amp; // attack ramp 0..1, fade 1..0, smoothed output level
        float lfo, lfo_rate, pan;
    };

    static float Cos(float ph)
    {
        const float x = ph * 4096.f;
        int         i = (int)x;
        if(i > 4095)
            i = 4095;
        const float fr = x - (float)i;
        return rings::lut_sine[i + 1024] + fr * (rings::lut_sine[i + 1025] - rings::lut_sine[i + 1024]);
    }
    static float Clip(float x) { return x > 1.f ? 1.f : (x < -1.f ? -1.f : x); }
    static float Sin(float ph) { return Cos(ph < 0.75f ? ph + 0.25f : ph - 0.75f); }

    void Strike(const rings::PerformanceState& ps)
    {
        // chords, in semitones above the played note, from the Structure knob (rings::kNumChords = 11 steps)
        static const int8_t kChords[11][kChordNotes + 1] = {
            {1, 0},           {2, 0, 12},       {2, 0, 7},        {3, 0, 7, 12},  {3, 0, 4, 7},
            {3, 0, 3, 7},     {4, 0, 7, 12, 16}, {4, 0, 4, 7, 11}, {4, 0, 5, 7, 12}, {4, 0, 7, 14, 16},
            {4, 0, 7, 12, 19},
        };
        // the quietest voice, starting the search at the next one in turn (so sides alternate)
        int   v    = next_;
        float best = 1e9f;
        for(int i = 0; i < kVoices; i++)
        {
            const int   j = (next_ + i) % kVoices;
            const float e = voice_[j].amp + (voice_[j].atk < 1.f ? 1.f : 0.f);
            if(e < best)
            {
                best = e;
                v    = j;
            }
        }
        next_ = (v + 1) % kVoices;

        int c = ps.chord < 0 ? 0 : (ps.chord > 10 ? 10 : ps.chord);
        Voice& vo   = voice_[v];
        const bool  quiet = vo.amp < 0.002f;
        vo.count    = kChords[c][0];
        const float note = ps.tonic + ps.note;
        for(int n = 0; n < vo.count; n++)
        {
            float f = rings::SemitonesToRatio(note + kChords[c][n + 1] - 69.f) * rings::a3;
            if(f > 0.2f)
                f *= 0.5f;
            if(f > 0.2f)
                f = 0.2f;
            vo.freq_target[n] = f;
            if(quiet)
                vo.freq[n] = f; // a silent voice jumps; a sounding one glides (no click)
        }
        vo.atk = vo.amp > 0.002f ? 0.6f : 0.f; // a reused voice restarts from part-way, the smoother does the rest
        vo.dec = 1.f;
    }

    Voice               voice_[kVoices];
    int                 next_;
    float               bright_;
    uint16_t            ensemble_buffer_[4096];
    rings::Ensemble     ensemble_;
    rings::Reverb       reverb_;
    float               peak_, gain_;
};

} // namespace rv
