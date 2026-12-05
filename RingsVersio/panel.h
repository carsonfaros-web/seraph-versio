// Rings for Noise Engineering Versio: panel logic.
//
// Turns the Versio's 7 knobs, 2 three-way switches and the Tap button/jack into Rings' Patch and
// PerformanceState, and runs the Rings engines. No libDaisy dependency, so it also builds and is tested on a
// computer (test/host_test.cpp).
//
// The DSP in rings/ and stmlib/ is Mutable Instruments' open-source Rings code by Emilie Gillet (MIT licence),
// unchanged. Only this file and main.cpp are new.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "rings/dsp/dsp.h"
#include "rings/dsp/part.h"
#include "rings/dsp/string_synth_part.h"
#include "rings/dsp/strummer.h"
#include "silk.h"

namespace rings
{
void InitSineTable(); // wrap/resources.cpp: Rings' sine table, computed into RAM to save flash
}

namespace rv
{

// ---- tuning ----
// Knob 1 + its CV is the pitch. Versio CV inputs read 0 to 5 V across the knob's full range, so 60 semitones
// over the range is 1 V per octave. Knob fully left with 0 V in is kLowestNote (MIDI 24 = C1, 32.7 Hz).
// If a sequencer's octaves come out slightly wide or narrow, adjust kSemitonesPerRange (60 = exact 1 V/oct
// if the input really spans 5 V); if everything is a little sharp or flat, use the Fine knob or kLowestNote.
static const float kSemitonesPerRange = 60.0f;
static const float kLowestNote        = 24.0f;
static const float kFineRange         = 1.0f; // Fine knob: +/- this many semitones

// Exciter modes (switch 2)
enum Exciter
{
    EXC_AUDIO = 0, // left: the audio inputs excite the resonator; loud hits in the input strum
    EXC_GATE  = 1, // centre: internal exciter, strummed by the Tap button or a gate on the Tap jack
    EXC_NOTE  = 2, // right: internal exciter, also strummed by every new pitch on knob 1's CV
};

static const int kNumModels = 12; // 6 Rings models + 6 Disastrous Peace (string synth) effects

struct PanelIn
{
    float knob[7];  // 0..1, knob + CV as libDaisy reads them
    int   sw[2];    // 0 left, 1 centre, 2 right
    bool  strum;    // rising edge on the Tap button or the Tap jack this block
};

// Step selector with hysteresis, so a knob resting on a boundary does not flutter.
inline int Step(float pos, int n, int cur)
{
    const float f = pos * (float)n;
    if(cur >= 0 && f > (float)cur - 0.15f && f < (float)(cur + 1) + 0.15f)
        return cur;
    int i = (int)f;
    return i < 0 ? 0 : (i > n - 1 ? n - 1 : i);
}

inline float Clamp(float x, float lo, float hi)
{
    if(!(x == x)) // NaN
        return lo;
    return x < lo ? lo : (x > hi ? hi : x);
}

class Panel
{
  public:
    // reverb_buffer: 32768 uint16_t, shared by both engines (only one runs at a time).
    void Init(uint16_t* reverb_buffer)
    {
        rings::InitSineTable();
        reverb_buffer_ = reverb_buffer;
        std::memset(reverb_buffer_, 0, 32768 * sizeof(uint16_t));
        part_.Init(reverb_buffer_);
        string_synth_.Init(reverb_buffer_);
        silk_.Init(reverb_buffer_);
        strummer_.Init(0.01f, rings::kSampleRate / rings::kMaxBlockSize);
        first_     = true;
        model_     = 0;
        polyphony_ = 1;
        silk_on_   = false;
        engine_    = -1;
        space_     = 0.f;
        shape_     = 0.f;
        exciter_   = EXC_GATE;
        chord_     = 0;
        in_level_  = 0.f;
        for(int i = 0; i < 4; i++)
            lp_[i] = 0.f;
        strummed_ = false;
        pending_strum_ = false;
        ApplyModel(false);
    }

    // Reads the panel. Call once per block of at most rings::kMaxBlockSize samples, before Process().
    void Update(const PanelIn& in)
    {
        float k[7];
        for(int i = 0; i < 7; i++)
            k[i] = Clamp(in.knob[i], 0.f, 1.f);

        // ---- switches. Switch 1: 1 voice, 4 voices, or Silk (the Helical-style engine in silk.h) ----
        static const int kPoly[3] = {1, 4, 4};
        const int        s0       = in.sw[0] < 0 ? 0 : (in.sw[0] > 2 ? 2 : in.sw[0]);
        const int        s1       = in.sw[1] < 0 ? 0 : (in.sw[1] > 2 ? 2 : in.sw[1]);
        silk_on_                  = s0 == 2;
        if(kPoly[s0] != polyphony_ || first_)
        {
            polyphony_ = kPoly[s0];
            part_.set_polyphony(polyphony_);
            string_synth_.set_polyphony(polyphony_);
        }
        exciter_ = s1;

        // ---- knob 6: model (Rings), or Space (Silk) ----
        const int m = Step(k[5], kNumModels, first_ ? -1 : model_);
        if(m != model_ || first_)
            model_ = m;
        // in Silk: knob 6 is the shape type, knob 7 is Space (smoothed so a sweep has no steps)
        shape_ = first_ ? k[5] : shape_ + 0.05f * (k[5] - shape_);
        space_ = first_ ? k[6] : space_ + 0.02f * (k[6] - space_);
        ApplyModel(true);

        // ---- knobs 2 to 5: Structure, Brightness, Damping, Position. Smoothed like Rings' CV inputs. ----
        static const float kLp[4] = {0.1f, 0.1f, 0.05f, 0.01f};
        for(int i = 0; i < 4; i++)
        {
            if(first_)
                lp_[i] = k[1 + i];
            else
                lp_[i] += kLp[i] * (k[1 + i] - lp_[i]);
        }
        patch_.structure  = Clamp(lp_[0], 0.f, 0.9995f);
        patch_.brightness = Clamp(lp_[1], 0.f, 1.f);
        patch_.damping    = Clamp(lp_[2], 0.f, 1.f);
        patch_.position   = Clamp(lp_[3], 0.f, 1.f);

        // Chord (sympathetic strings and Disastrous Peace) from the raw Structure value, with hysteresis, as Rings.
        {
            const float chord = k[1] * (float)(rings::kNumChords - 1);
            const float hyst  = chord - (float)chord_ > 0.f ? -0.1f : 0.1f;
            int         c     = (int)(chord + hyst + 0.5f);
            chord_            = c < 0 ? 0 : (c > rings::kNumChords - 1 ? rings::kNumChords - 1 : c);
        }

        // ---- knob 1: pitch (1 V/oct through its CV). Goes to Rings' V/Oct path, so each voice keeps the note
        //      it was strummed on while the next one tracks the knob, as on the real module. ----
        ps_.note  = k[0] * kSemitonesPerRange;
        ps_.tonic = kLowestNote;
        // ---- knob 7: Fine tune, applied to every voice at once (centre is in tune, small dead zone) ----
        {
            float f = (k[6] - 0.5f) * 2.f;
            f       = std::fabs(f) < 0.04f ? 0.f : (f > 0.f ? f - 0.04f : f + 0.04f) / 0.96f;
            ps_.fm  = f * kFineRange;
        }
        ps_.chord = chord_;

        // ---- exciter and strum ----
        ps_.internal_exciter = exciter_ != EXC_AUDIO;
        ps_.internal_note    = exciter_ != EXC_NOTE; // in Note mode, pitch changes count as a strum
        ps_.internal_strum   = exciter_ != EXC_GATE; // in Gate mode, only the Tap button/jack strums
        ps_.strum            = false;
        pending_strum_       = pending_strum_ || in.strum;
        first_               = false;
    }

    // in: mono audio input (In L + In R mixed), out/aux: Rings' odd and even outputs. size <= kMaxBlockSize.
    void Process(const float* in, float* out, float* aux, size_t size)
    {
        if(size > rings::kMaxBlockSize)
            size = rings::kMaxBlockSize;
        float x[rings::kMaxBlockSize];
        if(exciter_ == EXC_AUDIO)
        {
            // Rings' input noise gate, so an idle input does not hiss through the resonator.
            const float kNoiseGateThreshold = 0.00003f;
            for(size_t i = 0; i < size; ++i)
            {
                float s = in ? in[i] : 0.f;
                s = (s == s) ? Clamp(s, -2.f, 2.f) : 0.f; // hot or broken input (NaN, inf) cannot blow it up
                const float error = s * s - in_level_;
                in_level_ += error * (error > 0.0f ? 0.1f : 0.0001f);
                const float gain = in_level_ <= kNoiseGateThreshold ? (1.0f / kNoiseGateThreshold) * in_level_
                                                                     : 1.0f;
                x[i] = gain * s;
            }
        }
        else
        {
            std::fill(&x[0], &x[size], 0.f);
            in_level_ = 0.f;
        }

        const bool tap             = pending_strum_; // the Tap button/jack always strums, once
        pending_strum_             = false;
        rings::PerformanceState ps = ps_;
        ps.strum                   = tap;
        if(silk_on_)
        {
            strummer_.Process(exciter_ == EXC_AUDIO ? x : NULL, size, &ps);
            ps.strum = ps.strum || tap;
            ps.fm = 0.f; // knob 7 is Space in Silk
            silk_.Process(ps, patch_, space_, shape_, out, aux, size);
        }
        else if(model_ >= 6)
        {
            strummer_.Process(NULL, size, &ps);
            ps.strum = ps.strum || tap;
            string_synth_.Process(ps, patch_, x, out, aux, size);
        }
        else
        {
            strummer_.Process(exciter_ == EXC_AUDIO ? x : NULL, size, &ps);
            ps.strum = ps.strum || tap;
            part_.Process(ps, patch_, x, out, aux, size);
        }
        strummed_ = strummed_ || ps.strum;
        for(size_t i = 0; i < size; ++i)
        {
            if(!(out[i] == out[i]) || !(aux[i] == aux[i]))
            {
                // should never happen; recover instead of locking up on NaN
                Init(reverb_buffer_);
                std::fill(&out[0], &out[size], 0.f);
                std::fill(&aux[0], &aux[size], 0.f);
                return;
            }
        }
    }

    int  model() const { return model_; }
    bool silk() const { return silk_on_; }
    float space() const { return space_; }
    float shape() const { return shape_; }
    int  polyphony() const { return polyphony_; }
    int  exciter() const { return exciter_; }
    int  chord() const { return chord_; }
    bool easter_egg() const { return model_ >= 6; }
    // true once since the last call if a strum happened (for the LED)
    bool TakeStrum()
    {
        const bool s = strummed_;
        strummed_    = false;
        return s;
    }
    const rings::Patch&            patch() const { return patch_; }
    const rings::PerformanceState& state() const { return ps_; }

  private:
    // engine 0: Rings' Part, 1: Disastrous Peace, 2: Silk. They share the reverb memory: when the engine changes it is
    // cleared, so the other engine's leftovers do not burst out.
    void ApplyModel(bool clear_on_change)
    {
        const int e = silk_on_ ? 2 : (model_ >= 6 ? 1 : 0);
        if(e != engine_)
        {
            if(clear_on_change || engine_ < 0)
                std::memset(reverb_buffer_, 0, 32768 * sizeof(uint16_t));
            engine_ = e;
        }
        if(model_ < 6)
            part_.set_model(static_cast<rings::ResonatorModel>(model_));
        else
            string_synth_.set_fx(static_cast<rings::FxType>(model_ - 6));
    }

    rings::Part             part_;
    rings::StringSynthPart  string_synth_;
    rings::Strummer         strummer_;
    Silk                    silk_;
    rings::Patch            patch_;
    rings::PerformanceState ps_;
    uint16_t*               reverb_buffer_;
    float                   lp_[4];
    float                   in_level_;
    int                     model_, polyphony_, exciter_, chord_, engine_;
    bool                    silk_on_;
    float                   space_, shape_;
    bool                    first_, pending_strum_, strummed_;
};

} // namespace rv
