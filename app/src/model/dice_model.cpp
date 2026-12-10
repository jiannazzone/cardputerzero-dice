#include "dice_model.h"

#include <algorithm>

namespace dice {

int sides(Die d) {
    static constexpr int kSides[kDieKinds] = {4, 6, 8, 10, 12, 20, 100};
    return kSides[static_cast<int>(d)];
}

const char* name(Die d) {
    static constexpr const char* kNames[kDieKinds] = {"d4", "d6", "d8", "d10", "d12", "d20", "d%"};
    return kNames[static_cast<int>(d)];
}

bool Pool::empty() const {
    return std::all_of(counts.begin(), counts.end(), [](int c) { return c == 0; });
}

bool Pool::change(Die d, int delta) {
    int& c = counts[static_cast<int>(d)];
    const int next = std::clamp(c + delta, 0, kMaxPerKind);
    if (next == c) return false;
    c = next;
    return true;
}

std::string Pool::formula() const {
    std::string s;
    for (int i = 0; i < kDieKinds; ++i) {
        if (!counts[i]) continue;
        if (!s.empty()) s += "+";
        if (counts[i] > 1) s += std::to_string(counts[i]);
        s += name(die_at(i));
    }
    return s;
}

std::string DieResult::tens_text() const {
    const int t = (value % 100) / 10;
    return std::to_string(t) + "0";
}

std::string DieResult::ones_text() const { return std::to_string(value % 10); }

bool RollResult::any_nat20() const {
    return std::any_of(dice.begin(), dice.end(), [](const DieResult& d) { return d.nat20; });
}

bool RollResult::any_nat1() const {
    return std::any_of(dice.begin(), dice.end(), [](const DieResult& d) { return d.nat1; });
}

std::string RollResult::breakdown() const {
    std::string s;
    Die current = Die::D4;
    bool first = true;
    // "d6: 6, 2, 3, 1   d8: 8   d20: 16 (8)" -- dropped advantage d20s in parentheses.
    for (const auto& d : dice) {
        if (first || d.die != current) {
            if (!first) s += "   ";
            s += std::string(name(d.die)) + ":";
            current = d.die;
        } else if (!d.dropped) {
            s += ",";
        }
        s += d.dropped ? " (" + std::to_string(d.value) + ")" : " " + std::to_string(d.value);
        first = false;
    }
    return s;
}

RollResult roll(const Pool& pool, ChaChaRng& rng, int force_d20) {
    RollResult r;
    r.pool = pool;
    for (int i = 0; i < kDieKinds; ++i) {
        const Die d = die_at(i);
        for (int n = 0; n < pool.counts[i]; ++n) {
            DieResult a{d, static_cast<int>(rng.roll(static_cast<uint32_t>(sides(d))))};
            if (d == Die::D20 && force_d20) a.value = force_d20;
            if (d == Die::D20 && pool.adv != Advantage::None) {
                DieResult b{d, static_cast<int>(rng.roll(20))};
                // A forced value must still be the one kept: the partner can't beat it.
                if (force_d20 && (pool.adv == Advantage::Advantage ? b.value > a.value : b.value < a.value))
                    b.value = force_d20;
                const bool keep_a = pool.adv == Advantage::Advantage ? a.value >= b.value : a.value <= b.value;
                DieResult kept = keep_a ? a : b;
                DieResult lost = keep_a ? b : a;
                lost.dropped = true;
                kept.nat20 = kept.value == 20;
                kept.nat1 = kept.value == 1;
                r.total += kept.value;
                r.dice.push_back(kept);
                r.dice.push_back(lost);
                continue;
            }
            if (d == Die::D20) {
                a.nat20 = a.value == 20;
                a.nat1 = a.value == 1;
            }
            r.total += a.value;
            r.dice.push_back(a);
        }
    }
    return r;
}

void History::add(const RollResult& r) {
    items_.push_front(r);
    while (items_.size() > kMax) items_.pop_back();
}

}  // namespace dice
