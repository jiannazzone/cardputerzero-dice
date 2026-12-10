#include "presets.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dice {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

}  // namespace

std::string Preset::formula() const {
    Pool p;
    p.counts = counts;
    return p.formula();
}

std::string PresetStore::default_path() {
    namespace fs = std::filesystem;
    fs::path base;
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && x[0] == '/') {
        base = x;
    } else if (const char* h = std::getenv("HOME"); h && h[0] == '/') {
        base = fs::path(h) / ".config";
    } else if (const passwd* pw = getpwuid(getuid()); pw && pw->pw_dir && pw->pw_dir[0] == '/') {
        base = fs::path(pw->pw_dir) / ".config";
    } else {
        return {};  // no private home: keep presets in memory only (never fall back to shared /tmp)
    }
    return (base / "cardputer-dice" / "presets.txt").string();
}

PresetStore::PresetStore(std::string path) : path_(std::move(path)) {}

void PresetStore::load() {
    items_.clear();
    if (path_.empty()) return;
    std::ifstream f(path_);
    std::string line;
    while (std::getline(f, line) && items_.size() < kMaxPresets) {
        const auto tab = line.find('\t');
        if (tab == std::string::npos || tab == 0) continue;
        Preset p;
        p.name = line.substr(0, std::min(tab, kMaxNameLength));
        std::istringstream ss(line.substr(tab + 1));
        std::string n;
        bool any = false;
        for (int i = 0; i < kDieKinds && std::getline(ss, n, ','); ++i) {
            p.counts[i] = std::clamp(std::atoi(n.c_str()), 0, kMaxPerKind);
            any = any || p.counts[i] > 0;
        }
        if (any) items_.push_back(p);
    }
}

bool PresetStore::save() const {
    namespace fs = std::filesystem;
    if (path_.empty()) return false;
    const fs::path dir = fs::path(path_).parent_path();
    std::error_code ec;
    fs::create_directories(dir, ec);
    chmod(dir.c_str(), 0700);  // presets are private to this user

    std::string data;
    for (const auto& p : items_) {
        data += p.name + '\t';
        for (int i = 0; i < kDieKinds; ++i) data += (i ? "," : "") + std::to_string(p.counts[i]);
        data += '\n';
    }

    // mkstemp creates a fresh, unpredictable file with O_EXCL and mode 0600, so a pre-planted
    // symlink can't redirect the write. Then rename() atomically replaces the old file.
    std::string tmp = path_ + ".XXXXXX";
    const int fd = mkstemp(tmp.data());
    if (fd < 0) return false;
    size_t off = 0;
    bool ok = true;
    while (off < data.size()) {
        const ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n <= 0) { ok = false; break; }
        off += static_cast<size_t>(n);
    }
    ok = (fsync(fd) == 0) && ok;
    ok = (close(fd) == 0) && ok;
    if (!ok || std::rename(tmp.c_str(), path_.c_str()) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

int PresetStore::upsert(const Preset& p) {
    const std::string key = lower(p.name);
    for (size_t i = 0; i < items_.size(); ++i) {
        if (lower(items_[i].name) == key) {
            items_[i] = p;
            return static_cast<int>(i);
        }
    }
    if (items_.size() >= kMaxPresets) return -1;
    items_.push_back(p);
    return static_cast<int>(items_.size() - 1);
}

void PresetStore::remove(size_t index) {
    if (index < items_.size()) items_.erase(items_.begin() + static_cast<long>(index));
}

}  // namespace dice
