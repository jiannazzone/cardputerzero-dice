// Dice pool, roll results and history. Pure logic: no LVGL, no hardware.
#pragma once

#include "crypto.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace dice {

enum class Die : uint8_t { D4, D6, D8, D10, D12, D20, D100 };
constexpr int kDieKinds = 7;
constexpr int kMaxPerKind = 20;

int sides(Die d);
const char* name(Die d);  // "d4" … "d20", "d%"
inline Die die_at(int i) { return static_cast<Die>(i); }

enum class Advantage : uint8_t { None, Advantage, Disadvantage };

struct Pool {
    std::array<int, kDieKinds> counts{};
    Advantage adv = Advantage::None;

    bool empty() const;
    int count(Die d) const { return counts[static_cast<int>(d)]; }
    bool change(Die d, int delta);  // returns true if the count changed
    std::string formula() const;    // e.g. "3d6+d8+d20"
    bool operator==(const Pool& o) const { return counts == o.counts && adv == o.adv; }
    bool operator!=(const Pool& o) const { return !(*this == o); }
};

struct DieResult {
    Die die;
    int value = 0;         // 1..sides (d%: 1..100)
    bool dropped = false;  // the losing d20 of an advantage/disadvantage pair
    bool nat20 = false;
    bool nat1 = false;
    // d% is shown as two d10s: tens "00".."90" and ones "0".."9" (00 + 0 = 100).
    std::string tens_text() const;
    std::string ones_text() const;
};

struct RollResult {
    uint64_t id = 0;
    Pool pool;
    std::vector<DieResult> dice;  // grouped by die kind; advantage d20s in roll order (either may be dropped)
    int total = 0;
    std::string sources;  // which entropy sources fed this roll, e.g. "keys 9, imu 94, battery 5"

    bool any_nat20() const;
    bool any_nat1() const;
    std::string breakdown() const;  // e.g. "d6 2 3 5 · d8 6 · d20 18 (5)"
};

// `force_d20` (debug only): 1 or 20 makes every kept d20 that value; 0 rolls normally.
RollResult roll(const Pool& pool, ChaChaRng& rng, int force_d20 = 0);

class History {
public:
    static constexpr size_t kMax = 20;
    void add(const RollResult& r);
    const std::deque<RollResult>& items() const { return items_; }  // newest first
    bool empty() const { return items_.empty(); }

private:
    std::deque<RollResult> items_;
};

}  // namespace dice
