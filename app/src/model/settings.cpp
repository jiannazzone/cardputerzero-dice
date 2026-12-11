#include "settings.h"

#include "config_files.h"
#include "dice_colors.h"

#include <fstream>

namespace dice {

std::string Settings::default_path() {
    const std::string dir = config_dir();
    return dir.empty() ? std::string() : dir + "/settings.txt";
}

Settings Settings::load(const std::string& path) {
    Settings s;
    if (path.empty()) return s;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        if (line == "sound=off") s.sound = false;
        if (line == "sound=on") s.sound = true;
        if (line == "look=flat") s.dice_3d = false;
        if (line == "look=3d") s.dice_3d = true;
        if (line.rfind("color=", 0) == 0) s.dice_color = kDiceColors[dice_color_index(line.substr(6))].id;
    }
    return s;
}

bool Settings::save(const std::string& path) const {
    return write_private_file(path, std::string("sound=") + (sound ? "on" : "off") + "\nlook=" +
                                        (dice_3d ? "3d" : "flat") + "\ncolor=" + dice_color + "\n");
}

}  // namespace dice
