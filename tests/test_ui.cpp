// SPDX-License-Identifier: GPL-3.0-or-later
// Host test of the ACID screen (AcidUi.cpp) on LVGL: a 320 x 240 buffer for a
// display and a scripted finger. What the MIX tab's SAVE and EXPORT WAV tell
// the player: SAVED only when the bank was written, no file named that was
// never made, and every message whole in the popup; and what the 303 tab's RND
// writes into the pattern: notes a step can hold, in A minor, the seven of
// them alike. Built by CMakeLists.txt.
// Exit 0 = passed. ACID_UI_SHOTS=<dir> writes the frames there as .ppm.
#include "AcidUi.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int kW = 320, kH = 240;

int failures = 0;
void check(bool ok, const std::string& what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

uint32_t g_ms = 0;
uint32_t tick_cb() { return g_ms; }
uint16_t g_fb[kW * kH];
bool g_down = false;
lv_point_t g_at = {0, 0};

void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px)
{
    const uint16_t* s = (const uint16_t*)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) g_fb[y * kW + x] = *s++;
    lv_display_flush_ready(d);
}
void read_cb(lv_indev_t*, lv_indev_data_t* data)
{
    data->point = g_at;
    data->state = g_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
void run(int ms)
{
    for (int i = 0; i < ms; i += 5) { g_ms += 5; lv_timer_handler(); }
}

/* FILES: the frame as <dir>/<name>.ppm, to look at. */
void shot(const char* name)
{
    const char* dir = getenv("ACID_UI_SHOTS");
    if (!dir) return;
    lv_obj_invalidate(lv_screen_active());
    run(40);
    FILE* f = fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", kW, kH);
    for (int i = 0; i < kW * kH; i++) {
        const uint16_t c = g_fb[i];
        const uint8_t rgb[3] = {(uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/* The label showing @p text now (hidden subtrees skipped), or null. */
lv_obj_t* find_text(lv_obj_t* o, const char* text)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return nullptr;
    if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), text)) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
        if (lv_obj_t* r = find_text(lv_obj_get_child(o, i), text)) return r;
    return nullptr;
}
/* Every text on the screen now that contains @p part. */
void texts_with(lv_obj_t* o, const char* part, std::vector<std::string>& out)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), part)) out.push_back(lv_label_get_text(o));
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) texts_with(lv_obj_get_child(o, i), part, out);
}
/* A label that reaches past the box it sits in: LVGL cuts it there. */
bool whole(lv_obj_t* label)
{
    lv_obj_update_layout(label);
    lv_area_t a, p;
    lv_obj_get_coords(label, &a);
    lv_obj_get_coords(lv_obj_get_parent(label), &p);
    return a.x1 >= p.x1 && a.y1 >= p.y1 && a.x2 <= p.x2 && a.y2 <= p.y2;
}

lv_obj_t* g_root = nullptr;

/* A finger on the context chip named @p text; false when there is none. */
bool tap_chip(const char* text)
{
    lv_obj_t* l = find_text(g_root, text);
    if (!l) return false;
    lv_obj_update_layout(g_root);
    lv_area_t a;
    lv_obj_get_coords(lv_obj_get_parent(l), &a);
    g_at = {(int32_t)((a.x1 + a.x2) / 2), (int32_t)((a.y1 + a.y2) / 2)};
    g_down = true; run(60);
    g_down = false; run(60);
    return true;
}
/* Past the popup's 900 ms. */
void popup_gone() { run(1200); }

/* The glue's side (AcidApp.cpp), scripted. */
bool g_cardOk = true;
int g_saves = 0, g_exports = 0;
bool enSave(void*)
{
    ++g_saves;
    return g_cardOk;
}
const char* g_exported = nullptr;   /* the file an export wrote, null = it failed */
void enExport(void*)
{
    ++g_exports;
    if (g_exported) cp_acid_popup("EXPORT WAV", g_exported);
    else cp_acid_popup("NO EXPORT", "IS THE CARD IN?");
}

} // namespace

int main()
{
    lv_init();
    lv_tick_set_cb(tick_cb);
    static uint16_t buf[kW * kH];
    lv_display_t* d = lv_display_create(kW, kH);
    lv_display_set_buffers(d, buf, nullptr, sizeof buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    lv_indev_t* in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, read_cb);

    static acid_bank_t bank;
    acid_bank_factory(&bank);
    g_root = cp_acid_create(lv_screen_active(), &bank);
    cp_acid_engine_t eng = {};
    eng.save = enSave;
    cp_acid_set_engine(&eng);
    cp_acid_set_tab(ACID_TAB_MIX);
    run(50);

    /* SAVE with no card: the player is told so, and is not told SAVED. */
    g_cardOk = false;
    check(tap_chip("SAVE"), "MIX has a SAVE chip");
    check(g_saves == 1, "SAVE asks the glue to write the bank, once");
    check(find_text(g_root, "NOT SAVED") != nullptr, "a failed SAVE says NOT SAVED");
    check(find_text(g_root, "SAVED") == nullptr, "a failed SAVE does not say SAVED");
    check(find_text(g_root, "A / bank.json") == nullptr, "a failed SAVE names no file");
    shot("save_failed");
    popup_gone();
    check(find_text(g_root, "NOT SAVED") == nullptr, "the popup leaves");

    /* SAVE with a card. */
    g_cardOk = true;
    tap_chip("SAVE");
    check(g_saves == 2, "SAVE asks again");
    check(find_text(g_root, "SAVED") != nullptr, "a written bank says SAVED");
    check(find_text(g_root, "A / bank.json") != nullptr, "and names the file");
    shot("saved");
    popup_gone();

    /* The autosave's failure (the glue's) reads the same. */
    cp_acid_saved(false);
    run(20);
    check(find_text(g_root, "NOT SAVED") != nullptr && find_text(g_root, "SAVED") == nullptr, "a failed autosave says NOT SAVED");
    popup_gone();

    /* EXPORT WAV: a glue with no export has no chip to promise one. */
    check(find_text(g_root, "EXPORT WAV") == nullptr, "no export in the glue: no EXPORT WAV chip");
    check(find_text(g_root, "SAVE") != nullptr && find_text(g_root, "BANK A") != nullptr, "the rest of the MIX row stays");
    shot("mix");

    /* With an export, the chip is back and names only what the glue reports. */
    eng.export_wav = enExport;
    cp_acid_set_engine(&eng);
    run(20);
    check(tap_chip("EXPORT WAV"), "an export in the glue: the chip is there");
    {
        std::vector<std::string> wavs;
        texts_with(g_root, ".wav", wavs);
        check(g_exports == 1, "EXPORT WAV asks the glue, once");
        check(wavs.empty(), "a failed export names no .wav" + (wavs.empty() ? std::string() : ": '" + wavs[0] + "'"));
        check(find_text(g_root, "NO EXPORT") != nullptr, "and the glue's message stays up");
        popup_gone();
    }
    g_exported = "A_03.wav";
    tap_chip("EXPORT WAV");
    check(find_text(g_root, "A_03.wav") != nullptr && find_text(g_root, "A_01.wav") == nullptr, "a written export shows the glue's file name");
    popup_gone();

    /* Every message the app puts in the popup is whole in it. */
    static const char* MSG[][2] = {
        {"SAVED", "A / bank.json"},
        {"NOT SAVED", "IS THE CARD IN?"},
        {"NO MAIN FIRMWARE", "IN THE OTHER SLOT"},   /* AcidApp.cpp, leaving with an empty other slot */
        {"SHUFFLE", "100%"},
    };
    for (const auto& m : MSG) {
        cp_acid_popup(m[0], m[1]);
        run(20);
        lv_obj_t* l = find_text(g_root, m[0]);
        lv_obj_t* v = find_text(g_root, m[1]);
        lv_area_t pa = {0, 0, 0, 0};
        if (v) { lv_obj_update_layout(v); lv_obj_get_coords(lv_obj_get_parent(v), &pa); }
        check(l && v && whole(l) && whole(v), std::string("popup '") + m[0] + " / " + m[1] + "' is whole");
        check(pa.x1 >= 4 && pa.x2 <= kW - 5 && pa.x1 + pa.x2 >= kW - 2 && pa.x1 + pa.x2 <= kW, std::string("popup '") + m[0] + "' is on the screen, centred");
        if (!strcmp(m[0], "NO MAIN FIRMWARE")) shot("no_main_firmware");
        popup_gone();
    }

    /* 303's RND ("RANDOMIZE / A minor"): every note it writes is one the step
     * can hold (0..12, the note-name table's length), is in A minor, and the
     * seven notes of the scale come up alike: a note that wrapped in the
     * 4-bit field would come back as another one. */
    cp_acid_set_tab(ACID_TAB_303);
    run(50);
    {
        static const bool kAMinor[12] = {true, false, true, false, true, true, false, true, false, true, false, true};
        const int kTaps = 300;
        int taps = 0, rewrote = 0, notes = 0, past = 0, off = 0, octOff = 0, lo = 127, hi = 0, pc[12] = {};
        for (int t = 0; t < kTaps; t++) {
            acid_pattern_t before = bank.pattern[0];
            if (!tap_chip("RND")) break;
            ++taps;
            if (t == 0) {
                check(find_text(g_root, "RANDOMIZE") != nullptr && find_text(g_root, "A minor") != nullptr, "RND says RANDOMIZE / A minor");
            }
            if (std::memcmp(&before, &bank.pattern[0], sizeof before) != 0) ++rewrote;
            for (int i = 0; i < ACID_STEPS; i++) {
                const acid_bstep_t s = bank.pattern[0].bass[i];
                if (s.type != B_NOTE) continue;
                ++notes;
                if (s.note > 12) ++past;
                if (s.oct < -1 || s.oct > 1) ++octOff;
                const int midi = 24 + s.note + 12 * (s.oct + 1);
                if (!kAMinor[midi % 12]) ++off;
                ++pc[midi % 12];
                lo = midi < lo ? midi : lo;
                hi = midi > hi ? midi : hi;
            }
        }
        popup_gone();
        shot("rnd_lane");
        char what[160];
        check(taps == kTaps && rewrote == kTaps, "303 has a RND chip and every tap rewrites the pattern");
        std::snprintf(what, sizeof what, "RND: no note past the 13 names a step has (%d of %d notes)", past, notes);
        check(notes > 0 && past == 0 && octOff == 0, what);
        std::snprintf(what, sizeof what, "RND: every note in A minor (%d of %d outside)", off, notes);
        check(off == 0, what);
        int least = notes, most = 0;
        for (int k = 0; k < 12; k++) if (kAMinor[k]) { least = pc[k] < least ? pc[k] : least; most = pc[k] > most ? pc[k] : most; }
        std::snprintf(what, sizeof what, "RND: the seven notes come up alike (%d..%d of %d, a seventh is %d)", least, most, notes, notes / 7);
        check(notes > 0 && least * 100 >= notes * 12 && most * 100 <= notes * 17, what);
        std::snprintf(what, sizeof what, "RND: from the low octave to the high one, inside the lane (MIDI %d..%d)", lo, hi);
        check(lo >= 24 && lo < 36 && hi > 55 && hi <= 60, what);
    }

    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
