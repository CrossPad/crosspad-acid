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
code, and the screen (`AcidUi`) needs only LVGL. Host tests, no board:

```bash
cmake -S tests -B tests/build && cmake --build tests/build && ctest --test-dir tests/build
```

`acid_engine_test` plays the factory bank and takes the bank through
`bank.json`; `acid_ui_test` runs the screen on LVGL with a scripted finger
(`ACID_UI_SHOTS=<dir>` writes the frames as `.ppm`).

## Changelog

- **0.1.2**: fix: RND writes only notes a step can hold
- **0.1.1**: fix: SAVE says SAVED only when saved; EXPORT WAV hidden until it exists
- **0.1.0**: first version: 808-style drums and an acid bass
