// Input handling and app state for the dice roller. No LVGL: the screen polls this.
//
// Main screen (see docs/DESIGN.md; the M help page lists the same keys):
//   tap 3..9            +1 of d4 d6 d8 d10 d12 d20 d%   (applied on release)
//   hold 3..9 + F / X   +1 / -1 of that die per press (X down to zero removes it)
//   A / D               toggle advantage / disadvantage (d20s)
//   Enter / Space       roll          shake (IMU) rolls too
//   Backspace           clear dice
//   S save preset   L presets   Tab history   E entropy   M help   O settings (F/X move, Z/C change)
//   V                   sound on/off (saved)    Fn+S / Fn+D  speaker volume
//   Esc                 close a page; hold to quit
//   P                   toggle the FPS/CPU overlay (device builds)
//   Fn+1 / Fn+2         debug: next roll's d20s land on 1 / 20 (one shot, not on the help page)
// Pages are modal: while one is open, keys act on that page only.
#pragma once

#include "dice_colors.h"
#include "dice_model.h"
#include "entropy.h"
#include "presets.h"
#include "raw_keys.h"
#include "settings.h"

#include <cstdint>
#include <optional>
#include <string>

namespace app {

class DiceController {
public:
    enum class Overlay { None, History, Entropy, Help, Presets, SaveName, Settings };

    DiceController(platform::Entropy& entropy, dice::PresetStore& presets, dice::Settings& settings);

    void handle_key(const platform::keys::Event& ev);
    void update(uint64_t now_us);  // long-press Esc, shake-to-roll, hint expiry

    const dice::Pool& pool() const { return pool_; }
    const std::optional<dice::RollResult>& result() const { return result_; }
    bool result_matches_pool() const { return result_ && result_->pool == pool_; }
    const dice::History& history() const { return history_; }
    const dice::PresetStore& presets() const { return presets_; }
    Overlay overlay() const { return overlay_; }
    int held_die() const { return held_die_; }
    const std::string& hint() const { return hint_; }
    bool quit_requested() const { return quit_; }
    bool perf_overlay() const { return perf_; }
    bool sound_on() const { return settings_.sound; }
    bool dice_3d() const { return settings_.dice_3d; }
    int dice_color() const { return dice::dice_color_index(settings_.dice_color); }  // into kDiceColors
    int settings_selection() const { return settings_sel_; }
    enum SettingsRow { kRowLook, kRowColor, kRowSound, kSettingsRows };
    // Number of key-click sounds owed since the last call (dice added/removed, list moves, typing).
    int take_clicks() { int c = clicks_; clicks_ = 0; return c; }
    bool has_imu() const { return entropy_.has_imu(); }
    bool shaking() const { return entropy_.shaking() && !pool_.empty() && overlay_ == Overlay::None; }
    float shake_energy() const { return entropy_.shake_energy(); }

    // Preset list / name entry state.
    int preset_selection() const { return preset_sel_; }
    bool delete_armed() const { return delete_armed_; }
    const std::string& name_text() const { return name_; }
    bool name_pristine() const { return name_pristine_; }  // prefilled; first keystroke replaces it

    // Bumped on every visible state change, so the screen knows when to rebuild.
    uint32_t version() const { return version_; }
    // Set when a new roll result exists; the screen consumes it to start the animation.
    bool take_new_roll() { bool r = new_roll_; new_roll_ = false; return r; }
    // Seed for purely visual randomness (number spin), derived from the roll seed.
    const dice::Blake2s::Digest& anim_seed() const { return anim_seed_; }

private:
    void handle_main_key(uint16_t code, uint64_t now);
    void handle_presets_key(uint16_t code, uint64_t now);
    void handle_name_key(uint16_t code, uint64_t now);
    void handle_settings_key(uint16_t code, uint64_t now);
    void toggle_sound(uint64_t now);
    void open(Overlay o);
    void roll_now();
    void set_hint(const std::string& text, uint64_t now_us, uint64_t ttl_us = 1500000);
    void touch() { ++version_; }

    platform::Entropy& entropy_;
    dice::PresetStore& presets_;
    dice::Settings& settings_;
    int clicks_ = 0;
    int force_d20_ = 0;  // debug: 0, 1 or 20 for the next roll
    dice::Pool pool_;
    std::optional<dice::RollResult> result_;
    dice::History history_;
    Overlay overlay_ = Overlay::None;
    uint64_t roll_counter_ = 0;
    dice::Blake2s::Digest anim_seed_{};

    bool shift_held_ = false;
    int held_die_ = -1;          // die key currently held (index), -1 if none
    bool held_chorded_ = false;  // F/X used while holding: don't add one on release
    uint64_t esc_down_us_ = 0;
    bool esc_consumed_ = false;
    std::string hint_;
    uint64_t hint_until_us_ = 0;
    bool quit_ = false;
    bool perf_ = false;
    bool new_roll_ = false;
    uint32_t version_ = 1;

    int preset_sel_ = 0;
    int settings_sel_ = 0;
    bool delete_armed_ = false;
    std::string name_;
    bool name_pristine_ = false;
};

}  // namespace app
