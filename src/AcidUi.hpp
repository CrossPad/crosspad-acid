// SPDX-License-Identifier: GPL-3.0-or-later
/* CrossPad ACID — UI, LVGL v9, from "LVGL PROTO/lvgl_acid/cp_acid.h". Full screen 320 × 240, own top bar (no cp_transport_bar).
 * 1:1 with "CrossPad ACID.html".
 *   Top bar   y 0   h 30  mint: PLAY/STOP · BPM · pattern (+queued/FILL) · 16 step ticks · ACID
 *   Context   y 34  h 22
 *   Body      y 58 .. 202  (PATT | 808 | 303 | MIX)
 *   Tabs      y 206 h 30
 * Grids (808 steps, 303 lane, PATT cells, MIX strips) are single objects drawn in LV_EVENT_DRAW_MAIN.
 * Encoder: turn = move the focus frame (PLAY, context chips, the tab's controls, tabs), click = press it or
 *   edit its value (amber frame; click or power leaves; on an 808 row -- one per voice and the accent row --
 *   turn moves along the steps and click toggles one), hold + turn =
 *   the tab's shortcut (spec 3.5: BPM / voice / RESO / channel), long press = PLAY/STOP.
 * Fonts: Montserrat 10 / 14 / 18 / 24. */
#pragma once
#include "lvgl.h"
#include "AcidFeed.hpp"
#include "AcidModel.hpp"

typedef enum { ACID_TAB_PATT, ACID_TAB_808, ACID_TAB_303, ACID_TAB_MIX } acid_tab_t;

/* Engine side (core 1 sequencer + DSP, storage task). All optional. */
typedef struct {
    void (*play)(void *u);
    void (*stop)(void *u);
    void (*queue_pattern)(int pat, void *u);          /* switch at end of pattern; -1 cancels */
    void (*set_pattern_now)(int pat, void *u);        /* when stopped */
    void (*chain)(bool on, void *u);
    void (*fill)(bool held, void *u);                 /* pattern 16 to bar end */
    void (*drum_hit)(int voice, bool accent, void *u);/* live pad */
    void (*bass_live)(int midi, bool accent, bool on, void *u);
    void (*transpose)(int semis, void *u);            /* live, 0 = off */
    void (*params_changed)(void *u);                  /* kit/bass/mix/bpm edited: refresh DSP coefficients */
    bool (*save)(void *u);                            /* /sdcard/ACID/<BANK>/bank.json; true = written. The UI says SAVED or NOT SAVED */
    void (*export_wav)(void *u);                      /* /sdcard/ACID/EXPORT/<BANK>_<n>.wav; NULL = no EXPORT WAV chip. Reports with cp_acid_popup() */
    void *user;
} cp_acid_engine_t;

lv_obj_t *cp_acid_create(lv_obj_t *parent, acid_bank_t *bank);
/* The screen is gone: its timer stopped, every object forgotten. */
void cp_acid_forget(void);
/* A short message in the popup (the glue's: a save that failed, a refusal). */
void cp_acid_popup(const char *label, const char *value);
/* What a save came to, in the popup: SAVED and the file, or NOT SAVED (the glue's autosave). */
void cp_acid_saved(bool ok);
void cp_acid_set_engine(const cp_acid_engine_t *e);

/* From the sequencer, polled by the glue on the LVGL thread. */
void cp_acid_on_step(int step, int playing_pattern, bool fill);   /* every 1/16 */
void cp_acid_on_pattern(int pattern, int chain_index);            /* after a queued switch */
void cp_acid_set_playing(bool on);

/* Hardware. Pad 0 = bottom left. */
void cp_acid_pad(int idx, bool down);
uint32_t cp_acid_pad_color(int idx);   /* 0xRRGGBB for the LED driver, call ~30 fps */
void cp_acid_encoder(int delta, bool held);
void cp_acid_encoder_click(void);
void cp_acid_play_toggle(void);
/* The power button's back: leaves value editing; false when there was none. */
bool cp_acid_back(void);
void cp_acid_set_tab(acid_tab_t t);

/* What the screen shows, for a computer that shows this CrossPad. */
void cp_acid_get_view(acid::View &v);
/* This screen shows another CrossPad: it decides nothing of its own. */
void cp_acid_set_shown(bool on);
/* That CrossPad's screen, received at @p tick; @p bank_changed: the bank was replaced just before. */
void cp_acid_show(const acid::View &v, uint32_t tick, bool bank_changed);
