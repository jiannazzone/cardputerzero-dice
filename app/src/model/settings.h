// Small persisted app settings (~/.config/cardputer-dice/settings.txt, "key=value" lines).
#pragma once

#include <string>

namespace dice {

struct Settings {
    bool sound = true;
    bool dice_3d = true;  // dice look: 3D (default) or flat outlines

    static std::string default_path();
    static Settings load(const std::string& path = default_path());
    bool save(const std::string& path = default_path()) const;
};

}  // namespace dice
