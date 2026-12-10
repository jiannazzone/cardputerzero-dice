// Input handling and app state for the dice roller. No LVGL: the screen polls this.
//
// Controls (see docs/DESIGN.md):
//   tap 3..9            +1 of d4 d6 d8 d10 d12 d20 d%   (applied on release)
//   hold 3..9 + F / X   +1 / -1 of that die per press
//   Shift + 3..9        -1 of that die
//   A / D               toggle advantage / disadvantage (d20s)
//   Enter / Space       roll          shake (IMU) rolls too
//   Backspace           clear         Tab history    E entropy view
//   Esc                 close overlay; hold to quit
//   P                   toggle the FPS/CPU overlay (device builds)
#pragma once

#include "dice_model.h"
#include "entropy.h"
#include "raw_keys.h"

#include <cstdint>
#include <optional>
#include <string>

namespace app {

class DiceController {
public:
    enum class Overlay { None, History, Entropy };

    explicit DiceController(platform::Entropy& entropy);

    void handle_key(const platform::keys::Event& ev);
    void update(uint64_t now_us);  // long-press Esc, shake-to-roll, hint expiry

    const dice::Pool& pool() const { return pool_; }
    const std::optional<dice::RollResult>& result() const { return result_; }
    bool result_matches_pool() const { return result_ && result_->pool == pool_; }
    const dice::History& history() const { return history_; }
    Overlay overlay() const { return overlay_; }
    int held_die() const { return held_die_; }
    const std::string& hint() const { return hint_; }
    bool quit_requested() const { return quit_; }
    bool perf_overlay() const { return perf_; }
    bool has_imu() const { return entropy_.has_imu(); }
    bool shaking() const { return entropy_.shaking() && !pool_.empty(); }
    float shake_energy() const { return entropy_.shake_energy(); }

    // Bumped on every visible state change, so the screen knows when to rebuild.
    uint32_t version() const { return version_; }
    // Set when a new roll result exists; the screen consumes it to start the settle animation.
    bool take_new_roll() { bool r = new_roll_; new_roll_ = false; return r; }
    // Seed for purely visual randomness (tumble flicker), derived from the roll seed.
    const dice::Blake2s::Digest& anim_seed() const { return anim_seed_; }

private:
    void roll_now();
    void set_hint(const std::string& text, uint64_t now_us, uint64_t ttl_us = 1500000);
    void touch() { ++version_; }

    platform::Entropy& entropy_;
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
};

}  // namespace app
