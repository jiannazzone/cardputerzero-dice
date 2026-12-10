// Saved dice presets ("Longsword" = 1d8+2d6). Dice only: advantage is chosen per roll.
// Stored as plain text, one preset per line: <name>\t<d4>,<d6>,<d8>,<d10>,<d12>,<d20>,<d%>
#pragma once

#include "dice_model.h"

#include <array>
#include <string>
#include <vector>

namespace dice {

struct Preset {
    std::string name;
    std::array<int, kDieKinds> counts{};
    std::string formula() const;
};

class PresetStore {
public:
    static constexpr size_t kMaxPresets = 30;
    static constexpr size_t kMaxNameLength = 20;

    // Default location: $XDG_CONFIG_HOME/cardputer-dice/presets.txt or ~/.config/cardputer-dice/presets.txt
    static std::string default_path();

    explicit PresetStore(std::string path = default_path());
    void load();
    bool save() const;

    const std::vector<Preset>& items() const { return items_; }
    // Adds or replaces (same name, case-insensitive). Returns the preset's index, -1 if full.
    int upsert(const Preset& p);
    void remove(size_t index);

private:
    std::string path_;
    std::vector<Preset> items_;
};

}  // namespace dice
