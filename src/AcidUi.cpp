// SPDX-License-Identifier: GPL-3.0-or-later
/* CrossPad ACID — see AcidUi.hpp. Ported from "LVGL PROTO/lvgl_acid/cp_acid.c":
 * the same screens, keys, colours and pad behaviour, built as C++ and driven
 * by the glue (AcidApp.cpp) on the LVGL thread. */
#include "AcidUi.hpp"
#include <cstdint>
#include <cstdio>
#include <cstring>

#define C(h) lv_color_hex(h)
#define MINT 0x00FF88
#define LIME 0xC6FF47
#define INK 0x06120C
#define BG 0x16181B
#define PANEL 0x20242A
#define WELL 0x1B1E22
#define TXT 0xE8EAED
#define MUTED 0x8A9099
#define RED 0xFF5C5C
#define AMB 0xFFC857
#define PUR 0xA77BF0
#define BLU 0x4EA6D3
#define WAV 0x9CD639
#define TEAL 0x4FE0B0

static const char *VID[11] = {"BD", "SD", "LT", "MT", "HT", "RS", "CP", "CB", "CY", "OH", "CH"};
static const char *VALT[11] = {0, 0, "LC", "MC", "HC", "CL", "MA", 0, 0, 0, 0};
static const char *VNAME[11] = {"Bass drum", "Snare drum", "Low tom", "Mid tom", "High tom", "Rimshot", "Hand clap", "Cowbell", "Cymbal", "Open hat", "Closed hat"};
static const char *VANAME[11] = {0, 0, "Low conga", "Mid conga", "High conga", "Claves", "Maracas", 0, 0, 0, 0};
static const char *VARV[11][2] = {{0}, {0}, {"TOM", "CONGA"}, {"TOM", "CONGA"}, {"TOM", "CONGA"}, {"RIM", "CLAVES"}, {"CLAP", "MARACA"}, {0}, {0}, {0}, {0}};
static const uint32_t VCOL[11] = {RED, AMB, PUR, PUR, PUR, BLU, BLU, BLU, WAV, WAV, WAV};
static const int8_t VPAR[11][4] = {
    {P_TUNE, P_TONE, P_DECAY, P_LEVEL}, {P_TUNE, P_TONE, P_SNAPPY, P_LEVEL}, {P_TUNE, P_DECAY, P_LEVEL, P_VAR}, {P_TUNE, P_DECAY, P_LEVEL, P_VAR},
    {P_TUNE, P_DECAY, P_LEVEL, P_VAR}, {P_LEVEL, P_VAR, -1, -1}, {P_DECAY, P_LEVEL, P_VAR, -1}, {P_DECAY, P_LEVEL, -1, -1},
    {P_TONE, P_DECAY, P_LEVEL, -1}, {P_DECAY, P_LEVEL, -1, -1}, {P_LEVEL, -1, -1, -1}};
static const char *PNAME[P_COUNT] = {"TUNE", "TONE", "DECAY", "SNAPPY", "LEVEL", "TYPE"};
static const char *KNAME[K_COUNT] = {"CUTOFF", "RESO", "ENV", "DECAY", "ACCENT", "DRIVE"};
static const char *NN[13] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "C"};
static const char *DLYN[4] = {"OFF", "1/8", "1/8.", "1/4"};
static const int ORD_GRID[16] = {12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3};

/* ---------- state */
static struct {
    acid_bank_t *b; cp_acid_engine_t e; bool has_e;
    acid_tab_t tab; bool m8_step, m3_step, pad_rec; int voice, sel8; /* sel8 = param index, -1 = accent level */
    int k3, bsel, pat, queued, step, ci, ms; bool playing, fill, chain_on, drv_sel, psel_shuf;
    int8_t oct, trsp; uint16_t held; uint32_t flash[12];
    int fk, fi, fpos, cur8; bool fedit; /* encoder focus: kind, index, place in the list, 808 step cursor, editing */
    uint8_t steps; uint32_t step_at; /* the sequencer's last step, for a computer that shows this screen */
    bool shown; uint32_t blink_zero; /* this screen shows a CrossPad: it decides nothing and blinks with that one */
} S;
/* What the encoder's frame can stand on. */
enum { F_PLAY, F_CHIP, F_TAB, F_PGRID, F_PBPM, F_PSHUF, F_PCHAIN, F_ROW8, F_TILE, F_LANE, F_NOTE, F_TG, F_KNOB, F_FADER };
static struct {
    lv_obj_t *root, *tb_play, *tb_play_l, *tb_bpm, *tb_pat, *tb_q, *tick[16], *cx, *tabs[4], *body[4];
    lv_obj_t *g808, *vn, *vs, *tile[4], *tile_l[4], *tile_v[4], *tile_bar[4];
    lv_obj_t *lane, *knobs, *kn[K_COUNT], *kn_v[K_COUNT], *kn_l[K_COUNT], *stepbox, *sb_t, *sb_n, *tg[4];
    lv_obj_t *patt, *p_bpm, *p_bpm_v, *p_shuf, *p_shuf_v, *p_shuf_bar, *p_chain, *p_chain_s, *p_chain_l;
    lv_obj_t *mix, *sb_box, *focus, *chip[12]; int chip_id[12], nchip;
    lv_obj_t *pop, *pop_l, *pop_v, *pop_bar; lv_timer_t *pop_t, *anim_t;
} U;
#define E(fn, ...) do { if (S.has_e && S.e.fn) S.e.fn(__VA_ARGS__, S.e.user); } while (0)
#define E0(fn) do { if (S.has_e && S.e.fn) S.e.fn(S.e.user); } while (0)

static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static acid_pattern_t *pat(void) { return &S.b->pattern[(S.fill && S.playing) ? 15 : S.pat]; }
static const char *vname(int v) { return (S.b->kit.p[v][P_VAR] && VALT[v]) ? VALT[v] : VID[v]; }
static int midi_of(acid_bstep_t s) { return 24 + s.note + 12 * (s.oct + 1); }
static void note_name(acid_bstep_t s, char *o, size_t n) { int m = midi_of(s); snprintf(o, n, "%s%d", NN[m % 12], m / 12 - 1); }
static bool has_content(const acid_pattern_t *p) { for (int v = 0; v < 11; v++) if (p->drums[v]) return true; for (int i = 0; i < 16; i++) if (p->bass[i].type == B_NOTE) return true; return false; }
static void refresh(void);
static bool blinking(void) { return (((lv_tick_get() - (S.shown ? S.blink_zero : 0u)) / 250) & 1) != 0; }
static void place_focus(void);
static void changed(void) { E0(params_changed); }

/* ---------- helpers */
static lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, int r, uint32_t c) {
    lv_obj_t *o = lv_obj_create(p); lv_obj_remove_style_all(o); lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, r, 0); lv_obj_set_style_bg_color(o, C(c), 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE)); return o;
}
static lv_obj_t *lbl(lv_obj_t *p, const lv_font_t *f, uint32_t c, const char *t) {
    lv_obj_t *l = lv_label_create(p); lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, C(c), 0); if (t) lv_label_set_text(l, t); return l;
}
static lv_obj_t *btn(lv_obj_t *p, int x, int y, int w, int h, lv_event_cb_t cb, intptr_t ud) {
    lv_obj_t *b = box(p, x, y, w, h, 5, PANEL); lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(b, C(0x2B3038), LV_STATE_PRESSED); if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud); return b;
}
static void local_point(lv_event_t *e, lv_point_t *p) {
    lv_indev_get_point(lv_indev_active(), p); lv_area_t a; lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a); p->x -= a.x1; p->y -= a.y1;
}
/* draw helpers (LVGL 9 layer API) */
static void d_rect(lv_layer_t *L, int x1, int y1, int x2, int y2, int r, uint32_t c, lv_opa_t opa) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.bg_color = C(c); d.bg_opa = opa; d.radius = r; lv_area_t a = {x1, y1, x2, y2}; lv_draw_rect(L, &d, &a);
}
static void d_border(lv_layer_t *L, int x1, int y1, int x2, int y2, int r, uint32_t c, int w) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.bg_opa = 0; d.border_color = C(c); d.border_width = w; d.border_opa = LV_OPA_COVER; d.radius = r;
    lv_area_t a = {x1, y1, x2, y2}; lv_draw_rect(L, &d, &a);
}
static void d_text(lv_layer_t *L, int x1, int y1, int x2, int y2, const char *t, const lv_font_t *f, uint32_t c, lv_text_align_t al) {
    lv_draw_label_dsc_t d; lv_draw_label_dsc_init(&d); d.color = C(c); d.font = f; d.text = t; d.text_local = 1; d.align = al;
    lv_area_t a = {x1, y1, x2, y2}; lv_draw_label(L, &d, &a);
}
static void d_line(lv_layer_t *L, int x1, int y1, int x2, int y2, uint32_t c, int w) {
    lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d); d.color = C(c); d.width = w; d.round_start = d.round_end = 1;
    d.p1.x = x1; d.p1.y = y1; d.p2.x = x2; d.p2.y = y2; lv_draw_line(L, &d);
}

/* ---------- popup */
static void pop_hide(lv_timer_t *t) { (void)t; lv_obj_add_flag(U.pop, LV_OBJ_FLAG_HIDDEN); U.pop_t = NULL; }
static void pop(const char *l, const char *v, int pct) {
    /* 180 wide, more for a message that needs it: nothing is cut at the box. */
    lv_point_t sz; lv_text_get_size(&sz, v, &lv_font_montserrat_18, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int w = clampi(sz.x + 24, 180, 312);
    if (w != lv_obj_get_style_width(U.pop, LV_PART_MAIN)) { lv_obj_set_width(U.pop, w); lv_obj_set_x(U.pop, (320 - w) / 2); lv_obj_set_width(U.pop_bar, w - 24); }
    lv_label_set_text(U.pop_l, l); lv_label_set_text(U.pop_v, v); lv_bar_set_value(U.pop_bar, clampi(pct, 0, 100), LV_ANIM_OFF);
    lv_obj_remove_flag(U.pop, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(U.pop);
    if (U.pop_t) lv_timer_reset(U.pop_t); else { U.pop_t = lv_timer_create(pop_hide, 900, NULL); lv_timer_set_repeat_count(U.pop_t, 1); }
}
static void popi(const char *l, int v, int pct) { char b[12]; snprintf(b, sizeof b, "%d", v); pop(l, b, pct); }

/* ---------- context row (rebuilt on change) */
typedef enum { CX_SEG_A, CX_SEG_B, CX_CHAIN, CX_ACC, CX_WAVE, CX_DLY, CX_PADM, CX_RND, CX_SAVE, CX_EXPORT, CX_DRV } cx_id_t;
static void cx_ev(lv_event_t *e);
static lv_obj_t *chip(const char *t, bool on, int id, uint32_t dot) {
    lv_obj_t *c = lv_obj_create(U.cx); lv_obj_remove_style_all(c); lv_obj_set_size(c, LV_SIZE_CONTENT, 22); lv_obj_set_style_radius(c, 5, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(c, C(on ? LIME : PANEL), 0); lv_obj_set_style_pad_hor(c, 8, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER); lv_obj_set_style_pad_column(c, 5, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(c, cx_ev, LV_EVENT_CLICKED, (void *)(intptr_t)id);
    if (dot) box(c, 0, 0, 6, 6, 2, dot);
    if (id < CX_SAVE + 100 && U.nchip < 12) { U.chip[U.nchip] = c; U.chip_id[U.nchip++] = id; }
    lbl(c, &lv_font_montserrat_10, on ? INK : TXT, t); return c;
}
static void spacer(void) { lv_obj_t *s = lv_obj_create(U.cx); lv_obj_remove_style_all(s); lv_obj_set_height(s, 22); lv_obj_set_flex_grow(s, 1); }
static void render_cx(void) {
    lv_obj_clean(U.cx); U.nchip = 0; char b[40];
    switch (S.tab) {
    case ACID_TAB_PATT:
        chip("BANK A", false, CX_SAVE + 100, 0); snprintf(b, sizeof b, "LEN %d", S.b->pattern[S.pat].length); chip(b, false, CX_SAVE + 100, 0);
        chip(S.chain_on ? "CHAIN ON" : "CHAIN OFF", S.chain_on, CX_CHAIN, 0); spacer();
        chip(S.held ? "COPY: PRESS TARGET" : "HOLD PAD + PAD = COPY", false, CX_SAVE + 100, 0); break;
    case ACID_TAB_808:
        chip("PLAY", !S.m8_step, CX_SEG_A, 0); chip("STEP", S.m8_step, CX_SEG_B, 0);
        snprintf(b, sizeof b, "%s · %s", vname(S.voice), (S.b->kit.p[S.voice][P_VAR] && VANAME[S.voice]) ? VANAME[S.voice] : VNAME[S.voice]); chip(b, false, CX_SAVE + 100, VCOL[S.voice]);
        spacer(); snprintf(b, sizeof b, "ACC %d", S.b->kit.accent_level); chip(b, S.sel8 < 0, CX_ACC, 0); break;
    case ACID_TAB_303:
        chip("KEYS", !S.m3_step, CX_SEG_A, 0); chip("STEP", S.m3_step, CX_SEG_B, 0);
        chip(S.b->bass.wave ? "SQR" : "SAW", false, CX_WAVE, 0); snprintf(b, sizeof b, "DLY %s", DLYN[S.b->bass.delay]); chip(b, false, CX_DLY, 0);
        if (!S.m3_step) { if (S.trsp) snprintf(b, sizeof b, "%s %+d", S.pad_rec ? "REC" : "TRSP", S.trsp); else snprintf(b, sizeof b, "%s", S.pad_rec ? "REC" : "TRSP"); chip(b, false, CX_PADM, 0); }
        spacer(); chip("RND", false, CX_RND, 0); break;
    case ACID_TAB_MIX:
        chip("SAVE", false, CX_SAVE, 0); if (S.has_e && S.e.export_wav) chip("EXPORT WAV", false, CX_EXPORT, 0); /* no export in the glue: no chip */
        snprintf(b, sizeof b, "DRIVE %d", S.b->bass.k[K_DRV]); chip(b, S.drv_sel, CX_DRV, 0);
        spacer(); chip("BANK A", false, CX_SAVE + 100, 0); break;
    }
}

/* ---------- top bar */
static void render_top(void) {
    lv_label_set_text(U.tb_play_l, S.playing ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY);
    lv_obj_set_style_text_color(U.tb_play_l, C(S.playing ? RED : MINT), 0);
    lv_label_set_text_fmt(U.tb_bpm, "%d", S.b->bpm_x10 / 10);
    lv_label_set_text_fmt(U.tb_pat, "A%02d", S.pat + 1);
    if (S.fill && S.playing) { lv_label_set_text(U.tb_q, "FILL"); lv_obj_set_style_bg_color(U.tb_q, C(AMB), 0); lv_obj_set_style_text_color(U.tb_q, C(INK), 0); lv_obj_remove_flag(U.tb_q, LV_OBJ_FLAG_HIDDEN); }
    else if (S.queued >= 0) { lv_label_set_text_fmt(U.tb_q, LV_SYMBOL_RIGHT "%02d", S.queued + 1); lv_obj_set_style_bg_color(U.tb_q, C(INK), 0); lv_obj_set_style_text_color(U.tb_q, C(MINT), 0); lv_obj_remove_flag(U.tb_q, LV_OBJ_FLAG_HIDDEN); }
    else lv_obj_add_flag(U.tb_q, LV_OBJ_FLAG_HIDDEN);
    int len = pat()->length;
    for (int i = 0; i < 16; i++) {
        lv_obj_set_style_bg_color(U.tick[i], C(INK), 0);
        lv_obj_set_style_bg_opa(U.tick[i], (S.playing && i == S.step) ? LV_OPA_COVER : i < len ? 51 : 13, 0);
    }
}

/* ---------- 808 */
#define G8_X(i) (24 + (i) * 11 + ((i) / 4) * 2)
static void g808_draw(lv_event_t *e) {
    lv_layer_t *L = lv_event_get_layer(e); lv_area_t a; lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a); acid_pattern_t *p = pat();
    for (int r = 0; r < 12; r++) {
        int y = a.y1 + r * 11; uint32_t c = r < 11 ? VCOL[r] : TXT; bool sel = r == S.voice && r < 11;
        if (sel) d_rect(L, a.x1, y, a.x1 + 21, y + 9, 2, TXT, LV_OPA_COVER);
        d_text(L, a.x1 + 2, y - 1, a.x1 + 22, y + 10, r < 11 ? vname(r) : "AC", &lv_font_montserrat_10, sel ? INK : c, LV_TEXT_ALIGN_LEFT);
        uint16_t bits = r < 11 ? p->drums[r] : p->accent;
        for (int i = 0; i < 16; i++) {
            int x = a.x1 + G8_X(i); bool on = bits & (1u << i);
            lv_opa_t o = i >= p->length ? 64 : LV_OPA_COVER;
            if (on) d_rect(L, x, y, x + 9, y + 9, 2, c, (r == S.voice || r == 11) ? o : (lv_opa_t)(o * 3 / 4));
            else d_rect(L, x, y, x + 9, y + 9, 2, i % 4 ? PANEL : 0x272C33, o);
            if (S.playing && i == S.step) d_border(L, x, y, x + 9, y + 9, 2, 0xFFFFFF, 1);
            if (S.fedit && S.fk == F_ROW8 && r == S.fi && i == S.cur8) d_border(L, x - 1, y - 1, x + 10, y + 10, 2, AMB, 2);
        }
    }
}
static void sel_voice(int v) {
    S.voice = v; bool ok = false; for (int j = 0; j < 4; j++) if (VPAR[v][j] == S.sel8) ok = true;
    if (!ok && S.sel8 >= 0) S.sel8 = VPAR[v][0];
}
static void g808_ev(lv_event_t *e) {
    lv_point_t p; local_point(e, &p); int r = p.y / 11; if (r < 0 || r > 11) return;
    if (p.x < 22) { if (r < 11) { sel_voice(r); E(drum_hit, r, false); } else S.sel8 = -1; if (S.fk == F_ROW8 && !S.fedit) S.fi = r; refresh(); return; }
    int i = -1; for (int k = 0; k < 16; k++) if (p.x >= G8_X(k) && p.x < G8_X(k) + 11) i = k; if (i < 0) return;
    acid_pattern_t *pt = pat();
    if (r < 11) { pt->drums[r] ^= 1u << i; sel_voice(r); } else pt->accent ^= 1u << i;
    refresh();
}
static void fmt_param(int v, int k, char *o, size_t n) {
    int x = S.b->kit.p[v][k];
    if (k == P_TUNE) snprintf(o, n, "%+d", (x - 50) * 12 / 50); else if (k == P_VAR) snprintf(o, n, "%s", VARV[v][x ? 1 : 0]); else snprintf(o, n, "%d", x);
}
static void tile_ev(lv_event_t *e) {
    int j = (int)(intptr_t)lv_event_get_user_data(e), k = VPAR[S.voice][j]; if (k < 0) return;
    if (k == P_VAR && S.sel8 == P_VAR) { S.b->kit.p[S.voice][P_VAR] ^= 1; changed(); }
    S.sel8 = k; refresh();
}
static void render_808(void) {
    int v = S.voice; char b[16];
    lv_obj_invalidate(U.g808);
    lv_label_set_text(U.vn, vname(v)); lv_obj_set_style_text_color(U.vn, C(VCOL[v]), 0);
    lv_label_set_text(U.vs, (S.b->kit.p[v][P_VAR] && VANAME[v]) ? VANAME[v] : VNAME[v]);
    for (int j = 0; j < 4; j++) {
        int k = VPAR[v][j];
        if (k < 0) { lv_obj_add_flag(U.tile[j], LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(U.tile[j], LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(U.tile_l[j], PNAME[k]); fmt_param(v, k, b, sizeof b); lv_label_set_text(U.tile_v[j], b);
        lv_obj_set_style_text_font(U.tile_v[j], k == P_VAR ? &lv_font_montserrat_14 : &lv_font_montserrat_18, 0);
        lv_bar_set_value(U.tile_bar[j], k == P_VAR ? S.b->kit.p[v][k] * 100 : S.b->kit.p[v][k], LV_ANIM_OFF);
        lv_obj_set_style_bg_color(U.tile_bar[j], C(VCOL[v]), LV_PART_INDICATOR);
        lv_obj_set_style_border_width(U.tile[j], S.sel8 == k ? 2 : 0, 0);
    }
}

/* ---------- 303 */
#define LANE_Y(m) (64 - ((m) - 24) * 48 / 36)
static void lane_draw(lv_event_t *e) {
    lv_layer_t *L = lv_event_get_layer(e); lv_area_t a; lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a); acid_pattern_t *p = pat();
    for (int i = 0; i < 16; i++) {
        int x = a.x1 + i * 39 / 2, y0 = a.y1; acid_bstep_t s = p->bass[i]; bool ph = S.playing && i == S.step;
        lv_opa_t o = i >= p->length ? 77 : LV_OPA_COVER;
        d_rect(L, x + 1, y0, x + 18, y0 + 79, 3, ph ? 0x2A3A33 : (i % 4 ? WELL : 0x22262C), o);
        d_text(L, x, y0 + 1, x + 19, y0 + 13, s.type == B_NOTE ? NN[s.note % 12] : s.type == B_TIE ? "~" : "·", &lv_font_montserrat_10, s.type == B_NOTE ? TXT : 0x5E646C, LV_TEXT_ALIGN_CENTER);
        acid_bstep_t ref = s; bool has = s.type == B_NOTE;
        if (s.type == B_TIE) { int j = i; while (j > 0 && p->bass[j].type == B_TIE) j--; if (p->bass[j].type == B_NOTE) { ref = p->bass[j]; has = true; } }
        if (has) {
            int y = y0 + LANE_Y(midi_of(ref));
            d_rect(L, s.type == B_TIE ? x : x + 2, y, s.type == B_TIE ? x + 19 : x + 17, y + 3, 1, TEAL, s.type == B_TIE ? 140 : ref.acc ? 255 : 204);
            acid_bstep_t nx = p->bass[(i + 1) & 15];
            if (s.type == B_NOTE && s.slide && nx.type == B_NOTE && i < 15) d_line(L, x + 18, y + 2, x + 21, y0 + LANE_Y(midi_of(nx)) + 2, BLU, 2);
        }
        if (s.type == B_NOTE && s.acc) d_rect(L, x + 3, y0 + 69, x + 9, y0 + 75, 2, AMB, LV_OPA_COVER);
        if (s.type == B_NOTE && s.slide) d_rect(L, x + 11, y0 + 69, x + 17, y0 + 75, 2, BLU, LV_OPA_COVER);
        if (S.m3_step && i == S.bsel) d_border(L, x + 1, y0, x + 18, y0 + 79, 3, LIME, 2);
    }
}
static void lane_ev(lv_event_t *e) { lv_point_t p; local_point(e, &p); S.bsel = clampi(p.x * 2 / 39, 0, 15); refresh(); }
static void kn_ev(lv_event_t *e) { S.k3 = (int)(intptr_t)lv_event_get_user_data(e); refresh(); }
static void tg_do(int k) {
    acid_bstep_t *s = &pat()->bass[S.bsel];
    if (k == 0) { if (s->type != B_NOTE) s->type = B_NOTE; s->acc ^= 1; }
    if (k == 1) { if (s->type != B_NOTE) s->type = B_NOTE; s->slide ^= 1; }
    if (k == 2) s->type = s->type == B_TIE ? B_NOTE : B_TIE;
    if (k == 3) s->type = s->type == B_REST ? B_NOTE : B_REST;
    refresh();
}
static void tg_ev(lv_event_t *e) { tg_do((int)(intptr_t)lv_event_get_user_data(e)); }
static void render_303(void) {
    lv_obj_invalidate(U.lane);
    if (S.m3_step) { lv_obj_add_flag(U.knobs, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(U.stepbox, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_remove_flag(U.knobs, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(U.stepbox, LV_OBJ_FLAG_HIDDEN); }
    for (int k = 0; k < K_COUNT; k++) {
        bool sel = k == S.k3; lv_arc_set_value(U.kn[k], S.b->bass.k[k]); lv_label_set_text_fmt(U.kn_v[k], "%d", S.b->bass.k[k]);
        lv_obj_set_style_arc_color(U.kn[k], C(sel ? LIME : TXT), LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(lv_obj_get_parent(U.kn[k]), sel ? LV_OPA_COVER : 0, 0);
        lv_obj_set_style_text_color(U.kn_l[k], C(sel ? LIME : MUTED), 0);
    }
    acid_bstep_t s = pat()->bass[S.bsel]; char b[8];
    lv_label_set_text_fmt(U.sb_t, "STEP %02d · TURN = NOTE", S.bsel + 1);
    if (s.type == B_NOTE) note_name(s, b, sizeof b); else snprintf(b, sizeof b, "%s", s.type == B_TIE ? "TIE" : "REST");
    lv_label_set_text(U.sb_n, b);
    bool on[4] = {s.type == B_NOTE && s.acc, s.type == B_NOTE && s.slide, s.type == B_TIE, s.type == B_REST}; uint32_t col[4] = {AMB, BLU, LIME, RED};
    for (int k = 0; k < 4; k++) {
        lv_obj_set_style_bg_color(U.tg[k], C(on[k] ? col[k] : PANEL), 0);
        for (uint32_t c = 0; c < lv_obj_get_child_count(U.tg[k]); c++) lv_obj_set_style_text_color(lv_obj_get_child(U.tg[k], c), C(on[k] ? INK : c ? MUTED : TXT), 0);
    }
}

/* ---------- PATT */
static void patt_draw(lv_event_t *e) {
    lv_layer_t *L = lv_event_get_layer(e); lv_area_t a; lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a);
    bool blink = blinking();
    for (int g = 0; g < 16; g++) {
        int r = g / 4, c = g % 4, k = ORD_GRID[g], x = a.x1 + c * 50, y = a.y1 + r * 36; acid_pattern_t *p = &S.b->pattern[k];
        bool has = has_content(p), cur = k == S.pat, q = k == S.queued;
        uint32_t bg = cur ? LIME : (q && blink) ? AMB : has ? PANEL : WELL, fg = (cur || (q && blink)) ? INK : has ? TXT : 0x4A4F57;
        d_rect(L, x, y, x + 46, y + 32, 5, bg, LV_OPA_COVER);
        char n[12]; snprintf(n, sizeof n, "%02d", k + 1); d_text(L, x + 5, y + 2, x + 40, y + 20, n, &lv_font_montserrat_14, fg, LV_TEXT_ALIGN_LEFT);
        if (has) for (int i = 0; i < 16; i++) {
            int cnt = (p->bass[i].type == B_NOTE); for (int v = 0; v < 11; v++) cnt += (p->drums[v] >> i) & 1;
            int h = cnt ? (2 + cnt * 2 > 8 ? 8 : 2 + cnt * 2) : 1, bx = x + 4 + i * 39 / 16;
            d_rect(L, bx, y + 28 - h, bx + 1, y + 28, 0, (cur || (q && blink)) ? INK : LIME, cnt ? 180 : 50);
        }
        if (S.chain_on) for (int j = 0; j < S.b->chain_len; j++) if (S.b->chain[j].pattern == k) { d_rect(L, x + 38, y + 5, x + 42, y + 9, 3, BLU, LV_OPA_COVER); break; }
    }
}
static void select_pattern(int k) {
    if (S.playing && !S.chain_on) { S.queued = (k == S.pat) ? -1 : k; E(queue_pattern, S.queued); }
    else { S.pat = k; E(set_pattern_now, k); }
}
static void patt_ev(lv_event_t *e) {
    lv_point_t p; local_point(e, &p); int c = clampi(p.x / 50, 0, 3), r = clampi(p.y / 36, 0, 3);
    S.psel_shuf = false; select_pattern(ORD_GRID[r * 4 + c]); refresh();
}
static void psel_ev(lv_event_t *e) { int k = (int)(intptr_t)lv_event_get_user_data(e); if (k == 2) { S.chain_on = !S.chain_on; S.ci = 0; if (S.chain_on) S.queued = -1; E(chain, S.chain_on); } else S.psel_shuf = k == 1; refresh(); }
static void render_patt(void) {
    lv_obj_invalidate(U.patt);
    lv_label_set_text_fmt(U.p_bpm_v, "%d", S.b->bpm_x10 / 10);
    lv_label_set_text_fmt(U.p_shuf_v, "%d%%", S.b->shuffle); lv_bar_set_value(U.p_shuf_bar, S.b->shuffle, LV_ANIM_OFF);
    lv_obj_set_style_border_width(U.p_bpm, S.psel_shuf ? 0 : 2, 0); lv_obj_set_style_border_width(U.p_shuf, S.psel_shuf ? 2 : 0, 0);
    lv_label_set_text(U.p_chain_s, S.chain_on ? "ON" : "OFF"); lv_obj_set_style_text_color(U.p_chain_s, C(S.chain_on ? LIME : MUTED), 0);
    char b[96] = ""; for (int j = 0; j < S.b->chain_len && j < 6; j++) { char t[12]; snprintf(t, sizeof t, "%s%02dx%d", j ? "  " : "", S.b->chain[j].pattern + 1, S.b->chain[j].repeats); strcat(b, t); }
    lv_label_set_text(U.p_chain_l, b);
}

/* ---------- MIX */
static void mix_draw(lv_event_t *e) {
    lv_layer_t *L = lv_event_get_layer(e); lv_area_t a; lv_obj_get_coords((lv_obj_t *)lv_event_get_target(e), &a); uint32_t now = lv_tick_get();
    for (int i = 0; i < 13; i++) {
        int x = a.x1 + i * 24, y = a.y1; uint32_t c = i < 11 ? VCOL[i] : i == 11 ? TEAL : LIME; int lv = S.b->mix.level[i];
        d_text(L, x, y, x + 21, y + 12, i < 11 ? vname(i) : i == 11 ? "BASS" : "MST", &lv_font_montserrat_10, c, LV_TEXT_ALIGN_CENTER);
        int t1 = y + 16, t2 = y + 115, fy = t2 - lv * 99 / 100;
        d_rect(L, x, t1, x + 21, t2, 4, WELL, LV_OPA_COVER);
        d_rect(L, x, fy, x + 21, t2, 4, c, 77); d_rect(L, x, fy, x + 21, fy + 1, 0, c, LV_OPA_COVER);
        uint32_t fl = 0; if (i < 12) fl = S.flash[i]; else for (int k = 0; k < 12; k++) if (S.flash[k] > fl) fl = S.flash[k];
        uint32_t el = now - fl; int m = (S.playing && el < 350 && !(i < 12 && acid_voice_muted(S.b, i))) ? (int)(350 - el) * lv / 350 : 0;
        if (m) d_rect(L, x + 17, t2 - 2 - m * 95 / 100, x + 19, t2 - 2, 1, c, LV_OPA_COVER);
        if (i == S.ms && !S.drv_sel) d_border(L, x, t1, x + 21, t2, 4, LIME, 2);
        if (i < 12) {
            bool mu = acid_voice_muted(S.b, i);
            d_rect(L, x, y + 122, x + 21, y + 145, 4, mu ? RED : PANEL, LV_OPA_COVER);
            d_text(L, x, y + 127, x + 21, y + 140, (i == 11 && S.b->mix.solo_bass) ? "S" : "M", &lv_font_montserrat_10, mu ? INK : MUTED, LV_TEXT_ALIGN_CENTER);
        }
    }
}
static void mix_ev(lv_event_t *e) {
    lv_point_t p; local_point(e, &p); int i = clampi(p.x / 24, 0, 12);
    if (p.y >= 122 && lv_event_get_code(e) == LV_EVENT_PRESSED) {
        if (i < 12) { if (i == 11 && S.b->mix.solo_bass) S.b->mix.solo_bass = false; else S.b->mix.mute ^= 1u << i; changed(); }
    } else if (p.y >= 16 && p.y < 116) {
        S.ms = i; S.drv_sel = false; S.b->mix.level[i] = clampi((115 - p.y) * 100 / 99, 0, 100); changed();
        popi(i < 11 ? vname(i) : i == 11 ? "BASS" : "MASTER", S.b->mix.level[i], S.b->mix.level[i]);
    }
    refresh();
}

/* ---------- context events */
static void cx_do(int id) {
    acid_pattern_t *p = pat();
    switch (id) {
    case CX_SEG_A: case CX_SEG_B: if (S.tab == ACID_TAB_808) S.m8_step = id == CX_SEG_B; else S.m3_step = id == CX_SEG_B; break;
    case CX_CHAIN: S.chain_on = !S.chain_on; S.ci = 0; if (S.chain_on) S.queued = -1; E(chain, S.chain_on); break;
    case CX_ACC: S.sel8 = S.sel8 < 0 ? VPAR[S.voice][0] : -1; break;
    case CX_WAVE: S.b->bass.wave ^= 1; changed(); break;
    case CX_DLY: S.b->bass.delay = (S.b->bass.delay + 1) & 3; changed(); break;
    case CX_PADM: S.pad_rec = !S.pad_rec; break;
    case CX_RND: {
        if (S.shown) return;   /* the dice are the CrossPad's: its bank comes */
        static const uint8_t SC[7] = {0, 2, 3, 5, 7, 8, 10};
        for (int i = 0; i < 16; i++) {
            acid_bstep_t s = {};
            if (i && lv_rand(0, 99) < 20) s.type = lv_rand(0, 1) ? B_REST : B_TIE;
            else {
                int st = 9 + SC[lv_rand(0, 6)] - (lv_rand(0, 1) ? 12 : 0) + (lv_rand(0, 4) == 0 ? 12 : 0);
                if (st > ACID_SEMIS_MAX) st -= 12;   /* D4..G4: past what a step holds, so the same note without the octave up */
                acid_bstep_set_semis(&s, st); s.type = B_NOTE;
                s.acc = lv_rand(0, 99) < 30; s.slide = lv_rand(0, 99) < 22;
            }
            p->bass[i] = s;
        }
        pop("RANDOMIZE", "A minor", 100); break;
    }
    case CX_SAVE: cp_acid_saved(S.has_e && S.e.save && S.e.save(S.e.user)); break;
    case CX_EXPORT: E0(export_wav); break;   /* the glue says what it wrote (cp_acid_popup) */
    case CX_DRV: S.drv_sel = !S.drv_sel; break;
    default: return;
    }
    refresh();
}
static void cx_ev(lv_event_t *e) { cx_do((int)(intptr_t)lv_event_get_user_data(e)); }
static void tab_ev(lv_event_t *e) { cp_acid_set_tab((acid_tab_t)(intptr_t)lv_event_get_user_data(e)); }
static void play_ev(lv_event_t *e) { (void)e; cp_acid_play_toggle(); }


/* ---------- encoder focus: a turn moves the frame over what a finger can press,
 * a click presses it or puts the turn on its value, the power button lets go. */
typedef struct { int8_t k, i; } fitem_t;
static int focus_items(fitem_t *o) {
    int n = 0;
    o[n++] = {F_PLAY, 0};
    for (int c = 0; c < U.nchip; c++) o[n++] = {F_CHIP, (int8_t)U.chip_id[c]};
    switch (S.tab) {
    case ACID_TAB_PATT: o[n++] = {F_PGRID, 0}; o[n++] = {F_PBPM, 0}; o[n++] = {F_PSHUF, 0}; o[n++] = {F_PCHAIN, 0}; break;
    case ACID_TAB_808:
        for (int r = 0; r < 12; r++) o[n++] = {F_ROW8, (int8_t)r};   /* every voice's row, then the accent row */
        for (int j = 0; j < 4; j++) if (VPAR[S.voice][j] >= 0) o[n++] = {F_TILE, (int8_t)j};
        break;
    case ACID_TAB_303:
        if (S.m3_step) { o[n++] = {F_LANE, 0}; o[n++] = {F_NOTE, 0}; for (int k = 0; k < 4; k++) o[n++] = {F_TG, (int8_t)k}; }
        else for (int k = 0; k < K_COUNT; k++) o[n++] = {F_KNOB, (int8_t)k};
        break;
    case ACID_TAB_MIX: for (int i = 0; i < 13; i++) o[n++] = {F_FADER, (int8_t)i}; break;
    }
    for (int t = 0; t < 4; t++) o[n++] = {F_TAB, (int8_t)t};
    return n;
}
static int focus_find(const fitem_t *o, int n) { for (int i = 0; i < n; i++) if (o[i].k == S.fk && o[i].i == S.fi) return i; return -1; }
static lv_obj_t *focus_obj(void) {
    switch (S.fk) {
    case F_PLAY: return U.tb_play;
    case F_CHIP: for (int c = 0; c < U.nchip; c++) if (U.chip_id[c] == S.fi) return U.chip[c]; return NULL;
    case F_TAB: return U.tabs[S.fi];
    case F_PGRID: return U.patt;
    case F_PBPM: return U.p_bpm;
    case F_PSHUF: return U.p_shuf;
    case F_PCHAIN: return U.p_chain;
    case F_ROW8: return U.g808;
    case F_TILE: return U.tile[S.fi];
    case F_LANE: return U.lane;
    case F_NOTE: return U.sb_box;
    case F_TG: return U.tg[S.fi];
    case F_KNOB: return lv_obj_get_parent(U.kn[S.fi]);
    case F_FADER: return U.mix;
    }
    return NULL;
}
/* The frame stays where it was in the list when its item goes (a tile of another voice, STEP to KEYS). */
static void focus_select(void) {
    if (S.fk == F_KNOB) S.k3 = S.fi;
    else if (S.fk == F_TILE) S.sel8 = VPAR[S.voice][S.fi];
    else if (S.fk == F_ROW8 && S.fi < 11) sel_voice(S.fi);
    else if (S.fk == F_FADER) { S.ms = S.fi; S.drv_sel = false; }
}
static void place_focus(void) {
    if (!U.focus) return;
    fitem_t it[40]; int n = focus_items(it), at = focus_find(it, n);
    if (at < 0) { at = clampi(S.fpos, 0, n - 1); S.fk = it[at].k; S.fi = it[at].i; S.fedit = false; }
    S.fpos = at;
    lv_obj_t *o = focus_obj();
    if (!o) { lv_obj_add_flag(U.focus, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_update_layout(U.root);
    lv_area_t a, r; lv_obj_get_coords(o, &a); lv_obj_get_coords(U.root, &r);
    if (S.fk == F_FADER) { a.x1 += S.fi * 24; a.x2 = a.x1 + 21; a.y2 = a.y1 + 115; a.y1 += 16; }   /* the strip's track in mix_draw */
    if (S.fk == F_ROW8) { a.y1 += S.fi * 11; a.y2 = a.y1 + 9; }   /* the row in g808_draw */
    lv_obj_set_pos(U.focus, a.x1 - r.x1 - 2, a.y1 - r.y1 - 2);
    lv_obj_set_size(U.focus, lv_area_get_width(&a) + 4, lv_area_get_height(&a) + 4);
    lv_obj_set_style_border_color(U.focus, C(S.fedit ? AMB : 0xFFFFFF), 0);
    lv_obj_set_style_border_width(U.focus, S.fedit ? 3 : 2, 0);
    lv_obj_remove_flag(U.focus, LV_OBJ_FLAG_HIDDEN);
}
static void focus_leave(void) {
    if (S.fk == F_CHIP && S.fi == CX_ACC) S.sel8 = VPAR[S.voice][0];
    if (S.fk == F_CHIP && S.fi == CX_DRV) S.drv_sel = false;
    S.fedit = false;
}

/* ---------- refresh */
static void refresh(void) {
    render_top(); render_cx();
    for (int t = 0; t < 4; t++) {
        bool on = t == (int)S.tab;
        if (on) lv_obj_remove_flag(U.body[t], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(U.body[t], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(U.tabs[t], C(on ? LIME : PANEL), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(U.tabs[t], 0), C(on ? INK : 0xC3C8CE), 0);
    }
    switch (S.tab) { case ACID_TAB_PATT: render_patt(); break; case ACID_TAB_808: render_808(); break; case ACID_TAB_303: render_303(); break; case ACID_TAB_MIX: lv_obj_invalidate(U.mix); break; }
    place_focus();
}
static void anim_tick(lv_timer_t *t) {
    (void)t;
    if (S.tab == ACID_TAB_MIX && S.playing) lv_obj_invalidate(U.mix);
    if (S.tab == ACID_TAB_PATT && S.queued >= 0) lv_obj_invalidate(U.patt);
}

/* ---------- build */
static lv_obj_t *drawobj(lv_obj_t *p, int x, int y, int w, int h, lv_event_cb_t draw, lv_event_cb_t press, bool drag) {
    lv_obj_t *o = lv_obj_create(p); lv_obj_remove_style_all(o); lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(o, press, LV_EVENT_PRESSED, NULL); if (drag) lv_obj_add_event_cb(o, press, LV_EVENT_PRESSING, NULL);
    return o;
}
/* A tab's page: the whole screen, so not clickable itself -- it would take the top bar's touches. */
static lv_obj_t *layer(void) { lv_obj_t *o = lv_obj_create(U.root); lv_obj_remove_style_all(o); lv_obj_set_size(o, 320, 240); lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE)); return o; }

lv_obj_t *cp_acid_create(lv_obj_t *parent, acid_bank_t *bank) {
    memset(&S, 0, sizeof S); memset(&U, 0, sizeof U);
    S.b = bank; S.tab = ACID_TAB_303; S.sel8 = P_TUNE; S.k3 = K_CUT; S.queued = -1; S.step = -1;
    U.root = lv_obj_create(parent); lv_obj_remove_style_all(U.root); lv_obj_set_size(U.root, 320, 240);
    lv_obj_set_style_bg_color(U.root, C(BG), 0); lv_obj_set_style_bg_opa(U.root, LV_OPA_COVER, 0); lv_obj_remove_flag(U.root, LV_OBJ_FLAG_SCROLLABLE);

    /* top bar */
    lv_obj_t *tb = box(U.root, 0, 0, 320, 30, 0, MINT);
    U.tb_play = box(tb, 3, 3, 24, 24, 4, INK); lv_obj_add_flag(U.tb_play, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(U.tb_play, play_ev, LV_EVENT_CLICKED, NULL);
    U.tb_play_l = lbl(U.tb_play, &lv_font_montserrat_10, MINT, LV_SYMBOL_PLAY); lv_obj_center(U.tb_play_l);
    U.tb_bpm = lbl(tb, &lv_font_montserrat_18, INK, "124"); lv_obj_set_pos(U.tb_bpm, 33, 5);
    lv_obj_t *bl = lbl(tb, &lv_font_montserrat_10, INK, "BPM"); lv_obj_set_pos(bl, 68, 11);
    U.tb_pat = lbl(tb, &lv_font_montserrat_14, INK, "A01"); lv_obj_set_pos(U.tb_pat, 100, 7);
    U.tb_q = lbl(tb, &lv_font_montserrat_10, MINT, ""); lv_obj_set_pos(U.tb_q, 132, 9); lv_obj_set_style_bg_opa(U.tb_q, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(U.tb_q, 3, 0); lv_obj_set_style_pad_hor(U.tb_q, 4, 0); lv_obj_set_style_pad_ver(U.tb_q, 1, 0);
    for (int i = 0; i < 16; i++) U.tick[i] = box(tb, 160 + i * 6 + (i / 4) * 2, 9, 4, 12, 1, INK);
    lv_obj_t *br = lbl(tb, &lv_font_montserrat_14, INK, "ACID"); lv_obj_align(br, LV_ALIGN_RIGHT_MID, -7, 0);

    U.cx = lv_obj_create(U.root); lv_obj_remove_style_all(U.cx); lv_obj_set_pos(U.cx, 4, 34); lv_obj_set_size(U.cx, 312, 22);
    lv_obj_set_flex_flow(U.cx, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_column(U.cx, 4, 0); lv_obj_remove_flag(U.cx, LV_OBJ_FLAG_SCROLLABLE);

    /* PATT */
    U.body[0] = layer();
    U.patt = drawobj(U.body[0], 4, 58, 197, 141, patt_draw, patt_ev, false);
    U.p_bpm = btn(U.body[0], 206, 58, 110, 44, psel_ev, 0); lv_obj_set_style_border_color(U.p_bpm, C(LIME), 0);
    lv_obj_t *t1 = lbl(U.p_bpm, &lv_font_montserrat_10, MUTED, "BPM"); lv_obj_set_pos(t1, 8, 5);
    lv_obj_t *t2 = lbl(U.p_bpm, &lv_font_montserrat_10, MUTED, "HOLD+TURN"); lv_obj_align(t2, LV_ALIGN_TOP_RIGHT, -8, 5);
    U.p_bpm_v = lbl(U.p_bpm, &lv_font_montserrat_24, TXT, ""); lv_obj_set_pos(U.p_bpm_v, 8, 16);
    U.p_shuf = btn(U.body[0], 206, 106, 110, 34, psel_ev, 1); lv_obj_set_style_border_color(U.p_shuf, C(LIME), 0);
    lv_obj_t *t3 = lbl(U.p_shuf, &lv_font_montserrat_10, MUTED, "SHUFFLE"); lv_obj_set_pos(t3, 8, 5);
    U.p_shuf_v = lbl(U.p_shuf, &lv_font_montserrat_10, TXT, ""); lv_obj_align(U.p_shuf_v, LV_ALIGN_TOP_RIGHT, -8, 5);
    U.p_shuf_bar = lv_bar_create(U.p_shuf); lv_obj_set_size(U.p_shuf_bar, 94, 4); lv_obj_set_pos(U.p_shuf_bar, 8, 22);
    lv_obj_set_style_bg_color(U.p_shuf_bar, C(BG), 0); lv_obj_set_style_bg_color(U.p_shuf_bar, C(LIME), LV_PART_INDICATOR);
    U.p_chain = btn(U.body[0], 206, 144, 110, 58, psel_ev, 2);
    lv_obj_t *t4 = lbl(U.p_chain, &lv_font_montserrat_10, MUTED, "CHAIN"); lv_obj_set_pos(t4, 8, 5);
    U.p_chain_s = lbl(U.p_chain, &lv_font_montserrat_10, MUTED, "OFF"); lv_obj_align(U.p_chain_s, LV_ALIGN_TOP_RIGHT, -8, 5);
    U.p_chain_l = lbl(U.p_chain, &lv_font_montserrat_10, TXT, ""); lv_obj_set_pos(U.p_chain_l, 8, 21); lv_obj_set_width(U.p_chain_l, 94); lv_label_set_long_mode(U.p_chain_l, LV_LABEL_LONG_WRAP);

    /* 808 */
    U.body[1] = layer();
    U.g808 = drawobj(U.body[1], 4, 58, 206, 132, g808_draw, g808_ev, false);
    U.vn = lbl(U.body[1], &lv_font_montserrat_24, RED, "BD"); lv_obj_set_pos(U.vn, 216, 56);
    U.vs = lbl(U.body[1], &lv_font_montserrat_10, MUTED, ""); lv_obj_set_pos(U.vs, 216, 84);
    for (int j = 0; j < 4; j++) {
        lv_obj_t *t = btn(U.body[1], 216 + (j % 2) * 53, 100 + (j / 2) * 52, 49, 48, tile_ev, j); U.tile[j] = t;
        lv_obj_set_style_radius(t, 6, 0); lv_obj_set_style_border_color(t, C(LIME), 0);
        U.tile_l[j] = lbl(t, &lv_font_montserrat_10, MUTED, ""); lv_obj_set_pos(U.tile_l[j], 6, 4);
        U.tile_v[j] = lbl(t, &lv_font_montserrat_18, TXT, ""); lv_obj_set_pos(U.tile_v[j], 6, 17);
        U.tile_bar[j] = lv_bar_create(t); lv_obj_set_size(U.tile_bar[j], 37, 3); lv_obj_set_pos(U.tile_bar[j], 6, 39);
        lv_obj_set_style_bg_color(U.tile_bar[j], C(0x2F343B), 0); lv_obj_remove_flag(U.tile_bar[j], LV_OBJ_FLAG_CLICKABLE);
    }

    /* 303 */
    U.body[2] = layer();
    U.lane = drawobj(U.body[2], 4, 58, 312, 80, lane_draw, lane_ev, false);
    U.knobs = lv_obj_create(U.body[2]); lv_obj_remove_style_all(U.knobs); lv_obj_set_pos(U.knobs, 4, 142); lv_obj_set_size(U.knobs, 312, 60);
    for (int k = 0; k < K_COUNT; k++) {
        lv_obj_t *c = btn(U.knobs, k * 52, 0, 50, 60, kn_ev, k); lv_obj_set_style_radius(c, 6, 0); lv_obj_set_style_bg_opa(c, 0, 0);
        lv_obj_t *a = lv_arc_create(c); U.kn[k] = a; lv_obj_set_size(a, 32, 32); lv_obj_align(a, LV_ALIGN_TOP_MID, 0, 4);
        lv_arc_set_bg_angles(a, 135, 45); lv_arc_set_range(a, 0, 100); lv_obj_remove_style(a, NULL, LV_PART_KNOB); lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(a, 4, LV_PART_MAIN); lv_obj_set_style_arc_width(a, 4, LV_PART_INDICATOR); lv_obj_set_style_arc_color(a, C(0x2F343B), LV_PART_MAIN);
        U.kn_v[k] = lbl(a, &lv_font_montserrat_10, TXT, ""); lv_obj_center(U.kn_v[k]);
        U.kn_l[k] = lbl(c, &lv_font_montserrat_10, MUTED, KNAME[k]); lv_obj_align(U.kn_l[k], LV_ALIGN_BOTTOM_MID, 0, -6);
    }
    U.stepbox = lv_obj_create(U.body[2]); lv_obj_remove_style_all(U.stepbox); lv_obj_set_pos(U.stepbox, 4, 142); lv_obj_set_size(U.stepbox, 312, 60);
    lv_obj_t *nb = box(U.stepbox, 0, 0, 96, 60, 6, PANEL); U.sb_box = nb;
    U.sb_t = lbl(nb, &lv_font_montserrat_10, MUTED, ""); lv_obj_set_pos(U.sb_t, 8, 6); lv_obj_set_width(U.sb_t, 84); lv_label_set_long_mode(U.sb_t, LV_LABEL_LONG_CLIP);
    U.sb_n = lbl(nb, &lv_font_montserrat_24, TXT, ""); lv_obj_set_pos(U.sb_n, 8, 24);
    static const char *TGL[4] = {"ACC", "SLD", "TIE", "REST"}, *TGS[4] = {"accent", "slide", "hold", "silence"};
    for (int k = 0; k < 4; k++) {
        lv_obj_t *b = btn(U.stepbox, 100 + k * 53, 0, 49, 60, tg_ev, k); U.tg[k] = b; lv_obj_set_style_radius(b, 6, 0);
        lv_obj_t *l1 = lbl(b, &lv_font_montserrat_14, TXT, TGL[k]); lv_obj_align(l1, LV_ALIGN_CENTER, 0, -7);
        lv_obj_t *l2 = lbl(b, &lv_font_montserrat_10, MUTED, TGS[k]); lv_obj_align(l2, LV_ALIGN_CENTER, 0, 10);
    }

    /* MIX */
    U.body[3] = layer();
    U.mix = drawobj(U.body[3], 4, 58, 312, 146, mix_draw, mix_ev, true);

    /* tabs */
    static const char *TN[4] = {"PATT", "808", "303", "MIX"};
    for (int t = 0; t < 4; t++) { U.tabs[t] = btn(U.root, 4 + t * 79, 206, 75, 30, tab_ev, t); lv_obj_t *l = lbl(U.tabs[t], &lv_font_montserrat_14, TXT, TN[t]); lv_obj_center(l); }

    /* encoder focus frame */
    U.focus = box(U.root, 0, 0, 10, 10, 6, 0); lv_obj_set_style_bg_opa(U.focus, 0, 0);
    lv_obj_set_style_border_width(U.focus, 2, 0); lv_obj_set_style_border_color(U.focus, C(0xFFFFFF), 0);
    S.fk = 0; S.fi = 0;

    /* popup */
    U.pop = box(U.root, 70, 94, 180, 52, 8, 0x0E0F11); lv_obj_set_style_border_width(U.pop, 1, 0); lv_obj_set_style_border_color(U.pop, C(0x3A3F46), 0);
    U.pop_l = lbl(U.pop, &lv_font_montserrat_10, MUTED, ""); lv_obj_set_pos(U.pop_l, 12, 6);
    U.pop_v = lbl(U.pop, &lv_font_montserrat_18, TXT, ""); lv_obj_set_pos(U.pop_v, 12, 19);
    U.pop_bar = lv_bar_create(U.pop); lv_obj_set_size(U.pop_bar, 156, 3); lv_obj_set_pos(U.pop_bar, 12, 42);
    lv_obj_set_style_bg_color(U.pop_bar, C(0x2F343B), 0); lv_obj_set_style_bg_color(U.pop_bar, C(LIME), LV_PART_INDICATOR);
    lv_obj_add_flag(U.pop, LV_OBJ_FLAG_HIDDEN);

    U.anim_t = lv_timer_create(anim_tick, 50, NULL);
    refresh();
    return U.root;
}

/* ---------- API */
void cp_acid_forget(void) {
    if (U.anim_t) lv_timer_delete(U.anim_t);
    if (U.pop_t) lv_timer_delete(U.pop_t);
    memset(&U, 0, sizeof U);
}
void cp_acid_popup(const char *label, const char *value) { if (U.pop) pop(label, value, 100); }
void cp_acid_saved(bool ok) { if (U.pop) pop(ok ? "SAVED" : "NOT SAVED", ok ? "A / bank.json" : "IS THE CARD IN?", ok ? 100 : 0); }
void cp_acid_set_engine(const cp_acid_engine_t *e) {
    if (e) { S.e = *e; S.has_e = true; } else S.has_e = false;
    if (U.root) refresh();   /* EXPORT WAV is there only with an export */
}
void cp_acid_set_tab(acid_tab_t t) { focus_leave(); S.tab = t; S.held = 0; refresh(); }

typedef struct { int kind, a, b; bool f; } msg_t;
/* A step was played: the meters and pads of what it holds flash. */
static void flash_step(uint32_t at) {
    acid_pattern_t *pt = &S.b->pattern[S.fill ? 15 : S.pat];
    for (int v = 0; v < 11; v++) if (pt->drums[v] & (1u << S.step)) S.flash[v] = at;
    if (pt->bass[S.step].type == B_NOTE) S.flash[11] = at;
}
static void render_step(void) {
    render_top();
    if (S.tab == ACID_TAB_808) lv_obj_invalidate(U.g808); else if (S.tab == ACID_TAB_303) lv_obj_invalidate(U.lane);
}
static void apply(void *p) {
    msg_t *m = (msg_t *)p; uint32_t now = lv_tick_get();
    if (!U.root) { lv_free(m); return; }
    if (m->kind == 0) {
        S.step = m->a; S.fill = m->f; S.steps++; S.step_at = now;
        acid_pattern_t *pt = &S.b->pattern[m->f ? 15 : m->b];
        for (int v = 0; v < 11; v++) if (pt->drums[v] & (1u << m->a)) S.flash[v] = now;
        if (pt->bass[m->a].type == B_NOTE) S.flash[11] = now;
        render_step();
    } else if (m->kind == 1) { S.pat = m->a; S.ci = m->b; S.queued = -1; refresh(); }
    else { S.playing = m->f; if (!S.playing) { S.step = -1; S.fill = false; } refresh(); }
    lv_free(m);
}
static void post(int k, int a, int b, bool f) { msg_t *m = (msg_t *)lv_malloc(sizeof *m); m->kind = k; m->a = a; m->b = b; m->f = f; lv_async_call(apply, m); }
void cp_acid_on_step(int step, int pattern, bool fill) { post(0, step, pattern, fill); }
void cp_acid_on_pattern(int pattern, int ci) { post(1, pattern, ci, false); }
void cp_acid_set_playing(bool on) { post(2, 0, 0, on); }

void cp_acid_play_toggle(void) {
    if (S.playing) { E0(stop); S.playing = false; S.step = -1; S.fill = false; }
    else { if (S.chain_on) { S.ci = 0; S.pat = S.b->chain[0].pattern; } E0(play); S.playing = true; }
    refresh();
}

/* One value each, turned by @p d. */
static void turn_bpm(int d) { acid_bank_t *B = S.b; B->bpm_x10 = clampi(B->bpm_x10 + d * 10, 600, 2000); changed(); popi("BPM", B->bpm_x10 / 10, (B->bpm_x10 - 600) / 14); }
static void turn_shuffle(int d) { char b[8]; S.b->shuffle = clampi(S.b->shuffle + d * 2, 0, 100); changed(); snprintf(b, sizeof b, "%d%%", S.b->shuffle); pop("SHUFFLE", b, S.b->shuffle); }
static void turn_param808(int d) {   /* the selected tile, or the accent level when sel8 < 0 */
    acid_bank_t *B = S.b;
    if (S.sel8 < 0) { B->kit.accent_level = clampi(B->kit.accent_level + d * 2, 0, 100); changed(); popi("ACCENT", B->kit.accent_level, B->kit.accent_level); return; }
    uint8_t *v = &B->kit.p[S.voice][S.sel8];
    *v = (S.sel8 == P_VAR) ? (d > 0) : clampi(*v + d * 2, 0, 100); changed();
    char lab[20], val[12]; snprintf(lab, sizeof lab, "%s · %s", vname(S.voice), PNAME[S.sel8]); fmt_param(S.voice, S.sel8, val, sizeof val);
    pop(lab, val, S.sel8 == P_VAR ? *v * 100 : *v);
}
static void turn_note(int d) {   /* the selected 303 step's note */
    char b[8]; acid_bstep_t *s = &pat()->bass[S.bsel]; int st = s->type == B_NOTE ? acid_bstep_semis(*s) : 9;
    st = clampi(st + d, ACID_SEMIS_MIN, ACID_SEMIS_MAX); acid_bstep_set_semis(s, st); s->type = B_NOTE; note_name(*s, b, sizeof b); char lab[20]; snprintf(lab, sizeof lab, "STEP %02d", S.bsel + 1); pop(lab, b, (st + 12) * 100 / 36);
}
static void turn_knob(int k, int d) { acid_bank_t *B = S.b; B->bass.k[k] = clampi(B->bass.k[k] + d * 2, 0, 100); changed(); popi(KNAME[k], B->bass.k[k], B->bass.k[k]); }
static void turn_level(int d) {
    acid_bank_t *B = S.b; B->mix.level[S.ms] = clampi(B->mix.level[S.ms] + d * 2, 0, 100); changed();
    popi(S.ms < 11 ? vname(S.ms) : S.ms == 11 ? "BASS" : "MASTER", B->mix.level[S.ms], B->mix.level[S.ms]);
}

/* The turn of the item being edited. */
static void focus_value(int d) {
    switch (S.fk) {
    case F_PGRID: select_pattern(clampi((S.queued >= 0 ? S.queued : S.pat) + d, 0, 15)); break;
    case F_PBPM: turn_bpm(d); break;
    case F_PSHUF: turn_shuffle(d); break;
    case F_ROW8: S.cur8 = clampi(S.cur8 + d, 0, 15); break;
    case F_TILE: turn_param808(d); break;
    case F_LANE: S.bsel = clampi(S.bsel + d, 0, 15); break;
    case F_NOTE: turn_note(d); break;
    case F_KNOB: turn_knob(S.k3, d); break;
    case F_FADER: turn_level(d); break;
    case F_CHIP: if (S.fi == CX_ACC) turn_param808(d); else if (S.fi == CX_DRV) turn_knob(K_DRV, d); break;
    }
}

void cp_acid_encoder_click(void) {
    if (S.fedit) {
        if (S.fk == F_ROW8) { acid_pattern_t *p = pat(); if (S.fi < 11) p->drums[S.fi] ^= 1u << S.cur8; else p->accent ^= 1u << S.cur8; changed(); }
        else focus_leave();
        refresh(); return;
    }
    switch (S.fk) {
    case F_PLAY: cp_acid_play_toggle(); return;
    case F_TAB: cp_acid_set_tab((acid_tab_t)S.fi); return;
    case F_TG: tg_do(S.fi); return;
    case F_CHIP:
        if (S.fi == CX_ACC) { S.sel8 = -1; S.fedit = true; }
        else if (S.fi == CX_DRV) { S.drv_sel = true; S.fedit = true; }
        else { cx_do(S.fi); return; }
        break;
    case F_PCHAIN: S.chain_on = !S.chain_on; S.ci = 0; if (S.chain_on) S.queued = -1; E(chain, S.chain_on); break;
    case F_PBPM: case F_PSHUF: S.psel_shuf = S.fk == F_PSHUF; S.fedit = true; break;
    case F_TILE: {
        int k = VPAR[S.voice][S.fi];
        if (k == P_VAR) { S.sel8 = k; S.b->kit.p[S.voice][P_VAR] ^= 1; changed(); }
        else { S.sel8 = k; S.fedit = true; }
        break;
    }
    case F_ROW8: if (S.playing && S.step >= 0) S.cur8 = S.step; S.fedit = true; break;
    default: focus_select(); S.fedit = true; break;
    }
    refresh();
}
bool cp_acid_back(void) {
    if (!S.fedit) return false;
    focus_leave(); refresh(); return true;
}
void cp_acid_encoder(int d, bool held) {
    if (!d) return;
    if (held) {   /* the shortcuts of spec 3.5, wherever the frame is */
        switch (S.tab) {
        case ACID_TAB_PATT: turn_bpm(d); break;
        case ACID_TAB_808: sel_voice(clampi(S.voice + d, 0, 10)); if (S.fk == F_ROW8 && !S.fedit) S.fi = S.voice; break;
        case ACID_TAB_303: turn_knob(K_RES, d); break;
        case ACID_TAB_MIX: S.drv_sel = false; S.ms = clampi(S.ms + d, 0, 12); if (S.fk == F_FADER) S.fi = S.ms; break;
        }
    } else if (S.fedit) focus_value(d);
    else {
        fitem_t it[40]; int n = focus_items(it), at = focus_find(it, n);
        at = ((at < 0 ? 0 : at) + d % n + n) % n;
        S.fk = it[at].k; S.fi = it[at].i; S.fpos = at;
        focus_select();
    }
    refresh();
}

void cp_acid_pad(int k, bool down) {
    if (!U.root) return;    /* posted while the app was closing */
    if (k < 0 || k > 15) return;
    acid_pattern_t *p = pat(); acid_bank_t *B = S.b;
    if (!down) {
        S.held &= ~(1u << k);
        if (S.tab == ACID_TAB_808 && !S.m8_step && k == 15) { S.fill = false; E(fill, false); }
        if (S.tab == ACID_TAB_303 && !S.m3_step && k < 13) {
            if (!(S.held & 0x1FFF)) { if (S.playing && !S.pad_rec && S.trsp) { S.trsp = 0; E(transpose, 0); } if (!S.playing) E(bass_live, 0, false, false); }
        }
        refresh(); return;
    }
    switch (S.tab) {
    case ACID_TAB_PATT:
        if (S.held) { int src = 0; while (src < 15 && !(S.held >> src & 1)) ++src; if (src != k) { B->pattern[k] = B->pattern[src]; char t[24]; snprintf(t, sizeof t, "%02d -> %02d", src + 1, k + 1); pop("COPIED", t, 100); } }
        else { S.held |= 1u << k; S.psel_shuf = false; select_pattern(k); }
        break;
    case ACID_TAB_808:
        if (S.m8_step) p->drums[S.voice] ^= 1u << k;
        else if (k < 11) {   /* plays the voice and picks it: STEP, the tiles and the row frame are then its */
            E(drum_hit, k, (S.held >> 11) & 1); S.flash[k] = lv_tick_get(); sel_voice(k);
            if (S.fk == F_ROW8 && !S.fedit) S.fi = k;
        }
        else if (k == 11) S.held |= 1u << 11;
        else if (k < 15) { B->mix.group_mute ^= 1u << (k - 12); changed(); }
        else { S.fill = true; E(fill, true); }
        break;
    case ACID_TAB_303:
        if (S.m3_step) S.bsel = k;
        else if (k < 13) {
            S.held |= 1u << k; bool acc = (S.held >> 15) & 1;
            acid_bstep_t s = {}; s.note = (uint8_t)k; s.oct = S.oct; s.acc = acc; s.type = B_NOTE;
            if (S.playing && !S.pad_rec) { S.trsp = k - 9; E(transpose, S.trsp); }
            else if (S.playing && S.pad_rec && S.step >= 0) p->bass[S.step] = s;
            if (!S.playing) E(bass_live, midi_of(s), acc, true);
            S.flash[11] = lv_tick_get();
        }
        else if (k == 13) { S.oct = clampi(S.oct - 1, -1, 1); popi("OCTAVE", S.oct, (S.oct + 1) * 50); }
        else if (k == 14) { S.oct = clampi(S.oct + 1, -1, 1); popi("OCTAVE", S.oct, (S.oct + 1) * 50); }
        else S.held |= 1u << 15;
        break;
    case ACID_TAB_MIX:
        if (k < 12) B->mix.mute ^= 1u << k; else if (k == 15) B->mix.solo_bass = !B->mix.solo_bass; changed();
        break;
    }
    refresh();
}

static uint32_t dim(uint32_t c, int div) { return ((c >> 16 & 255) / div) << 16 | ((c >> 8 & 255) / div) << 8 | (c & 255) / div; }
uint32_t cp_acid_pad_color(int k) {
    if (k < 0 || k > 15) return 0;
    acid_pattern_t *p = pat(); uint32_t now = lv_tick_get(); bool blink = blinking();
    switch (S.tab) {
    case ACID_TAB_PATT: {
        bool has = has_content(&S.b->pattern[k]);
        if (k == S.pat) return LIME;
        if (k == S.queued) return blink ? AMB : 0;
        return has ? dim(LIME, 8) : 0x080808;
    }
    case ACID_TAB_808:
        if (S.m8_step) { if (S.playing && k == S.step) return 0xFFFFFF; return (p->drums[S.voice] >> k) & 1 ? VCOL[S.voice] : dim(VCOL[S.voice], 12); }
        if (k < 11) return now - S.flash[k] < 130 ? VCOL[k] : dim(VCOL[k], 8);
        if (k == 11) return (S.held >> 11) & 1 ? 0xFFFFFF : 0x202020;
        if (k < 15) return (S.b->mix.group_mute >> (k - 12)) & 1 ? RED : dim(RED, 10);
        return S.fill ? AMB : dim(AMB, 8);
    case ACID_TAB_303:
        if (S.m3_step) { if (S.playing && k == S.step) return 0xFFFFFF; if (k == S.bsel) return LIME; return p->bass[k].type == B_NOTE ? TEAL : 0x081410; }
        if (k < 13) { bool black = k == 1 || k == 3 || k == 6 || k == 8 || k == 10; return (S.held >> k) & 1 ? TEAL : dim(TEAL, black ? 14 : 6); }
        if (k == 15) return (S.held >> 15) & 1 ? AMB : dim(AMB, 8);
        return 0x303030;
    case ACID_TAB_MIX:
        if (k < 11) return acid_voice_muted(S.b, k) ? 0x100000 : VCOL[k];
        if (k == 11) return acid_voice_muted(S.b, 11) ? 0x100000 : TEAL;
        if (k == 15) return S.b->mix.solo_bass ? TEAL : dim(TEAL, 10);
        return 0;
    }
    return 0;
}

/* ---------- the screen, for a computer that shows this CrossPad */
void cp_acid_get_view(acid::View &v) {
    using V = acid::View;
    v = V();
    if (!U.root) return;
    v.flags = (S.m8_step ? V::kM8Step : 0) | (S.m3_step ? V::kM3Step : 0) | (S.pad_rec ? V::kPadRec : 0) | (S.playing ? V::kPlaying : 0)
            | (S.fill ? V::kFill : 0) | (S.chain_on ? V::kChain : 0) | (S.drv_sel ? V::kDrvSel : 0) | (S.psel_shuf ? V::kShufSel : 0)
            | (S.fedit ? V::kEdit : 0);
    v.tab = S.tab; v.voice = S.voice; v.sel8 = S.sel8; v.k3 = S.k3; v.bsel = S.bsel; v.pat = S.pat; v.queued = S.queued;
    v.step = S.step; v.ci = clampi(S.ci, 0, ACID_CHAIN - 1); v.ms = S.ms; v.oct = S.oct; v.trsp = S.trsp; v.held = S.held;
    v.fk = S.fk; v.fi = S.fi; v.fpos = S.fpos; v.cur8 = S.cur8; v.steps = S.steps;
    v.blinkMs = lv_tick_get() % 500;
    v.stepAge = clampi(lv_tick_elaps(S.step_at) / 4, 0, 255);
    if (!lv_obj_has_flag(U.pop, LV_OBJ_FLAG_HIDDEN)) {
        v.popup = true;
        snprintf(v.label, sizeof v.label, "%s", lv_label_get_text(U.pop_l));
        snprintf(v.value, sizeof v.value, "%s", lv_label_get_text(U.pop_v));
        v.pct = lv_bar_get_value(U.pop_bar);
    }
}

void cp_acid_set_shown(bool on) { S.shown = on; }

void cp_acid_show(const acid::View &v, uint32_t tick, bool bank_changed) {
    using V = acid::View;
    if (!U.root) return;
    acid::View was; cp_acid_get_view(was);
    S.shown = true;
    const bool step = v.steps != S.steps || v.step != S.step;
    /* The chips are built again by refresh(), under a finger too: only when something here differs. */
    bool other = bank_changed || (v.flags ^ was.flags) & ~V::kAsk || v.tab != was.tab || v.voice != was.voice || v.sel8 != was.sel8
        || v.k3 != was.k3 || v.bsel != was.bsel || v.pat != was.pat || v.queued != was.queued || v.ci != was.ci || v.ms != was.ms
        || v.oct != was.oct || v.trsp != was.trsp || v.held != was.held || v.fk != was.fk || v.fi != was.fi || v.fpos != was.fpos
        || v.cur8 != was.cur8;
    S.m8_step = v.flags & V::kM8Step; S.m3_step = v.flags & V::kM3Step; S.pad_rec = v.flags & V::kPadRec;
    S.playing = v.flags & V::kPlaying; S.fill = v.flags & V::kFill; S.chain_on = v.flags & V::kChain;
    S.drv_sel = v.flags & V::kDrvSel; S.psel_shuf = v.flags & V::kShufSel; S.fedit = v.flags & V::kEdit;
    S.blink_zero = tick - v.blinkMs;
    S.tab = (acid_tab_t)v.tab; S.voice = v.voice; S.sel8 = v.sel8; S.k3 = v.k3; S.bsel = v.bsel; S.pat = v.pat; S.queued = v.queued;
    S.step = v.step; S.ci = v.ci; S.ms = v.ms; S.oct = v.oct; S.trsp = v.trsp; S.held = v.held;
    S.fk = v.fk; S.fi = v.fi; S.fpos = v.fpos; S.cur8 = v.cur8; S.steps = v.steps;
    if (step && S.playing && S.step >= 0) { S.step_at = tick - v.stepAge * 4u; flash_step(S.step_at); }
    if (other) refresh(); else if (step) render_step();

    if (!v.popup) {
        if (U.pop_t) { lv_timer_delete(U.pop_t); U.pop_t = NULL; }
        lv_obj_add_flag(U.pop, LV_OBJ_FLAG_HIDDEN);
    } else if (!was.popup || strcmp(was.label, v.label) || strcmp(was.value, v.value) || was.pct != v.pct) {
        pop(v.label, v.value, v.pct);
    }
}
