#include "dice_controller.h"

namespace app {
namespace k = platform::keys;

namespace {
constexpr uint64_t kLongPressUs = 700000;

int die_for_key(uint16_t code) {
    if (code >= k::k3 && code <= k::k9) return code - k::k3;  // 3..9 -> d4..d%
    return -1;
}
}  // namespace

DiceController::DiceController(platform::Entropy& entropy) : entropy_(entropy) {}

void DiceController::set_hint(const std::string& text, uint64_t now_us, uint64_t ttl_us) {
    hint_ = text;
    hint_until_us_ = ttl_us ? now_us + ttl_us : 0;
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

    // Die keys: tap adds one on release; hold + F/X adjusts; Shift removes.
    const int die = die_for_key(ev.code);
    if (die >= 0) {
        if (ev.pressed) {
            if (shift_held_) {
                if (pool_.change(dice::die_at(die), -1)) touch();
                held_die_ = -1;
                return;
            }
            held_die_ = die;
            held_chorded_ = false;
            touch();
        } else if (held_die_ == die) {
            if (!held_chorded_ && pool_.change(dice::die_at(die), +1)) {
                // nothing else to do
            }
            held_die_ = -1;
            touch();
        }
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

    if (!ev.pressed) return;

    switch (ev.code) {
        case k::kF:
        case k::kUp:
            if (held_die_ >= 0) {
                pool_.change(dice::die_at(held_die_), +1);
                held_chorded_ = true;
                touch();
            }
            break;
        case k::kX:
        case k::kDown:
            if (held_die_ >= 0) {
                pool_.change(dice::die_at(held_die_), -1);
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
            if (overlay_ != Overlay::None) {
                overlay_ = Overlay::None;
                touch();
            }
            if (pool_.empty()) {
                set_hint("Add dice with 3-9", now);
            } else {
                roll_now();
            }
            break;
        case k::kBackspace:
            pool_ = dice::Pool{};
            result_.reset();
            touch();
            break;
        case k::kTab:
            overlay_ = overlay_ == Overlay::History ? Overlay::None : Overlay::History;
            touch();
            break;
        case k::kP:
            perf_ = !perf_;
            touch();
            break;
        case k::kE:
            overlay_ = overlay_ == Overlay::Entropy ? Overlay::None : Overlay::Entropy;
            touch();
            break;
        default:
            break;
    }
}

void DiceController::roll_now() {
    std::string sources;
    const auto seed = entropy_.draw(sources);
    dice::ChaChaRng rng(seed);
    dice::RollResult r = dice::roll(pool_, rng);
    r.id = ++roll_counter_;
    r.sources = sources;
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
    if (entropy_.take_shake_roll() && !pool_.empty()) {
        overlay_ = Overlay::None;
        roll_now();
    }
}

}  // namespace app
