// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file AcidApp.cpp
 * @brief CrossPad ACID -- the one app of the acid firmware kit: the UI
 *        (AcidUi, the prototype's screen) wired to the engine and the board.
 *
 * The engine (sequencers + 808-style drums + acid bass + mix) is an
 * IAudioNode in the platform's audio module: it runs on the render core,
 * reads the bank directly and takes the UI's requests through its ring. This
 * file is everything around it: pads, the encoder, the pad LEDs, the bank on
 * the card (loaded at start, saved by SAVE and 10 s after the last change)
 * and the way back to the main firmware (the power button's back).
 */

#if __has_include("pc_stubs/PcApp.hpp")
  #include "pc_stubs/PcApp.hpp"
#else
  #include "crosspad-gui/app/App.hpp"
#endif

#include "AcidEngine.hpp"
#include "AcidStore.hpp"
#include "AcidUi.hpp"

#include "crosspad/app/AppRegistrar.hpp"
#include "crosspad/audio/IAudioModule.hpp"
#include "crosspad/audio/IAudioNode.hpp"
#include "crosspad/pad/IPadLogicHandler.hpp"
#include "crosspad/pad/PadManager.hpp"
#include "crosspad/platform/IClock.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad-gui/components/app_icon.h"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/components/ui_modal.h"
#include "crosspad-gui/fw/IFwViewService.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/twin/app_feed.h"

#include "lvgl.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <cstring>
#include <memory>
#include <new>
#include <string>

namespace app_feed = crosspad_gui::app_feed;

namespace {

constexpr const char* kFeedApp = "Acid";  // the AppRegistry name below
constexpr uint32_t kViewMs = 33;          // the screen to a following computer, 30 a second at most
constexpr uint32_t kBankMs = 100;         // ... and the bank
constexpr uint32_t kAgainMs = 2000;       // said again: whatever set the two apart is over then

constexpr const char* kPadLogicName = "Acid";
constexpr uint32_t kPollMs = 10;          // the sequencer's step to the screen
constexpr uint32_t kLedMs = 33;           // ~30 fps on the pads
constexpr uint32_t kAutosaveMs = 10000;   // spec 4.3: 10 s without a change
constexpr float kDelaySeconds = 1.5f;
constexpr uint32_t kMaxRate = 48000;

acid_bank_t s_bank;          // ~1 kB, internal RAM: read by the render core
acid_bank_t s_savedBank;     // what is on the card, to tell a change
acid::Engine s_engine;
float* s_delay = nullptr;    // > 64 B: the allocator puts it in PSRAM

/* ── The engine in the audio module ──────────────────────────────────── */

std::atomic<bool> s_open{false};     // closed, the engine costs the render nothing

class AcidNode final : public crosspad::IAudioNode {
public:
    const char* name() const override { return "Acid"; }
    bool isGenerator() const override { return true; }
    void onPrepare(uint32_t, uint32_t sampleRate) override { s_engine.prepare((float)sampleRate); }
    void mix(float* out, uint32_t frames) override
    {
        if (s_open.load(std::memory_order_relaxed)) s_engine.render(out, frames);
    }
};
AcidNode s_node;
bool s_nodeAdded = false;

/* ── The UI's engine side ─────────────────────────────────────────────── */

void post(acid::Cmd c, int a = 0, int b = 0) { s_engine.post({c, (int16_t)a, (int16_t)b}); }

void enPlay(void*) { post(acid::Cmd::Play); }
void enStop(void*) { post(acid::Cmd::Stop); }
void enQueue(int p, void*) { post(acid::Cmd::Queue, p); }
void enSetNow(int p, void*) { post(acid::Cmd::SetNow, p); }
void enChain(bool on, void*) { post(acid::Cmd::Chain, on ? 1 : 0); }
void enFill(bool held, void*) { post(acid::Cmd::Fill, held ? 1 : 0); }
void enDrum(int v, bool acc, void*) { post(acid::Cmd::DrumHit, v, acc ? 1 : 0); }
void enBass(int midi, bool acc, bool on, void*) { post(acid::Cmd::BassLive, midi, on ? 1 : 0); (void)acc; }
void enTranspose(int semis, void*) { post(acid::Cmd::Transpose, semis); }
void enParams(void*) {}   // the engine reads the bank every block

/* A CrossPad's bank came: this card is never written with it. */
bool s_foreign = false;
bool shownOnly() { return s_foreign || app_feed::following(); }

/* The root asked for, not the whole path: the simulator takes a folder the card
 * does not have yet for one of the computer's own. */
std::string bankPath() { return crosspad_gui::getGuiPlatform().storagePath("/") + acid::kBankPath; }

/// The bank to the card; false when it was not written.
bool writeBank()
{
    if (shownOnly()) return true;   // the CrossPad saves; what it says comes
    if (!acid::bankSave(s_bank, bankPath().c_str())) return false;
    s_savedBank = s_bank;
    return true;
}

/// A save nobody asked for (autosave, leaving): only a failure is shown.
void saveNow()
{
    if (!writeBank()) cp_acid_saved(false);
}

/// SAVE: the screen shows what it came to.
bool enSave(void*) { return writeBank(); }

/* ── Pads (their own task: posted to the LVGL thread) ─────────────────── */

class AcidPadLogic : public crosspad::IPadLogicHandler {
public:
    void onActivate(crosspad::PadManager&) override {}
    void onDeactivate(crosspad::PadManager& pm) override
    {
        for (uint8_t i = 0; i < 16; ++i) pm.setPadColor(i, crosspad::RgbColor(0, 0, 0));
    }
    void onPadPress(crosspad::PadManager&, uint8_t pad, uint8_t) override { postPad(pad, true); }
    void onPadRelease(crosspad::PadManager&, uint8_t pad) override { postPad(pad, false); }
    void onPadPressure(crosspad::PadManager&, uint8_t, uint8_t) override {}
    bool buttonsOnly() const override { return true; }

private:
    static void postPad(uint8_t pad, bool down)
    {
        const uintptr_t v = (uintptr_t)pad | (down ? 0x100u : 0u);
        crosspad_gui::getGuiPlatform().postToGui(
            [](void* p) {
                const uintptr_t x = (uintptr_t)p;
                cp_acid_pad((int)(x & 0xFF), (x & 0x100u) != 0);
            },
            (void*)v);
    }
};
std::shared_ptr<AcidPadLogic> s_padLogic;

/* ── The screen ──────────────────────────────────────────────────────── */

lv_timer_t* s_poll = nullptr;
lv_timer_t* s_leds = nullptr;
lv_group_t* s_group = nullptr;
lv_group_t* s_prevGroup = nullptr;
lv_obj_t* s_input = nullptr;
uint32_t s_backToken = 0;
uint32_t s_padColor[16];
uint32_t s_stepSeq = 0, s_patternSeq = 0;
bool s_wasPlaying = false;
uint32_t s_changedAt = 0;
bool s_encDown = false, s_encTurned = false;
uint32_t s_encDownAt = 0;
constexpr uint32_t kLongPressMs = 450;   // a press this long without a turn is PLAY/STOP

lv_indev_t* navEncoder() { return crosspad_gui::getGuiPlatform().getNavigationEncoder(); }

lv_obj_t* s_ask = nullptr;   // the question below, while it is up

void leaveToMain(bool yes, void*)
{
    s_ask = nullptr;
    if (!yes || app_feed::following()) return;   // a view switches no firmware
    if (std::memcmp(&s_savedBank, &s_bank, sizeof s_bank) != 0) saveNow();
    post(acid::Cmd::Stop);
    if (!crosspad_gui::fwViewService().flowSwitchAndRestart(true))
        cp_acid_popup("NO MAIN FIRMWARE", "IN THE OTHER SLOT");
}

void askToLeave()
{
    s_ask = ui_modal_confirm("Main firmware", "Leave ACID and restart into the main firmware?", "Restart", "Cancel",
                             leaveToMain, nullptr, nullptr);
}

/// The power button's back: out of a value being edited, else to the main firmware.
bool onPowerBack(void*)
{
    if (cp_acid_back()) return true;
#ifdef ACID_SHARES_KIT
    return false;
#else
    askToLeave();
    return true;
#endif
}

/* ── The CrossPad's side of the live view ─────────────────────────────── */

struct Sender {
    uint8_t bank[acid::kBankBytes], bankSent[acid::kBankBytes];
    uint8_t view[acid::kViewBytes], viewSent[acid::kViewBytes];
    size_t bankLen = 0, viewLen = 0;
    uint32_t bankAt = 0, viewAt = 0, looked = 0, session = 0;
    acid::View now;
};
std::unique_ptr<Sender> s_send;   // only while a computer follows: PSRAM on the board, by its size

void feedOut()
{
    if (!app_feed::wanted()) {
        s_send.reset();
        return;
    }
    if (!s_send) s_send.reset(new (std::nothrow) Sender);
    if (!s_send) return;
    Sender& s = *s_send;
    const uint32_t now = lv_tick_get();
    const bool newcomer = s.session != app_feed::session();
    if (newcomer) s.bankLen = s.viewLen = 0;

    /* The bank first: the screen that follows is drawn from it. */
    if (!s.bankLen || now - s.looked >= kBankMs) {
        s.looked = now;
        const size_t n = acid::encodeBank(s_bank, s.bank);
        if (n != s.bankLen || now - s.bankAt >= kAgainMs || std::memcmp(s.bank, s.bankSent, n) != 0) {
            if (!app_feed::send(kFeedApp, s.bank, n)) return;   // the queue is full: the next tick
            std::memcpy(s.bankSent, s.bank, n);
            s.bankLen = n;
            s.bankAt = now;
        }
    }
    s.session = app_feed::session();

    if (s.viewLen && now - s.viewAt < kViewMs) return;
    cp_acid_get_view(s.now);
    if (s_ask) s.now.flags |= acid::View::kAsk;
    const size_t n = acid::encodeView(s.now, s.view);
    /* The last three bytes, the blink and the step's age, move by themselves. */
    if (n != s.viewLen || now - s.viewAt >= kAgainMs || std::memcmp(s.view, s.viewSent, n - 3) != 0) {
        if (!app_feed::send(kFeedApp, s.view, n)) return;
        std::memcpy(s.viewSent, s.view, n);
        s.viewLen = n;
        s.viewAt = now;
    }
}

#ifndef ESP_PLATFORM
/* ── The computer's side ──────────────────────────────────────────────── */

bool s_bankCame = false;

void feedIn(const uint8_t* data, size_t len, uint32_t tick)
{
    if (len && data[0] == 'B') {
        static uint8_t own[acid::kBankBytes];
        if (acid::encodeBank(s_bank, own) == len && !std::memcmp(own, data, len)) return;
        if (acid::decodeBank(data, len, s_bank)) s_foreign = s_bankCame = true;
        return;   // the screen's message follows, or cp_acid_show() below redraws it
    }
    acid::View v;
    if (!acid::decodeView(data, len, v)) return;
    s_foreign = true;
    cp_acid_show(v, tick, s_bankCame);
    s_bankCame = false;
    /* The question, for a view that came after it was asked. */
    const bool asks = (v.flags & acid::View::kAsk) != 0;
    if (asks && !s_ask) askToLeave();
    else if (!asks && s_ask) ui_modal_confirm_dismiss(s_ask, false);
}
#endif

/// The sequencer's step and pattern to the screen, and the autosave.
void poll(lv_timer_t*)
{
    feedOut();
#ifndef ESP_PLATFORM
    cp_acid_set_shown(shownOnly());
    if (app_feed::following()) {   // the sequencer on the screen is the CrossPad's
        if (s_bankCame) {          // a bank changed with the screen unchanged
            acid::View v;
            cp_acid_get_view(v);
            cp_acid_show(v, lv_tick_get(), true);
            s_bankCame = false;
        }
        return;
    }
#endif
    const uint32_t ps = s_engine.patternSeq();
    if (ps != s_patternSeq) {
        s_patternSeq = ps;
        cp_acid_on_pattern(s_engine.pattern(), s_engine.chainIndex());
    }
    const uint32_t ss = s_engine.stepSeq();
    if (ss != s_stepSeq && s_engine.playing()) {
        s_stepSeq = ss;
        cp_acid_on_step(s_engine.step(), s_engine.pattern(), s_engine.fill());
    }
    const bool playing = s_engine.playing();
    if (playing != s_wasPlaying) {
        s_wasPlaying = playing;
        cp_acid_set_playing(playing);
    }

    /* Autosave: 10 s after the bank last changed, if it differs from the card. */
    static acid_bank_t seen;
    const uint32_t now = lv_tick_get();
    if (std::memcmp(&seen, &s_bank, sizeof seen) != 0) {
        seen = s_bank;
        s_changedAt = now | 1;
    } else if (s_changedAt && now - s_changedAt > kAutosaveMs) {
        s_changedAt = 0;
        if (std::memcmp(&s_savedBank, &s_bank, sizeof s_bank) != 0) saveNow();
    }
}

void paintLeds(lv_timer_t*)
{
    crosspad::PadManager& pm = crosspad::getPadManager();
    for (uint8_t i = 0; i < 16; ++i) {
        const uint32_t c = cp_acid_pad_color(i);
        if (c == s_padColor[i]) continue;
        s_padColor[i] = c;
        pm.setPadColor(i, crosspad::RgbColor((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c));
    }
}

/* The encoder: a turn moves ACID's own focus frame (or the value being
 * edited), a turn with the knob held the tab's shortcut (spec 3.5), a click
 * presses what the frame is on, a long press with no turn PLAY/STOP. One
 * LVGL object in edit mode, so a turn is a key here and the frame is drawn
 * by the UI, not an LVGL group's focus. */
void onEncoder(lv_event_t* e)
{
    const lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) {
        s_encDown = true;
        s_encTurned = false;
        s_encDownAt = lv_tick_get();
        return;
    }
    if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        if (s_encDown && !s_encTurned && c == LV_EVENT_RELEASED) {
            if (lv_tick_elaps(s_encDownAt) >= kLongPressMs) cp_acid_play_toggle();
            else cp_acid_encoder_click();
        }
        s_encDown = false;
        if (s_group) lv_group_set_editing(s_group, true);
        return;
    }
    if (c != LV_EVENT_KEY) return;
    const uint32_t k = lv_event_get_key(e);
    if (k != LV_KEY_LEFT && k != LV_KEY_RIGHT && k != LV_KEY_ENTER) return;
    lv_event_stop_processing(e);
    if (k == LV_KEY_ENTER) return;   // the click is RELEASED's
    if (s_encDown) s_encTurned = true;
    cp_acid_encoder(k == LV_KEY_RIGHT ? 1 : -1, s_encDown);
}

lv_obj_t* lv_CreateAcid(lv_obj_t* parent, App* app)
{
    (void)app;
    static bool loaded = false;
    if (!loaded) {
        /* The card's bank, else the factory one compiled in (spec 4.3: no
         * card never stops the playing). */
        acid_bank_factory(&s_bank);
        acid::bankLoad(s_bank, bankPath().c_str());
        s_savedBank = s_bank;
        s_delay = new float[(size_t)(kMaxRate * kDelaySeconds)]();
        s_engine.init(&s_bank, s_delay, (uint32_t)(kMaxRate * kDelaySeconds));
        loaded = true;
    }
    if (!s_nodeAdded) {
        crosspad::getAudioModule().addNode(&s_node);
        s_nodeAdded = true;
    }
    s_open = true;

    static const cp_acid_engine_t eng = {enPlay,  enStop,  enQueue,     enSetNow, enChain, enFill, enDrum,
                                         enBass, enTranspose, enParams, enSave,
                                         nullptr /* export_wav: not yet, so no chip */, nullptr};
    lv_obj_t* root = cp_acid_create(parent, &s_bank);
    cp_acid_set_engine(&eng);

    s_input = lv_obj_create(root);
    lv_obj_remove_style_all(s_input);
    lv_obj_set_size(s_input, 1, 1);
    s_group = lv_group_create();
    lv_group_add_obj(s_group, s_input);
    lv_obj_add_event_cb(s_input, onEncoder, static_cast<lv_event_code_t>(LV_EVENT_KEY | LV_EVENT_PREPROCESS), nullptr);
    lv_obj_add_event_cb(s_input, onEncoder, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(s_input, onEncoder, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(s_input, onEncoder, LV_EVENT_PRESS_LOST, nullptr);
    if (lv_indev_t* nav = navEncoder()) {
        s_prevGroup = lv_indev_get_group(nav);
        lv_indev_set_group(nav, s_group);
    }
    lv_group_focus_obj(s_input);
    lv_group_set_editing(s_group, true);
    s_backToken = crosspad_gui::ui_back_push(onPowerBack, nullptr);

    if (!s_padLogic) {
        s_padLogic = std::make_shared<AcidPadLogic>();
        crosspad::getPadManager().registerPadLogic(kPadLogicName, s_padLogic);
    }
    for (auto& c : s_padColor) c = 0xFFFFFFFFu;
    s_stepSeq = s_engine.stepSeq();
    s_patternSeq = s_engine.patternSeq();
    s_poll = lv_timer_create(poll, kPollMs, nullptr);
    s_leds = lv_timer_create(paintLeds, kLedMs, nullptr);
#ifndef ESP_PLATFORM
    s_bankCame = false;
    cp_acid_set_shown(shownOnly());
    app_feed::setReceiver(feedIn);
#endif
    return root;
}

void lv_DestroyAcid(lv_obj_t* root)
{
    if (s_poll) lv_timer_delete(s_poll);
    if (s_leds) lv_timer_delete(s_leds);
    s_poll = s_leds = nullptr;
#ifndef ESP_PLATFORM
    app_feed::setReceiver(nullptr);
#endif
    s_send.reset();
    post(acid::Cmd::Stop);
    std::this_thread::sleep_for(std::chrono::milliseconds(8));   // a few blocks: the engine takes the stop
    s_open = false;
    if (std::memcmp(&s_savedBank, &s_bank, sizeof s_bank) != 0) saveNow();
    crosspad_gui::ui_back_remove(s_backToken);
    s_backToken = 0;
    if (lv_indev_t* nav = navEncoder()) lv_indev_restore_group(nav, s_prevGroup);
    if (s_group) {
        lv_group_delete(s_group);
        s_group = nullptr;
    }
    s_input = nullptr;
    cp_acid_forget();
    if (root) lv_obj_delete_async(root);
}

} // namespace

REGISTER_APP_PL(Acid, nullptr, crosspad_gui::resolveAppIcon("acid.png"), lv_CreateAcid, lv_DestroyAcid, nullptr,
                nullptr, nullptr, 0, kPadLogicName)
