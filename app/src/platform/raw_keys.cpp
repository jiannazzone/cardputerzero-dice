#include "raw_keys.h"

#include <chrono>
#include <deque>

#if !USE_DESKTOP
#include <algorithm>
#include <cctype>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace platform::keys {
namespace {

std::deque<Event> queue;

#if !USE_DESKTOP
int keyboard_fd = -1;

std::string device_name(int fd) {
    char name[256] = {};
    ioctl(fd, EVIOCGNAME(sizeof name), name);
    std::string s = name;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

int open_keyboard() {
    // Known path on the CardputerZero image, then anything that names itself like the keypad.
    int fd = open("/dev/input/by-path/platform-3f804000.i2c-event", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) return fd;
    DIR* dir = opendir("/dev/input");
    if (!dir) return -1;
    while (auto* e = readdir(dir)) {
        if (std::strncmp(e->d_name, "event", 5) != 0) continue;
        std::string path = std::string("/dev/input/") + e->d_name;
        fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (device_name(fd).find("tca8418") != std::string::npos) {
            closedir(dir);
            return fd;
        }
        close(fd);
    }
    closedir(dir);
    return -1;
}
#endif

}  // namespace

uint64_t now_us() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

bool init() {
#if USE_DESKTOP
    return true;
#else
    keyboard_fd = open_keyboard();
    return keyboard_fd >= 0;
#endif
}

void push(const Event& event) { queue.push_back(event); }

bool poll(Event& out) {
#if !USE_DESKTOP
    if (keyboard_fd >= 0) {
        input_event ev;
        while (read(keyboard_fd, &ev, sizeof ev) == sizeof ev) {
            if (ev.type != EV_KEY || ev.value == 2) continue;  // no autorepeat on this keyboard anyway
            queue.push_back({ev.code, ev.value == 1,
                             uint64_t(ev.input_event_sec) * 1000000ull + uint64_t(ev.input_event_usec)});
        }
    }
#endif
    if (queue.empty()) return false;
    out = queue.front();
    queue.pop_front();
    return true;
}

}  // namespace platform::keys
