#include "presets.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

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
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && x[0] == '/') base = x;
    else if (const char* h = std::getenv("HOME"); h && h[0]) base = fs::path(h) / ".config";
    else base = "/tmp";
    return (base / "cardputer-dice" / "presets.txt").string();
}

PresetStore::PresetStore(std::string path) : path_(std::move(path)) {}

void PresetStore::load() {
    items_.clear();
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
    std::error_code ec;
    fs::create_directories(fs::path(path_).parent_path(), ec);
    const std::string tmp = path_ + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) return false;
        for (const auto& p : items_) {
            f << p.name << '\t';
            for (int i = 0; i < kDieKinds; ++i) f << (i ? "," : "") << p.counts[i];
            f << '\n';
        }
        if (!f) return false;
    }
    fs::rename(tmp, path_, ec);  // atomic replace, so a power cut can't leave half a file
    return !ec;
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
