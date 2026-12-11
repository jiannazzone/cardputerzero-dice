#include "dice_controller.h"

#include "audio.h"
#include "system_volume.h"

#include <algorithm>
#include <cctype>

namespace app {
namespace k = platform::keys;

namespace {
constexpr uint64_t kLongPressUs = 700000;

int die_for_key(uint16_t code) {
    if (code >= k::k3 && code <= k::k9) return code - k::k3;  // 3..9 -> d4..d%
    return -1;
}

// Characters allowed in preset names, by evdev code (US layout, as the CardputerZero reports).
char char_for_key(uint16_t code, bool shift) {
    static const char* row1 = "qwertyuiop";  // codes 16..25
    static const char* row2 = "asdfghjkl";   // codes 30..38
    static const char* row3 = "zxcvbnm";     // codes 44..50
    char c = 0;
    if (code >= k::k1 && code <= k::k9) c = char('1' + (code - k::k1));
    else if (code == k::k0) c = '0';
    else if (code >= 16 && code <= 25) c = row1[code - 16];
    else if (code >= 30 && code <= 38) c = row2[code - 30];
    else if (code >= 44 && code <= 50) c = row3[code - 44];
    else if (code == k::kSpace) c = ' ';
    else if (code == 71) c = '-';  // Sym + '-' on the CardputerZero keymap
    else if (code == 72) c = '+';
    if (shift && c >= 'a' && c <= 'z') c = char(std::toupper(static_cast<unsigned char>(c)));
    return c;
}

std::string trim(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}
}  // namespace

DiceController::DiceController(platform::Entropy& entropy, dice::PresetStore& presets, dice::Settings& settings)
    : entropy_(entropy), presets_(presets), settings_(settings) {
    platform::audio::set_muted(!settings_.sound);
}

void DiceController::set_hint(const std::string& text, uint64_t now_us, uint64_t ttl_us) {
    hint_ = text;
    hint_until_us_ = ttl_us ? now_us + ttl_us : 0;
    touch();
}

void DiceController::open(Overlay o) {
    overlay_ = overlay_ == o ? Overlay::None : o;  // the opening key also closes its page
    delete_armed_ = false;
    held_die_ = -1;
    touch();
}

void DiceController::handle_key(const k::Event& ev) {
    entropy_.add_key(ev.code, ev.pressed, ev.time_us);
    const uint64_t now = k::now_us();

    if (ev.code == k::kSimShake) {
        entropy_.set_simulated_shake(ev.pressed);
        return;
    }
    if (ev.code == k::kLeftShift || ev.code == k::kRightShift) {
        shift_held_ = ev.pressed;
        return;
    }
    if (ev.code == k::kSym || ev.code == k::kFn) return;
    if (ev.code == k::kVolumeUp || ev.code == k::kVolumeDown) {
        if (ev.pressed) platform::volume::step(ev.code == k::kVolumeUp ? 5 : -5);
        return;
    }

    if (ev.code == k::kEsc) {
        if (ev.pressed) {
            esc_down_us_ = now;
            esc_consumed_ = false;
            if (overlay_ != Overlay::None) {
                overlay_ = Overlay::None;
                esc_consumed_ = true;
                touch();
            } else {
                set_hint("Hold Esc to quit", now, 0);
            }
        } else {
            esc_down_us_ = 0;
            if (!esc_consumed_) set_hint("", now, 0);
        }
        return;
    }

    switch (overlay_) {
        case Overlay::SaveName:
            if (ev.pressed) handle_name_key(ev.code, now);
            return;
        case Overlay::Presets:
            if (ev.pressed) handle_presets_key(ev.code, now);
            return;
        case Overlay::Settings:
            if (ev.pressed) handle_settings_key(ev.code, now);
            return;
        case Overlay::Help:
        case Overlay::History:
        case Overlay::Entropy:
            if (!ev.pressed) return;
            if (ev.code == k::kM) open(Overlay::Help);
            else if (ev.code == k::kO) open(Overlay::Settings);
            else if (ev.code == k::kTab) open(Overlay::History);
            else if (ev.code == k::kE) open(Overlay::Entropy);
            else if (ev.code == k::kL) open(Overlay::Presets);
            else if (ev.code == k::kEnter || ev.code == k::kSpace) {
                overlay_ = Overlay::None;
                handle_main_key(ev.code, now);  // Enter from a page still rolls
            }
            return;
        case Overlay::None:
            break;
    }

    // Die keys: tap adds one on release; hold + F/X adds/removes (down to zero).
    const int die = die_for_key(ev.code);
    if (die >= 0) {
        if (ev.pressed) {
            held_die_ = die;
            held_chorded_ = false;
            touch();
        } else if (held_die_ == die) {
            if (!held_chorded_ && pool_.change(dice::die_at(die), +1)) ++clicks_;
            held_die_ = -1;
            touch();
        }
        return;
    }
    if (ev.pressed) handle_main_key(ev.code, now);
}

void DiceController::handle_main_key(uint16_t code, uint64_t now) {
    switch (code) {
        case k::kF:
        case k::kUp:
            if (held_die_ >= 0) {
                if (pool_.change(dice::die_at(held_die_), +1)) ++clicks_;
                held_chorded_ = true;
                touch();
            }
            break;
        case k::kX:
        case k::kDown:
            if (held_die_ >= 0) {
                if (pool_.change(dice::die_at(held_die_), -1)) ++clicks_;
                held_chorded_ = true;
                touch();
            }
            break;
        case k::kA:
            pool_.adv = pool_.adv == dice::Advantage::Advantage ? dice::Advantage::None : dice::Advantage::Advantage;
            touch();
            break;
        case k::kD:
            pool_.adv =
                pool_.adv == dice::Advantage::Disadvantage ? dice::Advantage::None : dice::Advantage::Disadvantage;
            touch();
            break;
        case k::kEnter:
        case k::kSpace:
            if (pool_.empty()) set_hint("Add dice with 3-9 first", now);
            else roll_now();
            break;
        case k::kBackspace:
            pool_ = dice::Pool{};  // dice and advantage
            result_.reset();
            touch();
            break;
        case k::kS:
            if (pool_.empty()) {
                set_hint("Pick dice first, then S to save them", now);
                break;
            }
            name_ = pool_.formula();
            name_pristine_ = true;
            open(Overlay::SaveName);
            break;
        case k::kL: open(Overlay::Presets); break;
        case k::kM: open(Overlay::Help); break;
        case k::kO: open(Overlay::Settings); break;
        case k::kTab: open(Overlay::History); break;
        case k::kE: open(Overlay::Entropy); break;
        case k::kP:
            perf_ = !perf_;
            touch();
            break;
        case k::kF1:
        case k::kF2: {
            const int v = code == k::kF1 ? 1 : 20;
            force_d20_ = force_d20_ == v ? 0 : v;  // press again to cancel
            set_hint(force_d20_ ? "DEBUG: next d20 lands on " + std::to_string(v) : "DEBUG: off", now,
                     force_d20_ ? 0 : 1500000);
            break;
        }
        case k::kV: toggle_sound(now); break;
        default:
            break;
    }
}

void DiceController::handle_name_key(uint16_t code, uint64_t now) {
    if (code == k::kEnter) {
        dice::Preset p;
        p.name = trim(name_).empty() ? pool_.formula() : trim(name_);
        p.counts = pool_.counts;
        const int index = presets_.upsert(p);
        overlay_ = Overlay::None;
        if (index < 0) set_hint("Preset list is full - delete one in L", now, 2500000);
        else if (!presets_.save()) set_hint("Couldn't write presets file", now, 2500000);
        else {
            preset_sel_ = index;
            set_hint("Saved \"" + p.name + "\" - L to load", now, 2000000);
        }
        touch();
        return;
    }
    if (code == k::kBackspace) {
        ++clicks_;
        if (name_pristine_) name_.clear();
        else if (!name_.empty()) name_.pop_back();
        name_pristine_ = false;
        touch();
        return;
    }
    const char c = char_for_key(code, shift_held_);
    if (!c) return;
    if (name_pristine_) {
        name_.clear();
        name_pristine_ = false;
    }
    if (name_.size() < dice::PresetStore::kMaxNameLength) {
        name_ += c;
        ++clicks_;
    }
    touch();
}

void DiceController::toggle_sound(uint64_t now) {
    settings_.sound = !settings_.sound;
    platform::audio::set_muted(!settings_.sound);
    settings_.save();
    if (settings_.sound) ++clicks_;  // audible confirmation
    set_hint(settings_.sound ? "Sound on" : "Sound off", now);
}

void DiceController::handle_settings_key(uint16_t code, uint64_t now) {
    switch (code) {
        case k::kF:
        case k::kUp:
            settings_sel_ = (settings_sel_ + kSettingsRows - 1) % kSettingsRows;
            ++clicks_;
            break;
        case k::kX:
        case k::kDown:
            settings_sel_ = (settings_sel_ + 1) % kSettingsRows;
            ++clicks_;
            break;
        // Every row changes the same way: Z / C step its value back / forward (the Fn arrows too).
        case k::kZ:
        case k::kC:
        case k::kLeft:
        case k::kRight: {
            const bool back = code == k::kZ || code == k::kLeft;
            if (settings_sel_ == kRowColor) {
                const int n = dice::kDiceColorCount;
                settings_.dice_color = dice::kDiceColors[(dice_color() + (back ? n - 1 : 1)) % n].id;
            } else if (settings_sel_ == kRowLook) {
                settings_.dice_3d = !settings_.dice_3d;
            } else {
                toggle_sound(now);
                break;
            }
            if (!settings_.save()) set_hint("Couldn't write settings file", now, 2500000);
            ++clicks_;
            break;
        }
        case k::kO:
            overlay_ = Overlay::None;
            break;
        case k::kM:
            overlay_ = Overlay::Help;
            break;
        default:
            return;
    }
    touch();
}

void DiceController::handle_presets_key(uint16_t code, uint64_t now) {
    const int n = static_cast<int>(presets_.items().size());
    const bool was_armed = delete_armed_;
    if (code != k::kBackspace) delete_armed_ = false;
    switch (code) {
        case k::kF:
        case k::kUp:
            if (n) {
                preset_sel_ = (preset_sel_ + n - 1) % n;
                ++clicks_;
            }
            break;
        case k::kX:
        case k::kDown:
            if (n) {
                preset_sel_ = (preset_sel_ + 1) % n;
                ++clicks_;
            }
            break;
        case k::kEnter:
            if (n) {
                const auto& p = presets_.items()[std::clamp(preset_sel_, 0, n - 1)];
                pool_.counts = p.counts;  // advantage stays as it is
                overlay_ = Overlay::None;
                set_hint("Loaded \"" + p.name + "\" - Enter to roll", now, 2000000);
            }
            break;
        case k::kBackspace:
            if (!n) break;
            if (!delete_armed_) {
                delete_armed_ = true;  // second Backspace confirms
            } else {
                presets_.remove(static_cast<size_t>(std::clamp(preset_sel_, 0, n - 1)));
                if (!presets_.save()) set_hint("Couldn't write presets file", now, 2500000);
                delete_armed_ = false;
                preset_sel_ = std::clamp(preset_sel_, 0, std::max(0, n - 2));
            }
            break;
        case k::kL:
            overlay_ = Overlay::None;
            break;
        case k::kM:
            overlay_ = Overlay::Help;
            break;
        default:
            if (was_armed != delete_armed_) touch();  // take down the "press again" prompt
            return;
    }
    touch();
}

void DiceController::roll_now() {
    if (held_die_ >= 0) held_chorded_ = true;  // its release must not change the rolled pool
    std::string sources;
    const auto seed = entropy_.draw(sources);
    dice::ChaChaRng rng(seed);
    dice::RollResult r = dice::roll(pool_, rng, force_d20_);
    r.id = ++roll_counter_;
    r.sources = sources;
    if (force_d20_) {
        r.sources += (r.sources.empty() ? "" : ", ") + std::string("FORCED nat ") + std::to_string(force_d20_) + " (debug)";
        force_d20_ = 0;
        hint_.clear();
        hint_until_us_ = 0;
    }
    const char tag[] = "anim";
    dice::Blake2s h;
    h.update(seed.data(), seed.size());
    h.update(tag, sizeof tag);
    anim_seed_ = h.finalize();
    history_.add(r);
    result_ = std::move(r);
    new_roll_ = true;
    touch();
}

void DiceController::update(uint64_t now_us) {
    entropy_.tick();
    if (esc_down_us_ && !esc_consumed_ && now_us - esc_down_us_ > kLongPressUs) {
        quit_ = true;
    }
    if (hint_until_us_ && now_us > hint_until_us_) {
        hint_.clear();
        hint_until_us_ = 0;
        touch();
    }
    if (int pct = 0; platform::volume::take_report(pct)) {
        set_hint("Volume " + std::to_string(pct) + "%", now_us);
        ++clicks_;  // let the user hear the new level
    }
    if (entropy_.take_shake_roll() && !pool_.empty() && overlay_ == Overlay::None) {
        roll_now();
    }
}

}  // namespace app
