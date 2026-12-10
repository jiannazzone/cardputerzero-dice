// Where the app keeps its small text files (presets, settings), and how it writes them safely.
#pragma once

#include <string>

namespace dice {

// $XDG_CONFIG_HOME/cardputer-dice, else ~/.config/cardputer-dice (from $HOME, then the passwd
// entry). Empty if there is no private home: callers then keep data in memory only. Never /tmp.
std::string config_dir();

// Atomically replace `path` with `data`: the directory is created 0700, the content goes to a
// mkstemp file (O_EXCL, 0600, so a planted symlink can't redirect it) that is then renamed.
bool write_private_file(const std::string& path, const std::string& data);

}  // namespace dice
