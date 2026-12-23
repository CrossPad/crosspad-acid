// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- see AcidFeed.hpp. A message is its kind ('B' or 'S'), the
// version, then the fields byte by byte (16 bits little-endian).
#include "AcidFeed.hpp"

#include <cstring>
#include <type_traits>

namespace acid {

namespace {

constexpr uint8_t kVersion = 1;

struct Writer {
    uint8_t* p;
    void u8(int v) { *p++ = (uint8_t)v; }
    void u16(int v) { u8(v & 255); u8((v >> 8) & 255); }
    void text(const char* s, size_t max)
    {
        size_t n = 0;
        while (n < max && s[n]) ++n;
        u8((int)n);
        std::memcpy(p, s, n);
        p += n;
    }
};

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;
    int u8()
    {
        if (p >= end) { ok = false; return 0; }
        return *p++;
    }
    int in(int lo, int hi)   // a byte, signed when the range goes below zero
    {
        int v = u8();
        if (lo < 0) v = (int8_t)v;
        if (v < lo || v > hi) { ok = false; return lo < 0 ? 0 : lo; }
        return v;
    }
    int u16(int lo = 0, int hi = 0xFFFF)
    {
        const int a = u8(), v = a | (u8() << 8);
        if (v < lo || v > hi) { ok = false; return lo; }
        return v;
    }
    void text(char* s, int max)
    {
        const int n = in(0, max);
        for (int i = 0; i < n; ++i) {
            const int c = u8();
            if (c < 32) ok = false;
            s[i] = (char)c;
        }
        s[n] = '\0';
    }
};

} // namespace

size_t encodeBank(const acid_bank_t& b, uint8_t* out)
{
    Writer w{out};
    w.u8('B');
    w.u8(kVersion);
    for (int i = 0; i < 8; ++i) w.u8(b.name[i]);
    w.u16(b.bpm_x10);
    w.u8(b.shuffle);
    w.u8(b.swing_res);
    for (int v = 0; v < ACID_VOICES; ++v)
        for (int k = 0; k < P_COUNT; ++k) w.u8(b.kit.p[v][k]);
    w.u8(b.kit.accent_level);
    w.u8(b.bass.wave);
    w.u8(b.bass.tuning);
    for (int k = 0; k < K_COUNT; ++k) w.u8(b.bass.k[k]);
    w.u8(b.bass.delay);
    w.u8(b.bass.delay_fb);
    for (int i = 0; i < 13; ++i) w.u8(b.mix.level[i]);
    w.u16(b.mix.mute);
    w.u8(b.mix.group_mute);
    w.u8(b.mix.solo_bass ? 1 : 0);
    for (const acid_pattern_t& pt : b.pattern) {
        w.u8(pt.length);
        w.u8(pt.scale_hint);
        for (int v = 0; v < ACID_VOICES; ++v) w.u16(pt.drums[v]);
        w.u16(pt.accent);
        for (const acid_bstep_t& s : pt.bass) {
            w.u8(s.note | ((s.oct + 1) << 4) | (s.acc << 6) | (s.slide << 7));
            w.u8(s.type);
        }
    }
    const int n = b.chain_len < ACID_CHAIN ? b.chain_len : ACID_CHAIN;
    w.u8(n);
    for (int i = 0; i < n; ++i) {
        w.u8(b.chain[i].pattern);
        w.u8(b.chain[i].repeats);
    }
    return (size_t)(w.p - out);
}

bool decodeBank(const uint8_t* data, size_t len, acid_bank_t& out)
{
    if (len > kBankBytes || len < 2 || data[0] != 'B' || data[1] != kVersion) return false;
    /* A first pass checks, a second writes: the bank is not copied to the stack. */
    for (int write = 0; write < 2; ++write) {
        Reader r{data + 2, data + len};
        const auto put = [write](auto& to, int v) {
            if (write) to = static_cast<std::remove_reference_t<decltype(to)>>(v);
        };
        for (int i = 0; i < 8; ++i) put(out.name[i], i < 7 ? r.u8() : r.in(0, 0));
        put(out.bpm_x10, r.u16(600, 2000));
        put(out.shuffle, r.in(0, 100));
        put(out.swing_res, r.in(0, 1));
        for (int v = 0; v < ACID_VOICES; ++v)
            for (int k = 0; k < P_COUNT; ++k) put(out.kit.p[v][k], r.in(0, k == P_VAR ? 1 : 100));
        put(out.kit.accent_level, r.in(0, 100));
        put(out.bass.wave, r.in(0, 1));
        put(out.bass.tuning, r.in(-12, 12));
        for (int k = 0; k < K_COUNT; ++k) put(out.bass.k[k], r.in(0, 100));
        put(out.bass.delay, r.in(0, 3));
        put(out.bass.delay_fb, r.in(0, 100));
        for (int i = 0; i < 13; ++i) put(out.mix.level[i], r.in(0, 100));
        put(out.mix.mute, r.u16(0, 0x0FFF));
        put(out.mix.group_mute, r.in(0, 7));
        put(out.mix.solo_bass, r.in(0, 1));
        for (acid_pattern_t& pt : out.pattern) {
            put(pt.length, r.in(1, ACID_STEPS));
            put(pt.scale_hint, r.u8());
            for (int v = 0; v < ACID_VOICES; ++v) put(pt.drums[v], r.u16());
            put(pt.accent, r.u16());
            for (acid_bstep_t& s : pt.bass) {
                const int a = r.u8(), type = r.in(B_REST, B_TIE);
                const int note = a & 15, oct = ((a >> 4) & 3) - 1;
                if (note > 12 || oct > 1) r.ok = false;
                if (write) {
                    s.note = (uint8_t)note;
                    s.oct = (int8_t)oct;
                    s.acc = (a >> 6) & 1;
                    s.slide = (a >> 7) & 1;
                    s.type = (uint8_t)type;
                }
            }
        }
        const int n = r.in(0, ACID_CHAIN);
        put(out.chain_len, n);
        for (int i = 0; i < ACID_CHAIN; ++i) {
            const int pat = i < n ? r.in(0, ACID_PATTERNS - 1) : 0;
            const int rep = i < n ? r.in(1, 16) : 0;
            put(out.chain[i].pattern, pat);
            put(out.chain[i].repeats, rep);
        }
        if (!r.ok || r.p != r.end) return false;
    }
    return true;
}

size_t encodeView(const View& v, uint8_t* out)
{
    Writer w{out};
    w.u8('S');
    w.u8(kVersion);
    w.u16(v.flags);
    w.u8(v.tab);
    w.u8(v.voice);
    w.u8(v.sel8);
    w.u8(v.k3);
    w.u8(v.bsel);
    w.u8(v.pat);
    w.u8(v.queued);
    w.u8(v.step);
    w.u8(v.ci);
    w.u8(v.ms);
    w.u8(v.oct);
    w.u8(v.trsp);
    w.u16(v.held);
    w.u8(v.fk);
    w.u8(v.fi);
    w.u8(v.fpos);
    w.u8(v.cur8);
    w.u8(v.steps);
    w.u8(v.popup ? 1 : 0);
    if (v.popup) {
        w.text(v.label, sizeof v.label - 1);
        w.text(v.value, sizeof v.value - 1);
        w.u8(v.pct);
    }
    w.u16(v.blinkMs);
    w.u8(v.stepAge);
    return (size_t)(w.p - out);
}

bool decodeView(const uint8_t* data, size_t len, View& out)
{
    if (len < 2 || len > kViewBytes || data[0] != 'S' || data[1] != kVersion) return false;
    Reader r{data + 2, data + len};
    View v;
    v.flags = (uint16_t)r.u16(0, View::kFlags);
    v.tab = (uint8_t)r.in(0, 3);
    v.voice = (uint8_t)r.in(0, ACID_VOICES - 1);
    v.sel8 = (int8_t)r.in(-1, P_COUNT - 1);
    v.k3 = (uint8_t)r.in(0, K_COUNT - 1);
    v.bsel = (uint8_t)r.in(0, ACID_STEPS - 1);
    v.pat = (uint8_t)r.in(0, ACID_PATTERNS - 1);
    v.queued = (int8_t)r.in(-1, ACID_PATTERNS - 1);
    v.step = (int8_t)r.in(-1, ACID_STEPS - 1);
    v.ci = (uint8_t)r.in(0, ACID_CHAIN - 1);
    v.ms = (uint8_t)r.in(0, 12);
    v.oct = (int8_t)r.in(-1, 1);
    v.trsp = (int8_t)r.in(-12, 12);
    v.held = (uint16_t)r.u16();
    v.fk = (uint8_t)r.in(0, 13);   // F_PLAY .. F_FADER
    v.fi = (uint8_t)r.in(0, 15);
    v.fpos = (uint8_t)r.in(0, 39);
    v.cur8 = (uint8_t)r.in(0, ACID_STEPS - 1);
    v.steps = (uint8_t)r.u8();
    v.popup = r.in(0, 1) != 0;
    if (v.popup) {
        r.text(v.label, sizeof v.label - 1);
        r.text(v.value, sizeof v.value - 1);
        v.pct = (uint8_t)r.in(0, 100);
    }
    v.blinkMs = (uint16_t)r.u16(0, 499);
    v.stepAge = (uint8_t)r.u8();
    if (!r.ok || r.p != r.end) return false;
    out = v;
    return true;
}

} // namespace acid
