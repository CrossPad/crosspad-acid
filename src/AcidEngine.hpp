// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- the audio side: one clock, the drum and bass sequencers on
// it (sample-accurate, counted in the callback), the voices and the mix.
// Plain C++: the board runs it as an IAudioNode on the render core, the host
// tests render it into a WAV.
//
// Threads: the bank (AcidModel) is written by the UI one byte or one uint16
// at a time and only read here, so no lock (spec 4.1). Everything else the UI
// asks for goes through post() -- a single-producer ring the callback drains
// at the top of each block -- and what the UI shows comes back as atomics.
#pragma once

#include "AcidDsp.hpp"
#include "AcidModel.hpp"

#include <atomic>
#include <cstdint>

namespace acid {

enum class Cmd : uint8_t { Play, Stop, Queue, SetNow, Chain, Fill, DrumHit, BassLive, Transpose };

struct Event {
    Cmd cmd;
    int16_t a = 0;   ///< pattern, voice, MIDI note, semitones, on/off
    int16_t b = 0;   ///< accent, note on
};

class Engine {
public:
    /// The bank the sequencers read, and the delay line's buffer (the
    /// caller's: PSRAM on the board; ~1.5 s at the rate given to prepare()).
    void init(acid_bank_t* bank, float* delayBuf, uint32_t delayLen);
    void prepare(float sampleRate);
    /// Adds @p frames of interleaved stereo into @p out. The audio callback.
    void render(float* out, uint32_t frames);

    /// From the UI thread only. False when the ring is full (dropped).
    bool post(const Event& e);

    // What the UI shows; any thread.
    bool playing() const { return playing_.load(std::memory_order_relaxed); }
    int step() const { return stepOut_.load(std::memory_order_relaxed); }
    int pattern() const { return patternOut_.load(std::memory_order_relaxed); }
    bool fill() const { return fillOut_.load(std::memory_order_relaxed); }
    int chainIndex() const { return chainOut_.load(std::memory_order_relaxed); }
    /// Bumped on every step / every pattern switch: what the UI polls.
    uint32_t stepSeq() const { return stepSeq_.load(std::memory_order_acquire); }
    uint32_t patternSeq() const { return patternSeq_.load(std::memory_order_acquire); }
    float peak() { return peak_.exchange(0.0f, std::memory_order_relaxed); }

private:
    static constexpr int kRing = 64;

    void drain();
    void handle(const Event& e);
    void start();
    void doStep();
    void patternEnd();
    void triggerDrum(int v, bool accent);
    float stepLen(int step) const;
    const acid_pattern_t& src() const { return bank_->pattern[fillActive_ ? ACID_PATTERNS - 1 : pattern_]; }
    BassParams bassParams() const;

    acid_bank_t* bank_ = nullptr;
    float sr_ = 44100.0f;
    Drum drums_[kVoices];
    Metal metal_;
    Bass bass_;
    Delay delay_;
    float* delayBuf_ = nullptr;
    uint32_t delayLen_ = 0;

    // the sequencer (callback only)
    bool run_ = false;
    int curStep_ = -1;
    double samplesLeft_ = 0.0;
    int pattern_ = 0;
    int queued_ = -1;
    bool chainOn_ = false;
    int chainIdx_ = 0, chainRep_ = 0;
    bool fillHeld_ = false, fillActive_ = false;
    int transpose_ = 0;
    bool prevSlide_ = false;
    uint32_t gateLeft_ = 0;   // samples to the bass gate's end; 0 = held
    bool liveBass_ = false;

    // UI -> callback
    Event ring_[kRing];
    std::atomic<uint32_t> head_{0}, tail_{0};

    // callback -> UI
    std::atomic<bool> playing_{false};
    std::atomic<int> stepOut_{-1}, patternOut_{0}, chainOut_{0};
    std::atomic<bool> fillOut_{false};
    std::atomic<uint32_t> stepSeq_{0}, patternSeq_{0};
    std::atomic<float> peak_{0.0f};
};

} // namespace acid
