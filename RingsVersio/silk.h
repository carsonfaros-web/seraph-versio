// Silk: a smooth, gentle voice engine added to Rings for Versio (switch 1, right).
//
// Modelled on the sound of the Sdkc Instruments Helical, as measured for Seraph from a recording of it: almost pure
// sine tones, an instant start, a smooth fade all the way to silence, every note hard left or hard right, no chorus.
// Each note starts a little rounder (Brightness) and rings down to a pure sine as it fades, like a struck bar.
// Notes are played by the same strums as Rings (Tap, gates, input hits or new pitches); each strum starts a note
// (or a chord, from Structure) on the quietest of 8 voices, alternating sides.
//
//   Frequency  pitch, as in Rings (1 V/oct)
//   Structure  what each strum plays: single note (left, as on the Helical), octave, fifth, triads, sevenths,
//              open voicings (11 steps)
//   Brightness Shape amount: how much each note is folded or shaped at its start, before it rings down to a pure
//              sine as it fades (like a lowpass gate). Fully left is a pure sine throughout.
//   Damping    how long notes ring: about 20 s (left) to 0.15 s (right). Centre is about 1.7 s, near the Helical.
//   Position   attack: instant strike (left, as on the Helical) to a 2 s swell (right)
//   Model      Shape type, morphing smoothly between neighbours: round, sine fold, triangle fold, saturate,
//              hard clip, rectify, harmonic sweep, phase distortion, bit crush
//   Fine       Space: dry (left), then reverb, then at the far right a light ensemble shimmer as well
//              (Silk has no fine tune; pitch CV on knob 1 still tracks)
// Every shape type and amount is levelled to the loudness of a plain sine.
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
    static const int kShapes     = 9;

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
        next_      = 0;
        bright_    = 0.f;
        shape_pos_ = 0.f;
        // Loudness trims: the RMS of each shape at 9 amounts, so every type and amount plays at the level of a sine.
        for(int t = 0; t < kShapes; t++)
            for(int a = 0; a < 9; a++)
            {
                double e = 0;
                for(int k = 0; k < 2048; k++)
                {
                    const float y = Shape(t, (k + 0.5f) / 2048.f, a / 8.f, 8);
                    e += (double)y * y;
                }
                float r = (float)std::sqrt(e / 2048.0);
                float g = r > 1e-4f ? 0.7071f / r : 1.f;
                trim_[t][a] = g < 0.25f ? 0.25f : (g > 4.f ? 4.f : g);
            }
    }

    // ps.strum starts a chord on the quietest voice. space: 0..1 (the Model knob).
    // shape: 0..1, the shaper type (the Model knob), morphing through the kShapes types
    void Process(const rings::PerformanceState& ps, const rings::Patch& p, float space, float shape, float* out,
                 float* aux, size_t size)
    {
        shape_pos_ = (shape < 0.f ? 0.f : (shape > 1.f ? 1.f : shape)) * (float)(kShapes - 1);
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
            // shape type, morphing between neighbours: t0 and t1 with mix tf
            const int   t0 = (int)shape_pos_;
            const int   t1 = t0 + 1 > kShapes - 1 ? kShapes - 1 : t0 + 1;
            const float tf = shape_pos_ - (float)t0;
            for(int n = 0; n < vo.count; n++)
            {
                const float f0 = vo.freq_target[n] * fm_ratio * vib;
                const float hz = f0 * sr;
                // anti-aliasing: shapes that add many harmonics are eased off on high notes
                const float lim = hz < 1200.f ? 1.f : (hz > 4000.f ? 0.f : (4000.f - hz) / 2800.f);
                const float amt = bri * lim;
                const int   nmax = hz > 1.f ? (int)(18000.f / hz) : 8;  // Chebyshev sweep: highest harmonic allowed
                const float g0   = (n == 0 ? 1.f : 0.72f) * Trim(t0, amt);
                const float g1   = (n == 0 ? 1.f : 0.72f) * Trim(t1, amt);
                float       ph   = vo.phase[n];
                float       f    = vo.freq[n];
                for(size_t i = 0; i < size; i++)
                {
                    f += glide * (f0 - f);
                    ph += f;
                    if(ph >= 1.f)
                        ph -= 1.f;
                    float y = g0 * Shape(t0, ph, amt, nmax);
                    if(tf > 0.001f && t1 != t0)
                        y += tf * (g1 * Shape(t1, ph, amt, nmax) - y);
                    buf[i] += y;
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
    float Trim(int t, float amt) const
    {
        const float x = (amt < 0.f ? 0.f : (amt > 1.f ? 1.f : amt)) * 8.f;
        int         i = (int)x;
        if(i > 7)
            i = 7;
        return trim_[t][i] + (x - (float)i) * (trim_[t][i + 1] - trim_[t][i]);
    }

    static float Fract(float x) { return x - (float)(int)x; }

    // One sample of shape t for phase ph (0..1) at amount a (0..1). At a = 0 every shape is the plain cosine.
    static float Shape(int t, float ph, float a, int nmax)
    {
        const float x = Cos(ph);
        if(a < 1e-4f)
            return x;
        switch(t)
        {
            case 0: // Round: 2nd to 4th harmonics falling away fast (Chebyshev), the 2nd subtracted to round the top
            {
                const float a2 = 0.42f * a, a3 = 0.26f * a * a, a4 = 0.14f * a * a * a, x2 = x * x;
                return x - a2 * (2.f * x2 - 1.f) + a3 * (4.f * x2 * x - 3.f * x) - a4 * (8.f * x2 * x2 - 8.f * x2 + 1.f);
            }
            case 1: // Sine fold, West Coast style: sin(g x), the wave folds over itself more and more
            {
                const float th = 0.5f + 3.5f * a; // in half turns: up to 3.5 folds
                float       q  = 0.25f * th * x;  // sin(pi * th * x / 2) as a phase in turns
                q              = q < 0.f ? q + 1.f + (float)(int)(-q) : q;
                return Sin(Fract(q));
            }
            case 2: // Triangle fold, Serge style: the wave reflects off +/-1
            {
                float v = x * (1.f + 5.f * a) + 1.f;
                v       = v - 4.f * (float)(int)(v * 0.25f);
                if(v < 0.f)
                    v += 4.f;
                return v < 2.f ? v - 1.f : 3.f - v;
            }
            case 3: // Saturation: a soft tanh-like curve, toward a rounded square
            {
                float v = x * (1.f + 12.f * a);
                if(v > 3.f)
                    v = 3.f;
                if(v < -3.f)
                    v = -3.f;
                return v * (27.f + v * v) / (27.f + 9.f * v * v);
            }
            case 4: // Hard clip: toward a square
            {
                const float v = x * (1.f + 12.f * a);
                return v > 1.f ? 1.f : (v < -1.f ? -1.f : v);
            }
            case 5: // Rectify: folds the bottom half up, toward an octave higher (even harmonics)
            {
                const float r = 2.f * (x < 0.f ? -x : x) - 1.2732f; // full-wave rectified, DC removed
                return (1.f - a) * x + a * 1.5f * r;
            }
            case 6: // Harmonic sweep (Chebyshev): glides through harmonics 1 to 8, each one a pure sine
            {
                float n = 1.f + 7.f * a;
                if(n > (float)nmax)
                    n = (float)(nmax < 1 ? 1 : nmax);
                const int   n0 = (int)n;
                const float nf = n - (float)n0;
                const float y0 = Cos(Fract(ph * (float)n0));
                return nf > 0.f ? y0 + nf * (Cos(Fract(ph * (float)(n0 + 1))) - y0) : y0;
            }
            case 7: // Phase distortion, Casio CZ style: bends the phase, from sine toward a saw
            {
                const float d = 0.5f - 0.47f * a;
                const float q = ph < d ? ph * 0.5f / d : 0.5f + (ph - d) * 0.5f / (1.f - d);
                return Cos(q);
            }
            default: // Bit crush: fewer and fewer levels, from 128 down to 2 steps
            {
                const float L = 1.f + 127.f * (1.f - a) * (1.f - a);
                const float v = x * L;
                return (float)(int)(v + (v >= 0.f ? 0.5f : -0.5f)) / L;
            }
        }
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
    float               bright_, shape_pos_;
    float               trim_[kShapes][9];
    uint16_t            ensemble_buffer_[4096];
    rings::Ensemble     ensemble_;
    rings::Reverb       reverb_;
    float               peak_, gain_;
};

} // namespace rv
