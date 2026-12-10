// Beads for Noise Engineering Versio: panel logic.
//
// Turns the Versio's 7 knobs, 2 three-way switches and the Tap button/jack into Beads' parameters, watches the
// inputs (silence starts Beads' built-in synth, as on the real module), and runs Mutable Instruments' Beads engine.
// No libDaisy dependency, so it also builds and is tested on a computer (test/host_test.cpp).
//
// The DSP in beads/ and stmlib/ is Mutable Instruments' open-source Beads code by Emilie Gillet (MIT licence),
// unchanged, except beads/drivers/codec.h, a stand-in for the hardware driver header. This file and main.cpp are new.
//
//   Knob 1 Time, 2 Size, 3 Shape, 4 Pitch (1 V/oct, centre = no transposition), 5 Density, 6 Feedback,
//   7 Mix (dry to wet across the knob; reverb comes in over the right half)
//   Switch 1: Randomness off / some / lots (Beads' per-grain random on Time, Size, Shape and a little on Pitch)
//   Switch 2: Quality: Hi-fi (48 kHz) / Vintage digital (32 kHz, Clouds-like) / Dirty tape
//   Tap button: every press plays a grain (more while held). Hold 1 s: Freeze on/off. Tap jack: gates seed grains.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include "beads/dsp/processor.h"
#include "beads/dsp/synth.h"
#include "beads/gain_control.h"

namespace bv
{

static const int   kBlockRate       = 4000;    // Beads processes in blocks of sample_rate / 4000 frames
static const float kPitchRange      = 60.0f;   // semitones across the knob: 0 to 5 V = 1 V/oct
static const float kSilence         = 0.003f;  // input peak (about -50 dBFS) below which nothing counts as patched
static const float kSynthAfter      = 10.0f;   // seconds of silence before Beads' synth starts (as on Beads)
static const float kGateMemory      = 5.0f;    // seconds a gate on the Tap jack counts as "patched"
static const float kFreezeHold      = 1.0f;    // seconds to hold Tap to toggle Freeze

struct PanelIn
{
    float knob[7]; // 0..1, knob + CV
    int   sw[2];   // 0 left, 1 centre, 2 right
    bool  tap;     // Tap button held
    bool  gate;    // Tap jack high
};

inline float Clamp(float x, float lo, float hi)
{
    if(!(x == x))
        return lo;
    return x < lo ? lo : (x > hi ? hi : x);
}

class Panel
{
  public:
    // buffers: three blocks of 256 KB for the recording (Beads' 768 KB), reverb: 32768 uint16_t
    void Init(uint8_t* buffers[3], uint16_t* reverb)
    {
        reverb_ = reverb;
        processor_.Init(buffers, reverb);
        synth_.Init(reverb);
        media_        = beads::Processor::MEDIA_DIGITAL;
        want_media_   = beads::Processor::MEDIA_DIGITAL;
        synth_mode_   = false;
        want_synth_   = false;
        raw_peak_     = 0.f;
        nan_count_    = 0;
        sample_rate_  = 48000;
        pending_      = true; // the first Reconfigure() sets everything up
        silent_time_  = 0.f;
        gate_age_     = 1e9f;
        tap_time_     = 0.f;
        tap_was_      = false;
        hold_done_    = false;
        freeze_       = false;
        prev_seed_    = stmlib::GATE_FLAG_LOW;
        mute_         = 0;
        fade_         = 0.f;
        l_env_ = r_env_ = 0.f;
        seed_flash_   = 0.f;
        for(int i = 0; i < 7; i++)
            k_[i] = 0.f;
        first_ = true;
        Configure(48000);
    }

    // ---- reconfiguration: quality and synth mode can need a new sample rate (32 kHz for Vintage digital) ----
    // The firmware stops audio, changes the codec rate to desired_sample_rate(), calls Reconfigure(), restarts.
    bool needs_reconfigure() const { return pending_; }
    int  desired_sample_rate() const
    {
        if(want_synth_)
            return 48000;
        return want_media_ == beads::Processor::MEDIA_VINTAGE_DIGITAL ? 32000 : 48000;
    }
    int  block_size() const { return sample_rate_ / kBlockRate; }
    void Reconfigure(int sample_rate) { Configure(sample_rate); }

    // Reads the panel. Call once per block (block_size() frames), before Process().
    void Update(const PanelIn& in)
    {
        const float dt = (float)block_size() / (float)sample_rate_;
        for(int i = 0; i < 7; i++)
        {
            const float k = Clamp(in.knob[i], 0.f, 1.f);
            k_[i]         = first_ ? k : k_[i] + 0.3f * (k - k_[i]); // light smoothing against ADC noise
        }
        first_ = false;

        // switches
        const int s0 = in.sw[0] < 0 ? 0 : (in.sw[0] > 2 ? 2 : in.sw[0]);
        const int s1 = in.sw[1] < 0 ? 0 : (in.sw[1] > 2 ? 2 : in.sw[1]);
        random_      = s0;
        static const beads::Processor::Media kMedia[3] = {beads::Processor::MEDIA_DIGITAL,
                                                          beads::Processor::MEDIA_VINTAGE_DIGITAL,
                                                          beads::Processor::MEDIA_DIRTY_TAPE};
        want_media_ = kMedia[s1];
        if(synth_mode_)
            media_ = want_media_; // the synth runs at 48 kHz in every quality; only its resolution changes

        // Tap button: seed while held; held for 1 s toggles Freeze (and stops seeding for the rest of the hold)
        if(in.tap)
        {
            tap_time_ += dt;
            if(tap_time_ >= kFreezeHold && !hold_done_)
            {
                freeze_    = !freeze_;
                hold_done_ = true;
            }
        }
        else
        {
            tap_time_  = 0.f;
            hold_done_ = false;
        }
        // Beads makes grains on a rising seed. Its seed is held high ("locked") so Density runs freely; a Tap press
        // drops it for one block and raises it again, so every press makes a grain at once (and, with Density at the
        // centre, Tap alone plays grains, like Beads' SEED button).
        tap_edge_    = in.tap && !tap_was_;
        seed_button_ = in.tap && !hold_done_;
        if(tap_edge_)
            seed_flash_ = 1.f;
        tap_was_ = in.tap;

        // Tap jack: a gate seen in the last 5 s means something is patched there (Beads then derives grains from it)
        gate_       = in.gate;
        gate_age_   = in.gate ? 0.f : gate_age_ + dt;
        if(in.gate && !(prev_seed_ & stmlib::GATE_FLAG_HIGH))
            seed_flash_ = 1.f;
        seed_flash_ *= 0.995f;

        // synth mode: 10 s of silence on both inputs, as on Beads; any input brings the granular processor back
        // (as on Beads, the clock also restarts while the output is still sounding: a frozen buffer, a long tail)
        const bool silent = l_env_ < kSilence && r_env_ < kSilence && (synth_mode_ || !out_active_);
        silent_time_      = silent ? silent_time_ + dt : 0.f;
        want_synth_       = synth_mode_ ? silent_time_ > 0.f : silent_time_ >= kSynthAfter;

        if((want_synth_ != synth_mode_) || (!want_synth_ && want_media_ != media_)
           || desired_sample_rate() != sample_rate_)
            pending_ = true;
    }

    // Stereo in/out, n = block_size() frames (at most 24). Input around +/-1 (Versio full scale).
    void Process(const float* inL, const float* inR, float* outL, float* outR, size_t n)
    {
        if(n > beads::kMaxCodecBlockSize)
            n = beads::kMaxCodecBlockSize;
        // input levels (peak followers) for silence and mono detection
        float pl = 0.f, pr = 0.f;
        for(size_t i = 0; i < n; i++)
        {
            const float a = fabsf(Safe(inL[i])), b = fabsf(Safe(inR[i]));
            pl            = a > pl ? a : pl;
            pr            = b > pr ? b : pr;
        }
        const float rel = 1.f - expf(-(float)n / (0.3f * (float)sample_rate_));
        l_env_          = pl > l_env_ ? pl : l_env_ + rel * (pl - l_env_);
        r_env_          = pr > r_env_ ? pr : r_env_ + rel * (pr - r_env_);
        // only one input patched: feed it to both sides, so a mono source fills the stereo buffer
        const bool l_only = r_env_ < kSilence && l_env_ >= kSilence;
        const bool r_only = l_env_ < kSilence && r_env_ >= kSilence;

        beads::Codec::Frame raw[beads::kMaxCodecBlockSize];
        for(size_t i = 0; i < n; i++)
        {
            float l = Clamp(Safe(inL[i]), -1.f, 1.f), r = Clamp(Safe(inR[i]), -1.f, 1.f);
            if(l_only)
                r = l;
            if(r_only)
                l = r;
            raw[i].l = (int32_t)(l * 2147483000.f);
            raw[i].r = (int32_t)(r * 2147483000.f);
        }
        beads::FloatFrame fin[beads::kMaxCodecBlockSize], fout[beads::kMaxCodecBlockSize];
        const bool silent = l_env_ < kSilence && r_env_ < kSilence; // Beads' "nothing patched" for its gain control
        gain_.Process(mute_ == 0, 0, silent, silent, raw, fin, n);

        // ---- parameters ----
        static const float kRand[3]      = {0.f, -0.3f, -0.7f};  // Beads' attenuverter turned left: per-grain random
        static const float kRandPitch[3] = {0.f, -0.03f, -0.15f};
        beads::Parameters p;
        p.time.base         = k_[0];
        p.size.base         = k_[1];
        p.shape.base        = k_[2];
        p.pitch.base        = PitchSemitones(k_[3]);
        p.time.attenuverter = p.size.attenuverter = p.shape.attenuverter = kRand[random_];
        p.pitch.attenuverter = kRandPitch[random_];
        p.time.has_cv = p.size.has_cv = p.shape.has_cv = p.pitch.has_cv = false;
        p.time.cv = p.size.cv = p.shape.cv = p.pitch.cv = 0.f;
        p.monophonic_mode = false;
        beads::ModulatedParameter d;
        d.base = k_[4];
        d.cv   = 0.f;
        beads::Processor::MixParameters m;
        m.feedback      = k_[5];
        m.dry_wet       = k_[6];
        m.reverb_amount = k_[6] > 0.5f ? (k_[6] - 0.5f) * 2.f * 0.8f : 0.f;
        m.output_gate   = false;

        bool              fr[beads::kMaxCodecBlockSize];
        stmlib::GateFlags seed[beads::kMaxCodecBlockSize];
        for(size_t i = 0; i < n; i++)
        {
            fr[i]      = freeze_;
            prev_seed_ = seed[i] = stmlib::ExtractGateFlags(prev_seed_, gate_);
        }
        const stmlib::GateFlags* seed_in = gate_age_ < kGateMemory ? seed : NULL;
        const beads::SeedButtonState sb = tap_edge_     ? beads::SEED_BUTTON_STATE_OFF // one block low: the edge
                                          : seed_button_ ? beads::SEED_BUTTON_STATE_ON
                                                         : beads::SEED_BUTTON_STATE_LOCKED;
        tap_edge_ = false;

        if(synth_mode_)
            synth_.Render(sb, seed_in, fr, beads::Synth::Resolution(media_), d, p, m, fout, n);
        else
            processor_.Process(sb, seed_in, fr, d, p, m, fin, fout, n);

        // ---- output: short mute after a reconfiguration, then a fade in ----
        out_active_ = false;
        for(size_t i = 0; i < n; i++)
        {
            if(mute_ > 0)
            {
                mute_--;
                fade_ = 0.f;
            }
            else
                fade_ += (1.f - fade_) * 0.002f;
            float l = fout[i].l, r = fout[i].r;
            const float al = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
            raw_peak_      = al > raw_peak_ ? al : raw_peak_;
            if(!(l == l) || !(r == r))
            {
                l = r = 0.f; // never pass NaN on
                nan_count_++;
            }
            if(fabsf(l) > 0.01f || fabsf(r) > 0.01f)
                out_active_ = true;
            outL[i] = Clamp(l * fade_, -1.f, 1.f);
            outR[i] = Clamp(r * fade_, -1.f, 1.f);
        }
    }

    // ---- state for LEDs and tests ----
    bool  frozen() const { return freeze_; }
    bool  synth_mode() const { return synth_mode_; }
    int   media() const { return (int)media_; }
    int   randomness() const { return random_; }
    float seed_flash() const { return seed_flash_; }
    bool  gate_patched() const { return gate_age_ < kGateMemory; }
    float in_level() const { return l_env_ > r_env_ ? l_env_ : r_env_; }
    int   sample_rate() const { return sample_rate_; }
    int   nan_count() const { return nan_count_; }
    float raw_peak() const { return raw_peak_; } // largest |sample| Beads produced, before the output clamp
    float pitch_semitones() const { return PitchSemitones(k_[3]); }

    // Knob 4: 60 semitones across the knob (1 V/oct over Versio's 0 to 5 V), centre = no transposition, and the
    // knob settles exactly on semitones within +/-0.15 of one, so a sequence stays in tune.
    static float PitchSemitones(float k)
    {
        const float s = (k - 0.5f) * kPitchRange;
        const float r = floorf(s + 0.5f);
        return fabsf(s - r) < 0.15f ? r : s;
    }

  private:
    static float Safe(float x) { return (x == x && x < 1e9f && x > -1e9f) ? x : 0.f; }

    void Configure(int sample_rate)
    {
        sample_rate_ = sample_rate;
        synth_mode_  = want_synth_;
        if(!synth_mode_)
        {
            media_ = want_media_;
            processor_.Configure(media_, false);
        }
        else
            synth_.Init(reverb_); // (Beads declares Synth::Reset() but never defines it; Init does the same job)
        gain_.Init((float)sample_rate_,
                   media_ == beads::Processor::MEDIA_DIRTY_TAPE
                       ? beads::GainControl::SOFT_CLIPPING_MODE_ON
                       : (media_ == beads::Processor::MEDIA_CLEAN_TAPE ? beads::GainControl::SOFT_CLIPPING_MODE_DYNAMIC
                                                                        : beads::GainControl::SOFT_CLIPPING_MODE_OFF),
                   true);
        mute_    = sample_rate_ / 4; // 0.25 s, as Beads does after changing the codec
        pending_ = false;
    }

    uint16_t*                     reverb_ = nullptr;
    beads::Processor              processor_;
    beads::Synth                  synth_;
    beads::GainControl            gain_;
    beads::Processor::Media       media_      = beads::Processor::MEDIA_DIGITAL;
    beads::Processor::Media       want_media_ = beads::Processor::MEDIA_DIGITAL;
    bool                          synth_mode_ = false, want_synth_ = false;
    int                           sample_rate_ = 48000, random_ = 0, mute_ = 0, nan_count_ = 0;
    bool                          pending_ = true, tap_was_ = false, hold_done_ = false, freeze_ = false;
    bool                          tap_edge_ = false, seed_button_ = false, gate_ = false, first_ = true, out_active_ = false;
    float                         silent_time_ = 0.f, gate_age_ = 1e9f, tap_time_ = 0.f, fade_ = 0.f;
    float                         l_env_ = 0.f, r_env_ = 0.f, seed_flash_ = 0.f, raw_peak_ = 0.f;
    float                         k_[7];
    stmlib::GateFlags             prev_seed_ = stmlib::GATE_FLAG_LOW;
};

} // namespace bv
