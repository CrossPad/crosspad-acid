// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- the synthesis: eleven 808-style drum voices and one
// acid-bass voice, plain float C++ with no platform code (the same file builds
// for the board, the simulator and the host tests). Every voice runs per
// sample in the audio callback; nothing here allocates.
#pragma once

#include <cmath>
#include <cstdint>

namespace acid {

constexpr float kPi = 3.14159265358979f;

// ── building blocks ──────────────────────────────────────────────────────

inline float fastTanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/// sin(2 pi p) for p in [0, 1): a 1024-point table with linear interpolation.
float sine01(float p);
/// Fill the sine table; once, before the first sample.
void initTables();

inline float midiHz(float m) { return 440.0f * std::exp2((m - 69.0f) * (1.0f / 12.0f)); }
/// Per-sample factor of an exponential decay to -60 dB in @p seconds.
inline float decayCoef(float seconds, float sr) { return std::exp(-6.9078f / (seconds * sr)); }

struct Noise {
    uint32_t s = 0x12345u;
    float next()
    {
        s = s * 1664525u + 1013904223u;
        return (float)(int32_t)s * (1.0f / 2147483648.0f);
    }
};

/// Topology-preserving state-variable filter (Simper): LP, BP and HP at once.
struct Svf {
    float ic1 = 0.0f, ic2 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;
    float lp = 0.0f, bp = 0.0f, hp = 0.0f;
    void set(float fc, float q, float sr)
    {
        if (fc > sr * 0.45f) fc = sr * 0.45f;
        const float g = std::tan(kPi * fc / sr);
        k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void run(float x)
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        lp = v2;
        bp = v1;
        hp = x - k * v1 - v2;
    }
    void reset() { ic1 = ic2 = 0.0f; }
};

// ── 808-style drums ──────────────────────────────────────────────────────

/// Sound of one drum voice, from the bank's 0..100 bytes.
struct DrumParams {
    float tune = 0.0f;     ///< semitones, -12..+12
    float tone = 0.5f;     ///< 0..1
    float decay = 0.5f;    ///< 0..1
    float snappy = 0.5f;   ///< 0..1
    bool variant = false;  ///< conga / claves / maracas
};

/// The six square oscillators of the hats and the cymbal, shared: computed
/// once a sample while any of them sounds (the spec's plan B).
struct Metal {
    float ph[6] = {};
    float inc[6] = {};
    void prepare(float sr)
    {
        static const float kHz[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};
        for (int i = 0; i < 6; ++i) inc[i] = kHz[i] / sr;
    }
    float next()
    {
        float s = 0.0f;
        for (int i = 0; i < 6; ++i) {
            ph[i] += inc[i];
            if (ph[i] >= 1.0f) ph[i] -= 1.0f;
            s += ph[i] < 0.5f ? 1.0f : -1.0f;
        }
        return s * (1.0f / 6.0f);
    }
};

enum Voice : uint8_t { BD, SD, LT, MT, HT, RS, CP, CB, CY, OH, CH, kVoices };

/// One drum voice: whichever of the eleven models @p kind names.
class Drum {
public:
    void prepare(Voice kind, float sr);
    /// Strike it; @p gain 0..~2 is level and accent together.
    void trigger(const DrumParams& p, float gain);
    /// Silence it at once (CH chokes OH).
    void choke() { active_ = false; }
    bool active() const { return active_; }
    /// One sample; @p metal is the shared square bank's sample (hats, cymbal).
    float next(float metal);

private:
    Voice kind_ = BD;
    float sr_ = 44100.0f;
    bool active_ = false;
    bool variant_ = false;
    float gain_ = 0.0f;
    float ph_ = 0.0f, ph2_ = 0.0f;   // oscillators
    float f0_ = 0.0f, f2_ = 0.0f;    // their pitch
    float penv_ = 0.0f, pdec_ = 0.0f;   // pitch envelope
    float env_ = 0.0f, dec_ = 0.0f;     // amplitude
    float env2_ = 0.0f, dec2_ = 0.0f;   // a second one (snare noise, cymbal tail)
    float click_ = 0.0f;
    float mix_ = 0.0f;
    uint32_t n_ = 0;                    // samples since the strike (clap bursts)
    Svf f_, f2filt_;
    Noise noise_;
};

// ── the acid bass ────────────────────────────────────────────────────────

/// The bass's sound, from the bank: every value 0..1 but tuning and delay.
struct BassParams {
    bool square = false;
    float tuning = 0.0f;   ///< semitones
    float cutoff = 0.4f, reso = 0.7f, envMod = 0.6f, decay = 0.4f, accent = 0.6f, drive = 0.3f;
};

/// One monophonic voice: a band-limited saw or square, a 4-pole ladder filter
/// with resonance (2x oversampled, saturating), a decay-only filter
/// envelope, an accent circuit whose charge builds up over close accents (the
/// "sweep"), slide (portamento, no retrigger) and drive after the VCA.
class Bass {
public:
    void prepare(float sr);
    /// A note on step: @p slide = legato from the note before (no retrigger).
    void noteOn(float midi, bool accent, bool slide, const BassParams& p);
    void gateOff() { gate_ = false; }
    /// Refresh the coefficients from the parameters; once a block.
    void update(const BassParams& p);
    float next();

private:
    float sr_ = 44100.0f;
    bool gate_ = false;
    bool square_ = false;
    float ph_ = 0.0f;
    float hz_ = 110.0f, hzTarget_ = 110.0f, glide_ = 0.0f;
    float amp_ = 0.0f, ampAtk_ = 0.0f, ampRel_ = 0.0f;
    float fenv_ = 0.0f, fdec_ = 0.0f, fdecAcc_ = 0.0f;
    bool accentNote_ = false;
    float accCap_ = 0.0f, accDec_ = 0.0f;   // the accent's capacitor: charges, leaks
    float base_ = 400.0f;                   // cutoff without the envelope, Hz
    float envOct_ = 3.0f, accAmt_ = 0.5f, k_ = 2.0f, drive_ = 1.0f, driveNorm_ = 1.0f;
    float s_[4] = {};
    float y4_ = 0.0f;
    float prevOsc_ = 0.0f;                  // the oscillator's last sample, for the 2x midpoint
    float lastFc_ = -1.0f, G_ = 0.0f;
    uint32_t fcCount_ = 0;
};

/// A mono delay line synced to the tempo, on the bass alone; its buffer is
/// the caller's (PSRAM on the board).
class Delay {
public:
    void attach(float* buf, uint32_t len) { buf_ = buf; len_ = len; }
    /// @p mode 0 off, 1 1/8, 2 dotted 1/8, 3 1/4; @p fb 0..1.
    void set(int mode, float bpm, float fb, float sr);
    float process(float x);
    void clear();

private:
    float* buf_ = nullptr;
    uint32_t len_ = 0, w_ = 0, d_ = 0;
    float fb_ = 0.0f;
    bool on_ = false;
};

} // namespace acid
