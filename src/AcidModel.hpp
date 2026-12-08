// SPDX-License-Identifier: GPL-3.0-or-later
/* CrossPad ACID — data model (spec 4.2), from "LVGL PROTO/lvgl_acid/acid_model.h". Shared by UI (core 0) and sequencer/DSP (core 1).
 * The UI writes single fields (bytes/uint16), the audio callback only reads, so no lock is needed
 * for steps/params. Pattern switches go through cp_acid_engine_t.queue_pattern(). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define ACID_VOICES 11
#define ACID_STEPS 16
#define ACID_PATTERNS 16
#define ACID_CHAIN 32

typedef enum { V_BD, V_SD, V_LT, V_MT, V_HT, V_RS, V_CP, V_CB, V_CY, V_OH, V_CH } acid_voice_t;
typedef enum { P_TUNE, P_TONE, P_DECAY, P_SNAPPY, P_LEVEL, P_VAR, P_COUNT } acid_param_t;
typedef enum { B_REST = 0, B_NOTE, B_TIE } acid_btype_t;
typedef enum { K_CUT, K_RES, K_ENV, K_DEC, K_ACC, K_DRV, K_COUNT } acid_knob_t;
typedef enum { DLY_OFF, DLY_8, DLY_8D, DLY_4 } acid_delay_t;

typedef struct { uint8_t note : 4;  /* 0..12, C..C */ int8_t oct : 3; /* -1..+1 */ uint8_t acc : 1; uint8_t slide : 1; uint8_t type : 2; } acid_bstep_t;

/* A bass step's pitch in semitones from C2: -12..24 (C1..C4, MIDI 24..60), all a step can hold and the lane can show.
 * Write a pitch through acid_bstep_set_semis(): note is 4 bits and names 13 notes, so a value past 12 put there
 * directly plays another note or reads past the note-name table. */
#define ACID_SEMIS_MIN (-12)
#define ACID_SEMIS_MAX 24
static inline int acid_bstep_semis(acid_bstep_t s) { return s.note + 12 * s.oct; }
static inline void acid_bstep_set_semis(acid_bstep_t *s, int st) {   /* note and oct only; a pitch past the range is its end */
    st = st < ACID_SEMIS_MIN ? ACID_SEMIS_MIN : st > ACID_SEMIS_MAX ? ACID_SEMIS_MAX : st;
    int o = st < 0 ? -1 : st < 12 ? 0 : 1;
    s->note = (uint8_t)(st - 12 * o); s->oct = (int8_t)o;
}

typedef struct {
    uint8_t length;                 /* 1..16 */
    uint8_t scale_hint;
    uint16_t drums[ACID_VOICES];    /* bit i = step i */
    uint16_t accent;
    acid_bstep_t bass[ACID_STEPS];
} acid_pattern_t;

typedef struct { uint8_t pattern, repeats; } acid_chain_t;

typedef struct {
    uint8_t p[ACID_VOICES][P_COUNT];   /* 0..100, TUNE 50 = 0 st, VAR 0/1 (tom/conga, rim/claves, clap/maracas) */
    uint8_t accent_level;
} acid_kit808_t;

typedef struct {
    uint8_t wave;                      /* 0 SAW, 1 SQR */
    int8_t tuning;                     /* -12..12 */
    uint8_t k[K_COUNT];                /* cutoff, reso, envmod, decay, accent, drive 0..100 */
    uint8_t delay;                     /* acid_delay_t */
    uint8_t delay_fb;
} acid_bass303_t;

typedef struct { uint8_t level[13]; /* 11 voices, bass, master */ uint16_t mute; /* bit 0..11 */ uint8_t group_mute; /* bit 0..2 */ bool solo_bass; } acid_mix_t;

typedef struct {
    char name[8];
    uint16_t bpm_x10;                  /* 1240 = 124.0 */
    uint8_t shuffle;                   /* 0..100 */
    uint8_t swing_res;                 /* 0 = 1/16, 1 = 1/8 */
    acid_kit808_t kit;
    acid_bass303_t bass;
    acid_mix_t mix;
    acid_pattern_t pattern[ACID_PATTERNS];
    acid_chain_t chain[ACID_CHAIN];
    uint8_t chain_len;
} acid_bank_t;

/* mute group of each voice for pads 13–15 (A kick/toms, B snare/perc, C cymbals) */
static const uint8_t ACID_GROUP[ACID_VOICES] = {0, 1, 0, 0, 0, 1, 1, 1, 2, 2, 2};

void acid_bank_factory(acid_bank_t *b);      /* bank A with 4 grooves + fill on pattern 16 */
bool acid_voice_muted(const acid_bank_t *b, int v);   /* v 0..10 drums, 11 bass */
