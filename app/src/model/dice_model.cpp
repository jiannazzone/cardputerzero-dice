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
    // "d6: 6, 2, 3, 1   d8: 8   d20: 16 (8)" -- dropped advantage d20s in parentheses, written
    // after their kept partner whichever side it landed on.
    std::vector<const DieResult*> order;
    for (size_t i = 0; i < dice.size(); ++i) {
        if (dice[i].dropped && i + 1 < dice.size() && dice[i + 1].die == dice[i].die && !dice[i + 1].dropped) {
            order.push_back(&dice[i + 1]);
            order.push_back(&dice[i]);
            ++i;
        } else {
            order.push_back(&dice[i]);
        }
    }
    for (const DieResult* dp : order) {
        const DieResult& d = *dp;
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
            if (d == Die::D20 && pool.adv != Advantage::None) {
                // Both d20s stay in the order they were rolled (left, right), so the kept one is
                // on either side: always showing the loser on the right would look rigged.
                DieResult b{d, static_cast<int>(rng.roll(20))};
                if (force_d20) {  // debug: put the forced value on a random side; the other can't beat it
                    DieResult& f = rng.roll(2) == 1 ? a : b;
                    DieResult& o = &f == &a ? b : a;
                    f.value = force_d20;
                    if (pool.adv == Advantage::Advantage ? o.value > f.value : o.value < f.value) o.value = force_d20;
                }
                const bool keep_a = a.value == b.value ? rng.roll(2) == 1  // tie: either side, at random
                                    : pool.adv == Advantage::Advantage ? a.value > b.value : a.value < b.value;
                DieResult& kept = keep_a ? a : b;
                (keep_a ? b : a).dropped = true;
                kept.nat20 = kept.value == 20;
                kept.nat1 = kept.value == 1;
                r.total += kept.value;
                r.dice.push_back(a);
                r.dice.push_back(b);
                continue;
            }
            if (d == Die::D20 && force_d20) a.value = force_d20;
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
