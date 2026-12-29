// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- see AcidEngine.hpp.
#include "AcidEngine.hpp"

#include <algorithm>
#include <cmath>

namespace acid {

namespace {

inline float u01(uint8_t v) { return (float)v * 0.01f; }
/// A fader's 0..100 as gain: squared, so the top of the travel is where the
/// detail is (as on a mixer).
inline float fader(uint8_t v) { const float x = u01(v); return x * x; }
inline int midiOf(const acid_bstep_t& s) { return 24 + s.note + 12 * (s.oct + 1); }

constexpr float kDrumBus = 0.55f;
constexpr float kBassBus = 0.9f;

} // namespace

void Engine::init(acid_bank_t* bank, float* delayBuf, uint32_t delayLen)
{
    bank_ = bank;
    delayBuf_ = delayBuf;
    delayLen_ = delayLen;
    initTables();
}

void Engine::prepare(float sampleRate)
{
    sr_ = sampleRate > 0.0f ? sampleRate : 44100.0f;
    for (int v = 0; v < kVoices; ++v) drums_[v].prepare((Voice)v, sr_);
    metal_.prepare(sr_);
    bass_.prepare(sr_);
    delay_.attach(delayBuf_, delayLen_);
    delay_.clear();
}

bool Engine::post(const Event& e)
{
    const uint32_t h = head_.load(std::memory_order_relaxed);
    if (h - tail_.load(std::memory_order_acquire) >= (uint32_t)kRing) return false;
    ring_[h % kRing] = e;
    head_.store(h + 1, std::memory_order_release);
    return true;
}

void Engine::drain()
{
    uint32_t t = tail_.load(std::memory_order_relaxed);
    const uint32_t h = head_.load(std::memory_order_acquire);
    while (t != h) {
        handle(ring_[t % kRing]);
        ++t;
    }
    tail_.store(t, std::memory_order_release);
}

BassParams Engine::bassParams() const
{
    const acid_bass303_t& b = bank_->bass;
    BassParams p;
    p.square = b.wave != 0;
    p.tuning = (float)b.tuning;
    p.cutoff = u01(b.k[K_CUT]);
    p.reso = u01(b.k[K_RES]);
    p.envMod = u01(b.k[K_ENV]);
    p.decay = u01(b.k[K_DEC]);
    p.accent = u01(b.k[K_ACC]);
    p.drive = u01(b.k[K_DRV]);
    return p;
}

void Engine::start()
{
    run_ = true;
    curStep_ = -1;
    samplesLeft_ = 0.0;
    chainRep_ = 0;
    prevSlide_ = false;
    if (chainOn_ && bank_->chain_len) {
        chainIdx_ = 0;
        pattern_ = bank_->chain[0].pattern % ACID_PATTERNS;
        chainOut_.store(chainIdx_, std::memory_order_relaxed);
        patternOut_.store(pattern_, std::memory_order_relaxed);
        patternSeq_.fetch_add(1, std::memory_order_release);
    }
    playing_.store(true, std::memory_order_relaxed);
}

void Engine::handle(const Event& e)
{
    switch (e.cmd) {
        case Cmd::Play:
            start();
            break;
        case Cmd::Stop:
            run_ = false;
            fillActive_ = fillHeld_ = false;
            curStep_ = -1;
            bass_.gateOff();
            playing_.store(false, std::memory_order_relaxed);
            stepOut_.store(-1, std::memory_order_relaxed);
            fillOut_.store(false, std::memory_order_relaxed);
            break;
        case Cmd::Queue:
            queued_ = e.a >= 0 ? e.a % ACID_PATTERNS : -1;
            break;
        case Cmd::SetNow:
            pattern_ = e.a % ACID_PATTERNS;
            queued_ = -1;
            patternOut_.store(pattern_, std::memory_order_relaxed);
            break;
        case Cmd::Chain:
            chainOn_ = e.a != 0;
            chainIdx_ = chainRep_ = 0;
            if (chainOn_) queued_ = -1;
            break;
        case Cmd::Fill:
            fillHeld_ = e.a != 0;
            if (fillHeld_ && run_) fillActive_ = true;
            fillOut_.store(fillActive_, std::memory_order_relaxed);
            break;
        case Cmd::DrumHit:
            if (e.a >= 0 && e.a < kVoices) triggerDrum(e.a, e.b != 0);
            break;
        case Cmd::BassLive:
            if (e.b) {
                bass_.noteOn((float)e.a, false, false, bassParams());
                gateLeft_ = 0;
                liveBass_ = true;
            } else if (liveBass_) {
                bass_.gateOff();
                liveBass_ = false;
            }
            break;
        case Cmd::Transpose:
            transpose_ = e.a;
            break;
    }
}

float Engine::stepLen(int step) const
{
    const float bpm = std::max(20.0f, (float)bank_->bpm_x10 * 0.1f);
    const float l = sr_ * 60.0f / (bpm * 4.0f);
    /* Shuffle delays every second 16th: 0 % straight, 100 % a 3:1 lilt. */
    const float s = u01(bank_->shuffle) * 0.5f;
    return (step & 1) ? l * (1.0f - s) : l * (1.0f + s);
}

void Engine::triggerDrum(int v, bool accent)
{
    const uint8_t* k = bank_->kit.p[v];
    DrumParams p;
    p.tune = ((float)k[P_TUNE] - 50.0f) * (12.0f / 50.0f);
    p.tone = u01(k[P_TONE]);
    p.decay = u01(k[P_DECAY]);
    p.snappy = u01(k[P_SNAPPY]);
    p.variant = k[P_VAR] != 0;
    float gain = u01(k[P_LEVEL]);
    if (accent) gain *= 1.0f + u01(bank_->kit.accent_level) * 0.9f;
    if (v == CH) drums_[OH].choke();   // the closed hat cuts the open one
    drums_[v].trigger(p, gain);
}

void Engine::patternEnd()
{
    if (fillActive_ && !fillHeld_) fillActive_ = false;
    bool switched = false;
    if (chainOn_ && bank_->chain_len) {
        const int reps = std::max<int>(1, bank_->chain[chainIdx_ % ACID_CHAIN].repeats);
        if (++chainRep_ >= reps) {
            chainRep_ = 0;
            chainIdx_ = (chainIdx_ + 1) % std::min<int>(bank_->chain_len, ACID_CHAIN);
            pattern_ = bank_->chain[chainIdx_].pattern % ACID_PATTERNS;
            switched = true;
        }
    } else if (queued_ >= 0) {
        pattern_ = queued_;
        queued_ = -1;
        switched = true;
    }
    if (switched) {
        chainOut_.store(chainIdx_, std::memory_order_relaxed);
        patternOut_.store(pattern_, std::memory_order_relaxed);
        patternSeq_.fetch_add(1, std::memory_order_release);
    }
}

void Engine::doStep()
{
    int len = std::max<int>(1, std::min<int>(src().length, ACID_STEPS));
    if (++curStep_ >= len) {
        curStep_ = 0;
        patternEnd();
        len = std::max<int>(1, std::min<int>(src().length, ACID_STEPS));
    }
    const acid_pattern_t& p = src();
    const int i = curStep_;
    const bool accent = (p.accent >> i) & 1;

    for (int v = 0; v < kVoices; ++v) {
        if (((p.drums[v] >> i) & 1) && !acid_voice_muted(bank_, v)) triggerDrum(v, accent);
    }

    if (!liveBass_) {
        const acid_bstep_t s = p.bass[i];
        const acid_bstep_t nx = p.bass[(i + 1) % len];
        const uint32_t half = (uint32_t)(stepLen(i) * 0.5f);
        if (s.type == B_NOTE) {
            /* A slide on the step before glides into this one: legato, the
             * envelopes not retriggered. */
            bass_.noteOn((float)(midiOf(s) + transpose_), s.acc, prevSlide_, bassParams());
            prevSlide_ = s.slide;
            gateLeft_ = (s.slide || nx.type == B_TIE) ? 0 : half;
        } else if (s.type == B_TIE) {
            gateLeft_ = nx.type == B_TIE ? 0 : half;   // held through, let go half way
        } else {
            bass_.gateOff();
            prevSlide_ = false;
            gateLeft_ = 0;
        }
    }

    stepOut_.store(i, std::memory_order_relaxed);
    fillOut_.store(fillActive_, std::memory_order_relaxed);
    stepSeq_.fetch_add(1, std::memory_order_release);
}

#ifdef ACID_SHARES_KIT
constexpr float kOut = 0.6f;            // as loud as the synths it shares the kit with
#else
constexpr float kOut = 1.0f;
#endif

void Engine::render(float* out, uint32_t frames)
{
    if (!bank_) return;
    drain();

    /* Once a block: what the bank says now. */
    bass_.update(bassParams());
    const float bpm = std::max(20.0f, (float)bank_->bpm_x10 * 0.1f);
    delay_.set(bank_->bass.delay, bpm, u01(bank_->bass.delay_fb), sr_);
    const acid_mix_t& mix = bank_->mix;
    float vg[kVoices];
    for (int v = 0; v < kVoices; ++v) vg[v] = acid_voice_muted(bank_, v) ? 0.0f : fader(mix.level[v]) * kDrumBus;
    const float bassG = acid_voice_muted(bank_, ACID_VOICES) ? 0.0f : fader(mix.level[11]) * kBassBus;
    const float master = fader(mix.level[12]) * 1.6f;

    float pk = 0.0f;
    for (uint32_t n = 0; n < frames; ++n) {
        if (run_) {
            if (samplesLeft_ <= 0.0) {
                doStep();
                samplesLeft_ += stepLen(curStep_);
            }
            samplesLeft_ -= 1.0;
        }
        if (gateLeft_ && --gateLeft_ == 0) bass_.gateOff();

        float drums = 0.0f;
        const bool metal = drums_[CY].active() || drums_[OH].active() || drums_[CH].active();
        const float m = metal ? metal_.next() : 0.0f;
        for (int v = 0; v < kVoices; ++v) {
            if (drums_[v].active()) drums += drums_[v].next(m) * vg[v];
        }
        const float bass = delay_.process(bass_.next() * bassG);
        const float y = kOut * fastTanh((drums + bass) * master);
        out[n * 2] += y;
        out[n * 2 + 1] += y;
        const float a = y < 0.0f ? -y : y;
        if (a > pk) pk = a;
    }
    if (pk > peak_.load(std::memory_order_relaxed)) peak_.store(pk, std::memory_order_relaxed);
}

} // namespace acid
