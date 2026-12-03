# ACID

A synthesised 808-style drum machine and an acid bass for the CrossPad, each
with its step sequencer on one sample-accurate clock. No samples, nothing from
the card needed. The one app of the `acid` firmware kit.

- **PATT:** sixteen patterns, queued at the bar, chain, fill on pattern 16,
  shuffle, live transpose.
- **808:** eleven voices (bridged-T drums and toms, noise snare and clap, six
  squares through band-passes for the metal, CH chokes OH, conga / claves /
  maracas variants), BD decay up to 4 s and tune +-12.
- **303:** PolyBLEP saw / square into a saturating 4-pole ladder at 2x, a
  decay-only filter envelope, accent that builds over close accents, 60 ms
  slide, drive and a tempo-synced delay.
- **MIX:** levels, the filter on the knob.

Bank A lives on the card as readable JSON (`/sdcard/ACID/A/bank.json`); the
factory bank is compiled in, and changes are saved 10 s after the last one.
The power button goes back to the main firmware.

The engine (`AcidModel`, `AcidDsp`, `AcidEngine`, `AcidStore`) has no platform
code. Host test, from `tests/` (the header of `test_engine.cpp` has the line).
