// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- see AcidStore.hpp.
#include "AcidStore.hpp"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef ESP_PLATFORM
#include <sys/stat.h>
#else
#include <filesystem>
#endif

namespace acid {

namespace {

/// The two folders above the bank (ACID/A), where they are missing.
void makeDirs(const char* path)
{
    const std::string file(path);
    const size_t cut = file.find_last_of("/\\");
    if (cut == std::string::npos) return;
    const std::string dir = file.substr(0, cut);
#ifdef ESP_PLATFORM
    const size_t up = dir.find_last_of('/');
    if (up != std::string::npos && up) mkdir(dir.substr(0, up).c_str(), 0775);
    mkdir(dir.c_str(), 0775);
#else
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(dir), ec);
#endif
}

const char* const kVoiceId[ACID_VOICES] = {"BD", "SD", "LT", "MT", "HT", "RS", "CP", "CB", "CY", "OH", "CH"};
const char* const kNote[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char* const kDelay[4] = {"off", "1/8", "1/8.", "1/4"};

std::string rowOf(uint16_t bits, int len)
{
    std::string s;
    for (int i = 0; i < len; ++i) s += (bits >> i) & 1 ? 'x' : '.';
    return s;
}

uint16_t bitsOf(const char* s)
{
    uint16_t m = 0;
    for (int i = 0; i < ACID_STEPS && s && s[i]; ++i) {
        if (s[i] == 'x' || s[i] == 'X') m |= (uint16_t)(1u << i);
    }
    return m;
}

int midiOf(const acid_bstep_t& s) { return 24 + s.note + 12 * (s.oct + 1); }

std::string stepOf(const acid_bstep_t& s)
{
    if (s.type == B_TIE) return "~";
    if (s.type != B_NOTE) return "-";
    const int m = midiOf(s);
    std::string t = kNote[m % 12] + std::to_string(m / 12 - 1);
    if (s.acc) t += 'a';
    if (s.slide) t += 's';
    return t;
}

/// "A2a" -> a step; anything unreadable is a rest.
acid_bstep_t parseStep(const char* t)
{
    acid_bstep_t s = {};
    if (!t || !*t || *t == '-') return s;
    if (*t == '~') {
        s.type = B_TIE;
        return s;
    }
    int note = -1;
    size_t n = 0;
    for (int k = 0; k < 12; ++k) {
        const size_t l = std::strlen(kNote[k]);
        if (std::strncmp(t, kNote[k], l) == 0 && l > n) {
            note = k;
            n = l;
        }
    }
    if (note < 0 || t[n] < '0' || t[n] > '9') return s;
    const int midi = 12 * (t[n] - '0' + 1) + note;
    /* midi = 24 + note + 12 * (oct + 1), note 0..12, oct -1..+1. */
    const int rel = midi - 36;
    const int oct = std::max(-1, std::min(1, rel >= 0 ? rel / 12 : -1));
    const int nn = rel - 12 * oct;
    if (nn < 0 || nn > 12) return s;
    s.note = (uint8_t)nn;
    s.oct = (int8_t)oct;
    s.type = B_NOTE;
    for (const char* f = t + n + 1; *f; ++f) {
        if (*f == 'a') s.acc = 1;
        if (*f == 's') s.slide = 1;
    }
    return s;
}

uint8_t pct(JsonVariantConst v, uint8_t def)
{
    const int x = v | (int)def;
    return (uint8_t)std::max(0, std::min(100, x));
}

} // namespace

bool bankSave(const acid_bank_t& b, const char* path)
{
    JsonDocument doc;
    doc["name"] = b.name;
    doc["bpm"] = (float)b.bpm_x10 / 10.0f;
    doc["shuffle"] = b.shuffle;
    doc["swing_res"] = b.swing_res ? "1/8" : "1/16";

    JsonObject kit = doc["kit"].to<JsonObject>();
    kit["accent"] = b.kit.accent_level;
    JsonObject voices = kit["voices"].to<JsonObject>();
    for (int v = 0; v < ACID_VOICES; ++v) {
        JsonObject o = voices[kVoiceId[v]].to<JsonObject>();
        o["tune"] = b.kit.p[v][P_TUNE];
        o["tone"] = b.kit.p[v][P_TONE];
        o["decay"] = b.kit.p[v][P_DECAY];
        o["snappy"] = b.kit.p[v][P_SNAPPY];
        o["level"] = b.kit.p[v][P_LEVEL];
        o["variant"] = b.kit.p[v][P_VAR] != 0;
    }

    JsonObject bass = doc["bass"].to<JsonObject>();
    bass["wave"] = b.bass.wave ? "square" : "saw";
    bass["tuning"] = b.bass.tuning;
    bass["cutoff"] = b.bass.k[K_CUT];
    bass["resonance"] = b.bass.k[K_RES];
    bass["env_mod"] = b.bass.k[K_ENV];
    bass["decay"] = b.bass.k[K_DEC];
    bass["accent"] = b.bass.k[K_ACC];
    bass["drive"] = b.bass.k[K_DRV];
    bass["delay"] = kDelay[b.bass.delay & 3];
    bass["feedback"] = b.bass.delay_fb;

    JsonObject mix = doc["mix"].to<JsonObject>();
    JsonArray lv = mix["levels"].to<JsonArray>();   // 11 voices, bass, master
    for (int i = 0; i < 13; ++i) lv.add(b.mix.level[i]);
    mix["mute"] = b.mix.mute;
    mix["group_mute"] = b.mix.group_mute;
    mix["solo_bass"] = b.mix.solo_bass;

    JsonArray pats = doc["patterns"].to<JsonArray>();
    for (int p = 0; p < ACID_PATTERNS; ++p) {
        const acid_pattern_t& pt = b.pattern[p];
        JsonObject o = pats.add<JsonObject>();
        o["length"] = pt.length;
        o["scale"] = pt.scale_hint;
        JsonObject dr = o["drums"].to<JsonObject>();
        for (int v = 0; v < ACID_VOICES; ++v) {
            if (pt.drums[v]) dr[kVoiceId[v]] = rowOf(pt.drums[v], ACID_STEPS);
        }
        o["accent"] = rowOf(pt.accent, ACID_STEPS);
        JsonArray bs = o["bass"].to<JsonArray>();
        for (int i = 0; i < ACID_STEPS; ++i) bs.add(stepOf(pt.bass[i]));
    }
    JsonArray chain = doc["chain"].to<JsonArray>();
    for (int i = 0; i < b.chain_len && i < ACID_CHAIN; ++i) {
        JsonArray c = chain.add<JsonArray>();
        c.add(b.chain[i].pattern + 1);
        c.add(b.chain[i].repeats);
    }

    makeDirs(path);
    const std::string tmp = std::string(path) + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    std::string text;
    serializeJsonPretty(doc, text);
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (std::fclose(f) != 0 || !ok) {
        std::remove(tmp.c_str());
        return false;
    }
    /* Written whole, then put in place: a card pulled mid-write leaves the
     * old bank, not half of the new one. */
    std::remove(path);
    return std::rename(tmp.c_str(), path) == 0;
}

bool bankLoad(acid_bank_t& out, const char* path)
{
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::string text;
    char buf[512];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && text.size() < 64 * 1024) text.append(buf, n);
    std::fclose(f);
    JsonDocument doc;
    if (deserializeJson(doc, text) || !doc["patterns"].is<JsonArrayConst>()) return false;

    acid_bank_t b = out;
    std::snprintf(b.name, sizeof b.name, "%s", (const char*)(doc["name"] | "A"));
    b.bpm_x10 = (uint16_t)std::max(600, std::min(2000, (int)((doc["bpm"] | 124.0f) * 10.0f + 0.5f)));
    b.shuffle = pct(doc["shuffle"], b.shuffle);
    b.swing_res = std::strcmp(doc["swing_res"] | "1/16", "1/8") == 0 ? 1 : 0;

    JsonObjectConst kit = doc["kit"];
    b.kit.accent_level = pct(kit["accent"], b.kit.accent_level);
    for (int v = 0; v < ACID_VOICES; ++v) {
        JsonObjectConst o = kit["voices"][kVoiceId[v]];
        if (o.isNull()) continue;
        b.kit.p[v][P_TUNE] = pct(o["tune"], b.kit.p[v][P_TUNE]);
        b.kit.p[v][P_TONE] = pct(o["tone"], b.kit.p[v][P_TONE]);
        b.kit.p[v][P_DECAY] = pct(o["decay"], b.kit.p[v][P_DECAY]);
        b.kit.p[v][P_SNAPPY] = pct(o["snappy"], b.kit.p[v][P_SNAPPY]);
        b.kit.p[v][P_LEVEL] = pct(o["level"], b.kit.p[v][P_LEVEL]);
        b.kit.p[v][P_VAR] = (o["variant"] | false) ? 1 : 0;
    }

    JsonObjectConst bass = doc["bass"];
    b.bass.wave = std::strcmp(bass["wave"] | "saw", "square") == 0 ? 1 : 0;
    b.bass.tuning = (int8_t)std::max(-12, std::min(12, (int)(bass["tuning"] | (int)b.bass.tuning)));
    b.bass.k[K_CUT] = pct(bass["cutoff"], b.bass.k[K_CUT]);
    b.bass.k[K_RES] = pct(bass["resonance"], b.bass.k[K_RES]);
    b.bass.k[K_ENV] = pct(bass["env_mod"], b.bass.k[K_ENV]);
    b.bass.k[K_DEC] = pct(bass["decay"], b.bass.k[K_DEC]);
    b.bass.k[K_ACC] = pct(bass["accent"], b.bass.k[K_ACC]);
    b.bass.k[K_DRV] = pct(bass["drive"], b.bass.k[K_DRV]);
    const char* dl = bass["delay"] | kDelay[b.bass.delay & 3];
    for (int i = 0; i < 4; ++i) {
        if (std::strcmp(dl, kDelay[i]) == 0) b.bass.delay = (uint8_t)i;
    }
    b.bass.delay_fb = pct(bass["feedback"], b.bass.delay_fb);

    JsonObjectConst mix = doc["mix"];
    JsonArrayConst lv = mix["levels"];
    for (int i = 0; i < 13 && i < (int)lv.size(); ++i) b.mix.level[i] = pct(lv[i], b.mix.level[i]);
    b.mix.mute = (uint16_t)(mix["mute"] | (int)b.mix.mute) & 0x0FFF;
    b.mix.group_mute = (uint8_t)(mix["group_mute"] | (int)b.mix.group_mute) & 0x07;
    b.mix.solo_bass = mix["solo_bass"] | b.mix.solo_bass;

    JsonArrayConst pats = doc["patterns"];
    for (int p = 0; p < ACID_PATTERNS && p < (int)pats.size(); ++p) {
        JsonObjectConst o = pats[p];
        acid_pattern_t& pt = b.pattern[p];
        pt.length = (uint8_t)std::max(1, std::min(ACID_STEPS, (int)(o["length"] | 16)));
        pt.scale_hint = (uint8_t)(o["scale"] | 0);
        for (int v = 0; v < ACID_VOICES; ++v) pt.drums[v] = bitsOf(o["drums"][kVoiceId[v]] | "");
        pt.accent = bitsOf(o["accent"] | "");
        JsonArrayConst bs = o["bass"];
        for (int i = 0; i < ACID_STEPS; ++i) pt.bass[i] = parseStep(i < (int)bs.size() ? (const char*)(bs[i] | "-") : "-");
    }
    JsonArrayConst chain = doc["chain"];
    b.chain_len = 0;
    for (JsonArrayConst c : chain) {
        if (b.chain_len >= ACID_CHAIN) break;
        const int p = (int)(c[0] | 1) - 1;
        if (p < 0 || p >= ACID_PATTERNS) continue;
        b.chain[b.chain_len].pattern = (uint8_t)p;
        b.chain[b.chain_len].repeats = (uint8_t)std::max(1, std::min(16, (int)(c[1] | 1)));
        ++b.chain_len;
    }
    out = b;
    return true;
}

} // namespace acid
