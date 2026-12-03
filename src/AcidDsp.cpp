// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- see AcidDsp.hpp. Circuit-inspired, not circuit-exact: each
// voice takes the shape of the classic analog design (bridged-T resonators
// for the drums and toms, filtered noise for the snare and clap, six squares
// through band-passes for the metal, a saturating 4-pole ladder for the
// bass) at a cost the S3 plays twelve of in real time.
#include "AcidDsp.hpp"

#include <algorithm>

namespace acid {

namespace {

constexpr int kSineN = 1024;
float s_sine[kSineN + 1];
bool s_tables = false;

inline float polyBlep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

inline void step(float& ph, float inc)
{
    ph += inc;
    if (ph >= 1.0f) ph -= 1.0f;
}

inline float tpt(float& s, float x, float G)
{
    const float v = (x - s) * G;
    const float y = v + s;
    s = y + v;
    return y;
}

} // namespace

void initTables()
{
    if (s_tables) return;
    for (int i = 0; i <= kSineN; ++i) s_sine[i] = std::sin(2.0f * kPi * (float)i / (float)kSineN);
    s_tables = true;
}

float sine01(float p)
{
    const float x = p * (float)kSineN;
    int i = (int)x;
    const float f = x - (float)i;
    i &= kSineN - 1;
    return s_sine[i] + (s_sine[i + 1] - s_sine[i]) * f;
}

// ── drums ────────────────────────────────────────────────────────────────

void Drum::prepare(Voice kind, float sr)
{
    kind_ = kind;
    sr_ = sr;
    active_ = false;
    noise_.s = 0x9E3779B9u * (uint32_t)(kind + 1);
}

void Drum::trigger(const DrumParams& p, float gain)
{
    const float tr = std::exp2(p.tune * (1.0f / 12.0f));
    variant_ = p.variant;
    gain_ = gain;
    ph_ = ph2_ = 0.0f;
    penv_ = 0.0f;
    env_ = 1.0f;
    env2_ = 0.0f;
    click_ = 0.0f;
    n_ = 0;
    f_.reset();
    f2filt_.reset();
    switch (kind_) {
        case BD:
            f0_ = 52.0f * tr;
            penv_ = 1.0f;
            pdec_ = decayCoef(0.035f, sr_);
            dec_ = decayCoef(0.08f + p.decay * p.decay * 3.9f, sr_);   // up to 4 s: the long trap kick
            click_ = 1.0f;
            dec2_ = decayCoef(0.006f, sr_);
            f_.set(700.0f + p.tone * 7000.0f, 0.7f, sr_);
            mix_ = 0.15f + 0.6f * p.tone;
            break;
        case SD:
            f0_ = 180.0f * tr;
            f2_ = 330.0f * tr;
            dec_ = decayCoef(0.11f, sr_);
            env2_ = 1.0f;
            dec2_ = decayCoef(0.16f + 0.14f * p.snappy, sr_);
            f_.set(1200.0f + p.tone * 5500.0f, 0.7f, sr_);
            mix_ = p.snappy;
            break;
        case LT:
        case MT:
        case HT: {
            static const float kTom[3] = {85.0f, 120.0f, 170.0f}, kConga[3] = {165.0f, 245.0f, 350.0f};
            const int i = kind_ - LT;
            f0_ = (variant_ ? kConga[i] : kTom[i]) * tr;
            penv_ = variant_ ? 0.0f : 1.0f;
            pdec_ = decayCoef(0.09f, sr_);
            dec_ = decayCoef(variant_ ? 0.08f + p.decay * 0.3f : 0.15f + p.decay * 0.8f, sr_);
            break;
        }
        case RS:
            f0_ = variant_ ? 2450.0f : 500.0f;   // claves / rimshot
            f2_ = 1720.0f;
            dec_ = decayCoef(variant_ ? 0.06f : 0.025f, sr_);
            f_.set(350.0f, 0.7f, sr_);
            break;
        case CP:
            if (variant_) {   // maracas: a short hiss
                f_.set(6000.0f, 0.7f, sr_);
                dec_ = decayCoef(0.03f + p.decay * 0.08f, sr_);
            } else {          // clap: three bursts, then the tail
                f_.set(1150.0f, 1.8f, sr_);
                dec_ = decayCoef(0.012f, sr_);
                dec2_ = decayCoef(0.15f + p.decay * 0.6f, sr_);
            }
            break;
        case CB:
            f0_ = 540.0f;
            f2_ = 800.0f;
            dec_ = decayCoef(0.03f, sr_);
            env2_ = 1.0f;
            dec2_ = decayCoef(0.15f + p.decay * 0.6f, sr_);
            f_.set(900.0f, 1.6f, sr_);
            break;
        case CY:
            f_.set(8000.0f, 1.0f, sr_);
            f2filt_.set(3500.0f, 1.2f, sr_);
            dec_ = decayCoef(0.1f, sr_);
            env2_ = 1.0f;
            dec2_ = decayCoef(0.6f + p.decay * 2.4f, sr_);
            mix_ = p.tone;
            break;
        case OH:
        case CH:
            f_.set(10000.0f, 0.9f, sr_);
            f2filt_.set(7000.0f, 0.7f, sr_);
            dec_ = decayCoef(kind_ == CH ? 0.045f : 0.15f + p.decay * 0.9f, sr_);
            break;
        default:
            break;
    }
    active_ = true;
}

float Drum::next(float metal)
{
    if (!active_) return 0.0f;
    float out = 0.0f;
    switch (kind_) {
        case BD: {
            step(ph_, f0_ * (1.0f + 2.2f * penv_) / sr_);
            penv_ *= pdec_;
            f_.run(noise_.next() * click_);
            click_ *= dec2_;
            out = sine01(ph_) * env_ + f_.lp * mix_;
            break;
        }
        case SD: {
            step(ph_, f0_ / sr_);
            step(ph2_, f2_ / sr_);
            f_.run(noise_.next());
            const float body = (0.6f * sine01(ph_) + 0.4f * sine01(ph2_)) * env_;
            out = body * (1.0f - 0.45f * mix_) + f_.hp * env2_ * mix_ * 1.3f;
            env2_ *= dec2_;
            break;
        }
        case LT:
        case MT:
        case HT:
            step(ph_, f0_ * (1.0f + 0.15f * penv_) / sr_);
            penv_ *= pdec_;
            out = sine01(ph_) * env_;
            break;
        case RS:
            step(ph_, f0_ / sr_);
            if (variant_) {
                out = sine01(ph_) * env_;
            } else {
                step(ph2_, f2_ / sr_);
                f_.run(0.5f * sine01(ph_) + 0.5f * sine01(ph2_));
                out = f_.hp * env_ * 1.4f;
            }
            break;
        case CP:
            f_.run(noise_.next());
            if (variant_) {
                out = f_.hp * env_;
            } else {
                const uint32_t burst = (uint32_t)(0.011f * sr_);
                if (n_ == burst || n_ == 2 * burst) env_ = 1.0f;   // the second and third burst
                if (n_ == 3 * burst) env2_ = 1.0f;                  // and the tail
                out = f_.bp * (env_ + 0.8f * env2_) * 1.6f;
                env2_ *= dec2_;
                ++n_;
            }
            break;
        case CB: {
            step(ph_, f0_ / sr_);
            step(ph2_, f2_ / sr_);
            const float sq = ((ph_ < 0.5f ? 1.0f : -1.0f) + (ph2_ < 0.5f ? 1.0f : -1.0f)) * 0.5f;
            f_.run(sq);
            out = f_.bp * (0.6f * env_ + 0.6f * env2_) * 1.4f;
            env2_ *= dec2_;
            break;
        }
        case CY:
            f_.run(metal);
            f2filt_.run(metal);
            /* The squares' energy up there is small: the band-passes' gain
             * brings the metal level with the other voices. */
            out = (f_.bp * env_ * (0.4f + 0.6f * mix_) + (f_.bp * 0.6f + f2filt_.bp * (1.0f - mix_)) * env2_) * 4.0f;
            env2_ *= dec2_;
            break;
        case OH:
        case CH:
            f_.run(metal);
            f2filt_.run(f_.bp);
            out = f2filt_.hp * env_ * 7.0f;
            break;
        default:
            break;
    }
    env_ *= dec_;
    const bool clapPending = kind_ == CP && !variant_ && n_ <= 3 * (uint32_t)(0.011f * sr_);
    if (env_ < 1e-4f && env2_ < 1e-4f && !clapPending) active_ = false;
    return out * gain_;
}

// ── bass ─────────────────────────────────────────────────────────────────

void Bass::prepare(float sr)
{
    sr_ = sr;
    ampAtk_ = 1.0f - std::exp(-1.0f / (0.002f * sr));
    ampRel_ = decayCoef(0.008f, sr);
    glide_ = 1.0f - std::exp(-1.0f / (0.022f * sr));   // ~60 ms to the new pitch
    accDec_ = decayCoef(1.0f, sr);
    fdecAcc_ = decayCoef(0.2f, sr);
    gate_ = false;
    amp_ = fenv_ = accCap_ = 0.0f;
    for (float& s : s_) s = 0.0f;
    y4_ = 0.0f;
}

void Bass::update(const BassParams& p)
{
    square_ = p.square;
    base_ = 30.0f * std::exp2(p.cutoff * 7.0f);   // 30 Hz .. 3.8 kHz before the envelope
    envOct_ = p.envMod * 4.5f;
    accAmt_ = p.accent;
    k_ = p.reso * 4.05f;                           // self-oscillates at the top
    fdec_ = decayCoef(0.2f + p.decay * 1.8f, sr_);
    drive_ = 1.0f + p.drive * 9.0f;
    driveNorm_ = 1.0f / fastTanh(drive_);
}

void Bass::noteOn(float midi, bool accent, bool slide, const BassParams& p)
{
    hzTarget_ = midiHz(midi + p.tuning);
    if (slide && gate_) {   // legato: the pitch glides, nothing retriggers
        gate_ = true;
        return;
    }
    hz_ = hzTarget_;
    fenv_ = 1.0f;
    accentNote_ = accent;
    /* The accent capacitor charges on every accented note and leaks between
     * them: close accents build on each other -- the acid "sweep". */
    if (accent) accCap_ += (1.0f - accCap_) * 0.55f;
    gate_ = true;
}

float Bass::next()
{
    hz_ += (hzTarget_ - hz_) * glide_;
    const float dt = hz_ / sr_;
    step(ph_, dt);
    float osc;
    if (square_) {
        float ph2 = ph_ + 0.5f;
        if (ph2 >= 1.0f) ph2 -= 1.0f;
        osc = (ph_ < 0.5f ? 1.0f : -1.0f) + polyBlep(ph_, dt) - polyBlep(ph2, dt);
    } else {
        osc = 2.0f * ph_ - 1.0f - polyBlep(ph_, dt);
    }

    fenv_ *= accentNote_ ? fdecAcc_ : fdec_;
    accCap_ *= accDec_;

    /* The ladder's coefficient follows the envelopes; recomputed every 8
     * samples, smooth enough at 44.1 kHz and an eighth of the tan()s. */
    if ((++fcCount_ & 7) == 0 || lastFc_ < 0.0f) {
        float fc = base_ * std::exp2(envOct_ * fenv_ + accAmt_ * accCap_ * (accentNote_ ? 2.5f : 1.0f));
        fc = std::min(std::max(fc, 20.0f), sr_ * 0.42f);
        const float g = std::tan(kPi * fc / (2.0f * sr_));   // at the 2x rate
        G_ = g / (1.0f + g);
        lastFc_ = fc;
    }

    /* 2x oversampled: the midpoint, then the sample itself. */
    const float in[2] = {(prevOsc_ + osc) * 0.5f, osc};
    prevOsc_ = osc;
    for (float x : in) {
        const float u = fastTanh(1.3f * (x - k_ * y4_));
        const float y1 = tpt(s_[0], u, G_);
        const float y2 = tpt(s_[1], y1, G_);
        const float y3 = tpt(s_[2], y2, G_);
        y4_ = tpt(s_[3], y3, G_);
    }
    const float filt = y4_ * (1.0f + 0.3f * k_);

    if (gate_) amp_ += (1.0f - amp_) * ampAtk_;
    else       amp_ *= ampRel_;
    const float vol = amp_ * (1.0f + accAmt_ * (accentNote_ ? 0.7f : 0.0f) + 0.3f * accCap_);
    const float y = fastTanh(filt * vol * drive_) * driveNorm_;
    return y * 0.55f;
}

// ── delay ────────────────────────────────────────────────────────────────

void Delay::set(int mode, float bpm, float fb, float sr)
{
    const bool wasOn = on_;
    on_ = mode > 0 && buf_ && bpm > 0.0f;
    if (!on_) return;
    static const float kBeats[4] = {0.0f, 0.5f, 0.75f, 1.0f};
    uint32_t d = (uint32_t)(60.0f / bpm * kBeats[mode] * sr);
    if (d >= len_) d = len_ - 1;
    if (d < 1) d = 1;
    d_ = d;
    fb_ = fb * 0.85f;
    if (!wasOn) clear();   // nothing left over from the last time it was on
}

float Delay::process(float x)
{
    if (!on_) return x;
    const uint32_t r = (w_ + len_ - d_) % len_;
    const float y = buf_[r];
    buf_[w_] = x + y * fb_;
    if (++w_ >= len_) w_ = 0;
    return x + y * 0.35f;
}

void Delay::clear()
{
    if (!buf_) return;
    for (uint32_t i = 0; i < len_; ++i) buf_[i] = 0.0f;
    w_ = 0;
}

} // namespace acid
