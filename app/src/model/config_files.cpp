#include "config_files.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dice {

std::string config_dir() {
    namespace fs = std::filesystem;
    fs::path base;
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && x[0] == '/') {
        base = x;
    } else if (const char* h = std::getenv("HOME"); h && h[0] == '/') {
        base = fs::path(h) / ".config";
    } else if (const passwd* pw = getpwuid(getuid()); pw && pw->pw_dir && pw->pw_dir[0] == '/') {
        base = fs::path(pw->pw_dir) / ".config";
    } else {
        return {};
    }
    return (base / "cardputer-dice").string();
}

bool write_private_file(const std::string& path, const std::string& data) {
    namespace fs = std::filesystem;
    if (path.empty()) return false;
    const fs::path dir = fs::path(path).parent_path();
    std::error_code ec;
    fs::create_directories(dir, ec);
    chmod(dir.c_str(), 0700);

    std::string tmp = path + ".XXXXXX";
    const int fd = mkstemp(tmp.data());
    if (fd < 0) return false;
    size_t off = 0;
    bool ok = true;
    while (off < data.size()) {
        const ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n <= 0) {
            ok = false;
            break;
        }
        off += static_cast<size_t>(n);
    }
    ok = (fsync(fd) == 0) && ok;
    ok = (close(fd) == 0) && ok;
    if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

}  // namespace dice
