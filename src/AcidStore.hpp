// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID -- a bank on the card as JSON a person can read and edit
// (spec 4.3): drum rows as "x...x...", bass steps as "A2a" (note, octave,
// a = accent, s = slide), "~" tie, "-" rest; patterns and the chain 1-based.
// Plain stdio + ArduinoJson: the same file builds for the board and the PC.
#pragma once

#include "AcidModel.hpp"

namespace acid {

/// Under the card's root, which the platform knows (IGuiPlatform::storagePath("/")).
constexpr const char* kBankPath = "ACID/A/bank.json";

/// Write @p b to @p path (directories made as needed). False on any error.
bool bankSave(const acid_bank_t& b, const char* path);
/// Read @p path into @p b; false (and @p b untouched) when it is missing or
/// not a bank. Fields it does not carry keep their value in @p b.
bool bankLoad(acid_bank_t& b, const char* path);

} // namespace acid
