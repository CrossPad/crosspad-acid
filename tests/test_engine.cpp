// SPDX-License-Identifier: GPL-3.0-or-later
// Host test of the ACID engine: the factory bank played for a few bars, every
// voice struck alone, the chain and a queued switch, and the bank through
// bank.json and back. No device, no LVGL:
//   c++ -std=c++17 -O2 -I../src -I<ArduinoJson>/src ../src/AcidModel.cpp \
//       ../src/AcidDsp.cpp ../src/AcidEngine.cpp ../src/AcidStore.cpp \
//       ../src/AcidFeed.cpp \
//       test_engine.cpp -o test_engine && ./test_engine [out.wav]
// Exit 0 = passed. With a path, the groove is written there to listen to.
#include "AcidEngine.hpp"
#include "AcidFeed.hpp"
#include "AcidStore.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int failures = 0;
void check(bool ok, const char* what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

struct Stats {
    float peak = 0.0f;
    double rms = 0.0;
    bool finite = true;
};

Stats render(acid::Engine& e, std::vector<float>& out, uint32_t frames)
{
    const size_t at = out.size();
    frames = (frames + 63) / 64 * 64;   // whole blocks: the last one stays inside the vector
    out.resize(at + frames * 2, 0.0f);
    for (uint32_t done = 0; done < frames; done += 64) e.render(&out[at + done * 2], 64);
    Stats s;
    double sum = 0.0;
    for (size_t i = at; i < out.size(); ++i) {
        const float v = out[i];
        if (!std::isfinite(v)) s.finite = false;
        s.peak = std::max(s.peak, std::fabs(v));
        sum += (double)v * v;
    }
    s.rms = std::sqrt(sum / (double)(out.size() - at));
    return s;
}

void writeWav(const char* path, const std::vector<float>& st, uint32_t sr)
{
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)st.size(), bytes = n * 2;
    auto u32 = [f](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [f](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(sr); u32(sr * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (float v : st) { const int16_t s = (int16_t)std::lround(std::max(-1.0f, std::min(1.0f, v)) * 32767.0f); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

/* The live view's bytes (AcidFeed): there and back, and nothing that is not
 * whole and in range gets in. */
void testFeed()
{
    static acid_bank_t a, b, keep;
    acid_bank_factory(&a);
    a.bass.tuning = -12;
    a.mix.mute = 0x0FFF;
    a.mix.solo_bass = true;
    acid_bstep_set_semis(&a.pattern[9].bass[4], ACID_SEMIS_MIN);
    a.pattern[9].bass[4].type = B_NOTE;
    static uint8_t m[acid::kBankBytes + 1], n[acid::kBankBytes];
    const size_t len = acid::encodeBank(a, m);
    check(len <= acid::kBankBytes, "feed: the bank fits its buffer");
    check(acid::decodeBank(m, len, b) && acid::encodeBank(b, n) == len && std::memcmp(m, n, len) == 0 &&
              b.bass.tuning == -12 && b.mix.mute == 0x0FFF && acid_bstep_semis(b.pattern[9].bass[4]) == ACID_SEMIS_MIN,
          "feed: the bank there and back");

    acid_bank_factory(&keep);
    keep.bpm_x10 = 999;
    b = keep;
    bool cut = false;
    for (size_t l = 0; l < len; ++l) cut |= acid::decodeBank(m, l, b);
    cut |= acid::decodeBank(m, len + 1, b);
    check(!cut && std::memcmp(&b, &keep, sizeof b) == 0, "feed: a bank cut short or too long is dropped, untouched");

    bool in = false;
    auto bad = [&](void (*spoil)(acid_bank_t&)) {
        static acid_bank_t x;
        x = a;
        spoil(x);
        in |= acid::decodeBank(n, acid::encodeBank(x, n), b);
    };
    bad([](acid_bank_t& x) { x.name[7] = 'x'; });
    bad([](acid_bank_t& x) { x.bpm_x10 = 599; });
    bad([](acid_bank_t& x) { x.bpm_x10 = 2001; });
    bad([](acid_bank_t& x) { x.shuffle = 101; });
    bad([](acid_bank_t& x) { x.swing_res = 2; });
    bad([](acid_bank_t& x) { x.kit.p[10][P_LEVEL] = 101; });
    bad([](acid_bank_t& x) { x.kit.p[2][P_VAR] = 2; });
    bad([](acid_bank_t& x) { x.kit.accent_level = 101; });
    bad([](acid_bank_t& x) { x.bass.wave = 2; });
    bad([](acid_bank_t& x) { x.bass.tuning = 13; });
    bad([](acid_bank_t& x) { x.bass.tuning = -13; });
    bad([](acid_bank_t& x) { x.bass.k[K_DRV] = 101; });
    bad([](acid_bank_t& x) { x.bass.delay = 4; });
    bad([](acid_bank_t& x) { x.bass.delay_fb = 101; });
    bad([](acid_bank_t& x) { x.mix.level[12] = 101; });
    bad([](acid_bank_t& x) { x.mix.mute = 0x1000; });
    bad([](acid_bank_t& x) { x.mix.group_mute = 8; });
    bad([](acid_bank_t& x) { x.pattern[0].length = 0; });
    bad([](acid_bank_t& x) { x.pattern[15].length = 17; });
    bad([](acid_bank_t& x) { x.pattern[3].bass[0].note = 13; });
    bad([](acid_bank_t& x) { x.pattern[3].bass[0].oct = 2; });
    bad([](acid_bank_t& x) { x.pattern[3].bass[0].type = 3; });
    bad([](acid_bank_t& x) { x.chain_len = 1; x.chain[0].pattern = 16; });
    bad([](acid_bank_t& x) { x.chain_len = 1; x.chain[0].repeats = 0; });
    bad([](acid_bank_t& x) { x.chain_len = 1; x.chain[0].repeats = 17; });
    check(!in && std::memcmp(&b, &keep, sizeof b) == 0, "feed: every bank field out of range drops it");

    acid::View v, w;
    v.flags = acid::View::kPlaying | acid::View::kEdit;
    v.tab = 3; v.voice = 10; v.sel8 = -1; v.queued = -1; v.step = 15; v.oct = -1; v.trsp = -9; v.held = 0x9001;
    v.fk = 13; v.fi = 12; v.fpos = 30; v.steps = 200; v.popup = true; v.pct = 100; v.stepAge = 7; v.blinkMs = 499;
    std::snprintf(v.label, sizeof v.label, "%s", "CH \xC2\xB7 LEVEL");
    std::snprintf(v.value, sizeof v.value, "%s", "-12");
    static uint8_t s[acid::kViewBytes + 1], t[acid::kViewBytes];
    const size_t sl = acid::encodeView(v, s);
    check(acid::decodeView(s, sl, w) && acid::encodeView(w, t) == sl && std::memcmp(s, t, sl) == 0 && w.sel8 == -1 &&
              w.trsp == -9 && std::strcmp(w.label, v.label) == 0,
          "feed: the screen there and back");
    cut = false;
    for (size_t l = 0; l < sl; ++l) cut |= acid::decodeView(s, l, w);
    cut |= acid::decodeView(s, sl + 1, w);
    check(!cut, "feed: a screen cut short or too long is dropped");
    in = false;
    auto badv = [&](void (*spoil)(acid::View&)) {
        acid::View x = v;
        spoil(x);
        in |= acid::decodeView(t, acid::encodeView(x, t), w);
    };
    badv([](acid::View& x) { x.flags = 1024; });
    badv([](acid::View& x) { x.tab = 4; });
    badv([](acid::View& x) { x.voice = 11; });
    badv([](acid::View& x) { x.sel8 = P_COUNT; });
    badv([](acid::View& x) { x.sel8 = -2; });
    badv([](acid::View& x) { x.k3 = K_COUNT; });
    badv([](acid::View& x) { x.bsel = 16; });
    badv([](acid::View& x) { x.pat = 16; });
    badv([](acid::View& x) { x.queued = 16; });
    badv([](acid::View& x) { x.step = -2; });
    badv([](acid::View& x) { x.step = 16; });
    badv([](acid::View& x) { x.ci = ACID_CHAIN; });
    badv([](acid::View& x) { x.ms = 13; });
    badv([](acid::View& x) { x.oct = 2; });
    badv([](acid::View& x) { x.trsp = 13; });
    badv([](acid::View& x) { x.fk = 14; });
    badv([](acid::View& x) { x.fi = 16; });
    badv([](acid::View& x) { x.fpos = 40; });
    badv([](acid::View& x) { x.cur8 = 16; });
    badv([](acid::View& x) { x.pct = 101; });
    badv([](acid::View& x) { x.blinkMs = 500; });
    badv([](acid::View& x) { x.value[0] = '\n'; });
    check(!in, "feed: every screen field out of range drops it");
    s[0] = 'B';
    check(!acid::decodeView(s, sl, w), "feed: another kind is not a screen");
    s[0] = 'S'; s[1] = 2;
    m[1] = 2;
    check(!acid::decodeView(s, sl, w) && !acid::decodeBank(m, len, b), "feed: another version is dropped");
}

} // namespace

int main(int argc, char** argv)
{
    constexpr uint32_t sr = 44100;
    static acid_bank_t bank;
    acid_bank_factory(&bank);
    std::vector<float> delay(sr * 3 / 2);
    acid::Engine e;
    e.init(&bank, delay.data(), (uint32_t)delay.size());
    e.prepare((float)sr);

    std::vector<float> groove;
    e.post({acid::Cmd::Play});
    const uint32_t bar = (uint32_t)(sr * 60.0 / 124.0 * 4.0);
    const auto t0 = std::chrono::steady_clock::now();
    Stats s = render(e, groove, bar * 4);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    check(s.finite, "groove: every sample finite");
    check(s.peak > 0.2f && s.peak <= 1.0f, "groove: loud enough, never past full scale");
    check(s.rms > 0.03, "groove: not silence");
    check(e.playing() && e.pattern() == 0, "groove: playing pattern 01");
    std::printf("     4 bars rendered in %.1f ms (%.0fx real time on this host), peak %.2f rms %.3f\n",
                sec * 1e3, (bar * 4.0 / sr) / sec, s.peak, s.rms);

    /* A queued pattern takes over at the end of the bar, not before. */
    e.post({acid::Cmd::Queue, 2});
    render(e, groove, bar / 2);
    check(e.pattern() == 0, "queue: still 01 half a bar on");
    render(e, groove, bar);
    check(e.pattern() == 2, "queue: 03 after the bar line");

    /* The chain walks {01 x2, 02 x2, 03, 04}. */
    e.post({acid::Cmd::Stop});
    e.post({acid::Cmd::Chain, 1});
    e.post({acid::Cmd::Play});
    std::vector<float> chain;
    render(e, chain, bar * 2 + bar / 2);
    check(e.pattern() == 1 && e.chainIndex() == 1, "chain: 02 after two bars of 01");

    /* Each drum voice struck alone sounds and dies away. */
    e.post({acid::Cmd::Stop});
    e.post({acid::Cmd::Chain, 0});
    std::vector<float> scratch;
    render(e, scratch, sr / 2);   // let everything ring out
    for (int v = 0; v < acid::kVoices; ++v) {
        scratch.clear();
        e.post({acid::Cmd::DrumHit, (int16_t)v, 0});
        const Stats hit = render(e, scratch, sr / 4);
        scratch.clear();
        render(e, scratch, sr * 4);
        const Stats tail = render(e, scratch, sr / 4);
        char what[48];
        std::snprintf(what, sizeof what, "voice %d: sounds (peak %.2f), then silence", v, hit.peak);
        check(hit.finite && hit.peak > 0.01f && tail.peak < 0.01f, what);
    }

    /* A resonant bass held at the top of the filter: no blow-up. */
    bank.bass.k[K_RES] = 100;
    bank.bass.k[K_CUT] = 100;
    bank.bass.k[K_ENV] = 100;
    bank.bass.k[K_DRV] = 100;
    e.post({acid::Cmd::BassLive, 33, 1});
    scratch.clear();
    const Stats res = render(e, scratch, sr);
    check(res.finite && res.peak <= 1.0f, "bass: full resonance and drive stay finite and bounded");

    /* The bank through bank.json and back is the same bank. */
    {
        static acid_bank_t a, b;
        acid_bank_factory(&a);
        a.pattern[5].bass[3].note = 12;   // the high C, the edge of the range
        a.pattern[5].bass[3].oct = 1;
        a.pattern[5].bass[3].type = B_NOTE;
        a.pattern[5].bass[3].slide = 1;
        a.pattern[2].length = 12;
        a.bass.wave = 1;
        a.bass.tuning = -5;
        a.mix.mute = 0x0A5;
        a.kit.p[V_CP][P_VAR] = 1;
        const char* path = "acid_bank_roundtrip.json";
        const bool saved = acid::bankSave(a, path);
        acid_bank_factory(&b);
        std::memset(b.pattern, 0, sizeof b.pattern);
        const bool loaded = acid::bankLoad(b, path);
        check(saved && loaded, "bank: saved and loaded");
        check(std::memcmp(a.pattern, b.pattern, sizeof a.pattern) == 0, "bank: every pattern back as it was");
        check(std::memcmp(&a.kit, &b.kit, sizeof a.kit) == 0 && std::memcmp(&a.bass, &b.bass, sizeof a.bass) == 0,
              "bank: kit and bass back as they were");
        check(std::memcmp(&a.mix, &b.mix, sizeof a.mix) == 0 && a.bpm_x10 == b.bpm_x10 && a.chain_len == b.chain_len &&
                  std::memcmp(a.chain, b.chain, sizeof a.chain) == 0,
              "bank: mix, tempo and chain back as they were");
        std::remove(path);
    }

    /* A bass step's pitch: what goes in through acid_bstep_set_semis() is what
     * the step holds and plays, over the whole range, and never a note past
     * the 13 a step names; past the range is the range's end. */
    {
        bool held = true, named = true, ends = true, same = true;
        for (int st = -40; st <= 60; st++) {
            acid_bstep_t s = {};
            s.acc = 1; s.slide = 1; s.type = B_TIE;
            acid_bstep_set_semis(&s, st);
            const int want = st < ACID_SEMIS_MIN ? ACID_SEMIS_MIN : st > ACID_SEMIS_MAX ? ACID_SEMIS_MAX : st;
            if (st >= ACID_SEMIS_MIN && st <= ACID_SEMIS_MAX && acid_bstep_semis(s) != st) held = false;
            if (acid_bstep_semis(s) != want) ends = false;
            if (s.note > 12 || s.oct < -1 || s.oct > 1) named = false;
            if (!s.acc || !s.slide || s.type != B_TIE) same = false;
        }
        check(held, "bass step: every pitch C1..C4 is held as set");
        check(named, "bass step: never a note past the 13 it names, octave -1..+1");
        check(ends, "bass step: a pitch past the range is the range's end");
        check(same, "bass step: setting the pitch leaves accent, slide and type alone");
        /* The same form the bank file reads back, so a saved pattern returns bit for bit. */
        acid_bstep_t c3 = {}, c4 = {};
        acid_bstep_set_semis(&c3, 12);
        acid_bstep_set_semis(&c4, 24);
        check(c3.note == 0 && c3.oct == 1 && c4.note == 12 && c4.oct == 1, "bass step: C3 is C of the high octave, C4 its thirteenth note");
    }

    testFeed();

    if (argc > 1) {
        writeWav(argv[1], groove, sr);
        std::printf("     groove written to %s\n", argv[1]);
    }
    std::printf("%s\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
