// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- what the screen shows, as bytes: a CrossPad sends it to the
// computer that shows it (crosspad-gui twin/app_feed.h). Two messages, the
// bank (when it changed, about 1.1 kB) and the screen (what a hand and the
// sequencer moved, about 25 bytes). What arrives is another program's: every
// field is checked and one that is out of range drops the whole message.
// Plain C++, no LVGL: the host tests round-trip it.
#pragma once

#include "AcidModel.hpp"

#include <cstddef>
#include <cstdint>

namespace acid {

struct View {
    enum : uint16_t {
        kM8Step = 1, kM3Step = 2, kPadRec = 4, kPlaying = 8, kFill = 16,
        kChain = 32, kDrvSel = 64, kShufSel = 128, kEdit = 256,
        kAsk = 512,     // "leave for the main firmware?" is up
        kFlags = 1023,
    };
    uint16_t flags = 0;
    uint8_t tab = 2, voice = 0;
    int8_t sel8 = 0;            // -1 = the accent level
    uint8_t k3 = 0, bsel = 0, pat = 0;
    int8_t queued = -1, step = -1;
    uint8_t ci = 0, ms = 0;
    int8_t oct = 0, trsp = 0;
    uint16_t held = 0;
    uint8_t fk = 0, fi = 0, fpos = 0, cur8 = 0;   // the encoder's frame
    uint8_t steps = 0;          // counts the sequencer's steps: the meters' and pads' flash
    bool popup = false;
    char label[32] = "", value[32] = "";
    uint8_t pct = 0;
    /* These two change by themselves, so they are last. */
    uint16_t blinkMs = 0;       // where the sender is in the blink's 500 ms
    uint8_t stepAge = 0;        // since that step, in 4 ms
};

constexpr size_t kBankBytes = 2 + 8 + 4 + 67 + 10 + 17 + ACID_PATTERNS * 58 + 1 + ACID_CHAIN * 2;   // at most
constexpr size_t kViewBytes = 2 + 25 + 2 * 32 + 3;                                                 // at most

/// Into @p out (kBankBytes / kViewBytes of room); the bytes written.
size_t encodeBank(const acid_bank_t& b, uint8_t* out);
size_t encodeView(const View& v, uint8_t* out);
/// False, and @p out untouched, for anything that is not whole and in range.
bool decodeBank(const uint8_t* data, size_t len, acid_bank_t& out);
bool decodeView(const uint8_t* data, size_t len, View& out);

} // namespace acid
