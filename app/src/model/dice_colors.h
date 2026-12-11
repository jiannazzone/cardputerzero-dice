// Dice colour palettes (the Settings page's "Dice colour"). Plain 0xRRGGBB values; the view turns
// them into shading. One palette colours every die; crits and the dropped advantage d20 keep their
// own fixed colours so they always read the same.
#pragma once

#include <cstdint>
#include <string>

namespace dice {

struct DiceColors {
    const char* id;    // saved in settings.txt (color=<id>)
    const char* name;  // shown on the Settings page
    uint32_t dark, light, ink;  // 3D: body in shadow, body in full light, numbers
    uint32_t flat;              // flat look: outline and number
    // A palette too close to the nat-1 red gets its own nat-1 look instead (0 = use the default).
    uint32_t nat1_dark = 0, nat1_light = 0, nat1_ink = 0;
};

constexpr DiceColors kDiceColors[] = {
    {"teal", "Teal", 0x063a30, 0x7fd8b8, 0xf4f1e6, 0x5dcaa5},
    {"bone", "Bone", 0x3a3833, 0xefe9da, 0x23211d, 0xe8e2d2},
    // Red dice: a nat 1 turns near-black with glowing red numbers, so it still stands out.
    {"red", "Red", 0x3d0c0c, 0xe8605c, 0xfff6ea, 0xe8605c, 0x120606, 0x3a1515, 0xff5a4c},
    {"amber", "Amber", 0x3a2406, 0xf0b040, 0x2a1a06, 0xf0b040},
    {"blue", "Blue", 0x0a2246, 0x5aa0f0, 0xf4f1e6, 0x6aaaf0},
    {"violet", "Violet", 0x1d1848, 0x8f86e6, 0xfad79a, 0x9f96f0},
    {"rose", "Rose", 0x40102a, 0xf088b8, 0xfff2f6, 0xf088b8},
    // Gold numbers keep onyx dice apart from the grey dropped d20.
    {"onyx", "Onyx", 0x0c0d10, 0x50586a, 0xf0c860, 0xf0c860},
};
constexpr int kDiceColorCount = int(sizeof kDiceColors / sizeof kDiceColors[0]);

// Index of the palette with this id, or 0 (teal) if there's none.
inline int dice_color_index(const std::string& id) {
    for (int i = 0; i < kDiceColorCount; ++i)
        if (id == kDiceColors[i].id) return i;
    return 0;
}

}  // namespace dice
