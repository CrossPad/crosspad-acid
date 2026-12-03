// SPDX-License-Identifier: GPL-3.0-or-later
// CrossPad ACID — factory bank A, from "LVGL PROTO/lvgl_acid/acid_model.c".
#include "AcidModel.hpp"
#include <cstring>

static uint16_t bits(const char *s) { uint16_t m = 0; for (int i = 0; i < 16 && s[i]; i++) if (s[i] == 'x') m |= 1u << i; return m; }

/* tokens: "-" rest, "~" tie, else NOTE[#] OCT(L/M/H) flags(a,s): "AMa", "D#Ha", "GMs" */
static void bass(acid_pattern_t *p, const char *line) {
    static const char *NN = "C C#D D#E F F#G G#A A#B ";
    int i = 0; const char *c = line;
    while (*c && i < 16) {
        while (*c == ' ') c++;
        acid_bstep_t s = {};
        if (*c == '-') { s.type = B_REST; c++; }
        else if (*c == '~') { s.type = B_TIE; c++; }
        else {
            char n[3] = {c[0], c[1] == '#' ? '#' : ' ', 0}; c += (c[1] == '#') ? 2 : 1;
            for (int k = 0; k < 12; k++) if (NN[k * 2] == n[0] && NN[k * 2 + 1] == n[1]) s.note = k;
            s.oct = (*c == 'L') ? -1 : (*c == 'H') ? 1 : 0; c++;
            while (*c == 'a' || *c == 's') { if (*c == 'a') s.acc = 1; else s.slide = 1; c++; }
            s.type = B_NOTE;
        }
        p->bass[i++] = s;
    }
}

void acid_bank_factory(acid_bank_t *b) {
    memset(b, 0, sizeof *b);
    strcpy(b->name, "A"); b->bpm_x10 = 1240; b->shuffle = 12;
    static const uint8_t DEC[11] = {38, 40, 45, 45, 45, 40, 45, 40, 50, 40, 40}, LVL[11] = {95, 85, 80, 80, 80, 75, 85, 70, 60, 70, 75};
    for (int v = 0; v < 11; v++) { b->kit.p[v][P_TUNE] = 50; b->kit.p[v][P_TONE] = 50; b->kit.p[v][P_DECAY] = DEC[v]; b->kit.p[v][P_SNAPPY] = 60; b->kit.p[v][P_LEVEL] = LVL[v]; }
    b->kit.accent_level = 70;
    b->bass = acid_bass303_t{0, 0, {38, 74, 58, 42, 65, 28}, DLY_8D, 38};
    static const uint8_t ML[13] = {85, 80, 78, 78, 78, 70, 80, 70, 60, 72, 75, 88, 85}; memcpy(b->mix.level, ML, 13);
    for (int i = 0; i < 16; i++) b->pattern[i].length = 16;
    const char *L1 = "AMa AM AHs AM CHa AM - GMs AMa AH EMs ~ AMa CHs D#Ha AM";
    acid_pattern_t *p = &b->pattern[0];
    p->drums[V_BD] = bits("x...x...x...x..."); p->drums[V_CH] = bits("..x...x...x...x."); p->drums[V_CP] = bits("....x.......x..."); p->accent = bits("x.......x......."); bass(p, L1);
    p = &b->pattern[1];
    p->drums[V_BD] = bits("x...x...x...x..x"); p->drums[V_SD] = bits("....x.......x..."); p->drums[V_CH] = bits(".x.x.x.x.x.x.x.x"); p->drums[V_OH] = bits("..x...x...x...x."); p->drums[V_CB] = bits(".......x......x."); p->accent = bits("x...x...x...x...");
    bass(p, "AMa - AM AHs - AMa GMs AM CHa - AM AHa EMs EM AMa -");
    p = &b->pattern[2];
    p->drums[V_BD] = bits("x..x..x...x..x.."); p->drums[V_SD] = bits("....x..x....x..."); p->drums[V_CH] = bits("xxxxxxxxxxxxxxxx"); p->drums[V_RS] = bits(".x.....x.....x.."); p->drums[V_LT] = bits("..........x..x.."); p->accent = bits("x...x...x...x...");
    bass(p, "CMa CM D#Ms CM GMa CM A#Ls CM CMa CHs CM D#Ma FMs GM CM -");
    p = &b->pattern[3];
    p->drums[V_CY] = bits("x..............."); p->drums[V_CH] = bits("..x...x...x...x."); bass(p, "AM ~ ~ ~ - - AHs AM ~ ~ ~ - - - EMs AM");
    p = &b->pattern[15];
    p->drums[V_BD] = bits("x...x...x...xxxx"); p->drums[V_SD] = bits("x.x.xxxxxxxxxxxx"); p->drums[V_CP] = bits("............xxxx"); p->accent = bits("........xxxxxxxx"); bass(p, L1);
    b->chain[0] = acid_chain_t{0, 2}; b->chain[1] = acid_chain_t{1, 2}; b->chain[2] = acid_chain_t{2, 1}; b->chain[3] = acid_chain_t{3, 1}; b->chain_len = 4;
}

bool acid_voice_muted(const acid_bank_t *b, int v) {
    if (b->mix.solo_bass && v != 11) return true;
    if (b->mix.mute & (1u << v)) return true;
    return v < 11 && (b->mix.group_mute & (1u << ACID_GROUP[v]));
}
