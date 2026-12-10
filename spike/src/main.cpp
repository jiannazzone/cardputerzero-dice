// dicespike — headless hardware spike for a CardputerZero D&D dice roller.
//
//   dicespike info               model detection, sensors, input devices, battery, rtc
//   dicespike imubench [n]       how fast can we read the BMI270 over IIO sysfs?
//   dicespike shake [sec]        stream accel/gyro magnitude to tune shake detection
//   dicespike keys [sec]         log raw evdev key events with µs timestamps
//   dicespike dice               interactive roller driven by the device keyboard
//   dicespike selftest           crypto test vectors + fairness (chi-square)

#include "crypto.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <linux/input.h>
#include <mutex>
#include <optional>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/ioctl.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using dice::EntropyPool;

static std::atomic<bool> g_stop{false};
static void on_signal(int) { g_stop = true; }

// ============================================================== small helpers
static std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\0'))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && s[i] == ' ') ++i;
    return s.substr(i);
}

static std::optional<std::string> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    std::stringstream ss;
    ss << f.rdbuf();
    return trim(ss.str());
}

static std::string read_or(const fs::path& p, const std::string& dflt = "-") {
    auto v = read_file(p);
    return v ? *v : dflt;
}

static uint64_t now_ns(clockid_t clk = CLOCK_MONOTONIC_RAW) {
    timespec ts{};
    clock_gettime(clk, &ts);
    return uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec);
}

static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

// ============================================================== hardware discovery
struct Imu {
    fs::path dir;  // /sys/bus/iio/devices/iio:deviceN
    double accel_scale = 0, gyro_scale = 0;
    bool ok() const { return !dir.empty(); }
};

static fs::path find_iio_by_name(const std::string& needle) {
    std::error_code ec;
    for (auto& e : fs::directory_iterator("/sys/bus/iio/devices", ec)) {
        auto n = read_file(e.path() / "name");
        if (n && lower(*n).find(needle) != std::string::npos) return e.path();
    }
    return {};
}

static Imu find_imu() {
    Imu imu;
    imu.dir = find_iio_by_name("bmi270");
    if (imu.ok()) {
        imu.accel_scale = std::atof(read_or(imu.dir / "in_accel_scale", "0").c_str());
        imu.gyro_scale = std::atof(read_or(imu.dir / "in_anglvel_scale", "0").c_str());
    }
    return imu;
}

static fs::path find_battery() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator("/sys/class/power_supply", ec))
        if (read_or(e.path() / "type") == "Battery") return e.path();
    return {};
}

// Walk /proc/device-tree for nodes whose "compatible" contains `compat`; report status.
static void dt_find(const fs::path& dir, const std::string& compat, int depth,
                    std::vector<std::pair<std::string, std::string>>& out) {
    if (depth > 10) return;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (e.is_symlink(ec)) continue;
        if (e.is_directory(ec)) {
            dt_find(e.path(), compat, depth + 1, out);
        } else if (e.path().filename() == "compatible") {
            auto c = read_file(e.path());
            if (!c) continue;
            std::string flat = *c;
            std::replace(flat.begin(), flat.end(), '\0', ',');
            if (flat.find(compat) != std::string::npos) {
                std::string status = read_or(dir / "status", "(no status = okay)");
                out.push_back({dir.string(), status});
            }
        }
    }
}

struct KeyDev {
    int fd = -1;
    std::string path, name;
};

static std::string evdev_name(int fd) {
    char name[256] = {};
    ioctl(fd, EVIOCGNAME(sizeof name), name);
    return name;
}

static KeyDev open_keyboard() {
    std::vector<std::string> candidates = {"/dev/input/by-path/platform-3f804000.i2c-event"};
    std::error_code ec;
    std::vector<std::string> events;
    for (auto& e : fs::directory_iterator("/dev/input", ec)) {
        auto n = e.path().filename().string();
        if (n.rfind("event", 0) == 0) events.push_back(e.path().string());
    }
    std::sort(events.begin(), events.end());
    // Prefer anything that names itself like the TCA8418 keypad, then fall back to the by-path
    // node, then to the first device that reports KEY_A.
    for (auto& p : events) {
        int fd = open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        auto n = lower(evdev_name(fd));
        close(fd);
        if (n.find("tca8418") != std::string::npos || n.find("keypad") != std::string::npos ||
            n.find("m5stack") != std::string::npos)
            candidates.insert(candidates.begin(), p);
    }
    for (auto& p : events) candidates.push_back(p);

    for (auto& p : candidates) {
        int fd = open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long keybits[(KEY_MAX + 1) / (8 * sizeof(long)) + 1] = {};
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keybits), keybits);
        bool has_a = keybits[KEY_A / (8 * sizeof(long))] & (1ul << (KEY_A % (8 * sizeof(long))));
        if (has_a) return {fd, p, evdev_name(fd)};
        close(fd);
    }
    return {};
}

static const char* key_name(int code) {
    static const char* names[] = {
        "RESERVED", "ESC", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "MINUS", "EQUAL",
        "BACKSPACE", "TAB", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "LEFTBRACE",
        "RIGHTBRACE", "ENTER", "LEFTCTRL", "A", "S", "D", "F", "G", "H", "J", "K", "L",
        "SEMICOLON", "APOSTROPHE", "GRAVE", "LEFTSHIFT", "BACKSLASH", "Z", "X", "C", "V", "B", "N",
        "M", "COMMA", "DOT", "SLASH", "RIGHTSHIFT", "KPASTERISK", "LEFTALT", "SPACE", "CAPSLOCK",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "NUMLOCK", "SCROLLLOCK",
        "KP7", "KP8", "KP9", "KPMINUS", "KP4", "KP5", "KP6", "KPPLUS", "KP1", "KP2", "KP3", "KP0",
        "KPDOT", "84", "ZENKAKUHANKAKU", "102ND", "F11", "F12", "RO", "KATAKANA", "HIRAGANA",
        "HENKAN", "KATAKANAHIRAGANA", "MUHENKAN", "KPJPCOMMA", "KPENTER", "RIGHTCTRL", "KPSLASH",
        "SYSRQ", "RIGHTALT", "LINEFEED", "HOME", "UP", "PAGEUP", "LEFT", "RIGHT", "END", "DOWN",
        "PAGEDOWN", "INSERT", "DELETE", "MACRO", "MUTE", "VOLUMEDOWN", "VOLUMEUP", "POWER",
        "KPEQUAL", "KPPLUSMINUS", "PAUSE", "SCALE", "KPCOMMA", "HANGEUL", "HANJA", "YEN",
        "LEFTMETA", "RIGHTMETA", "COMPOSE"};
    if (code >= 0 && code < int(sizeof names / sizeof names[0])) return names[code];
    if (code == KEY_FN) return "FN";
    // tca8418_keypad_m5stack reuses these codes for its modifier keys (seen on device).
    if (code == 383) return "SYM(KEY_CD)";
    if (code == 389) return "FN(KEY_DVD)";
    static char buf[16];
    std::snprintf(buf, sizeof buf, "code%d", code);
    return buf;
}

// Persistent-fd sysfs reader: pread() at offset 0 re-triggers the driver read without reopening.
struct SysfsInt {
    int fd = -1;
    explicit SysfsInt(const fs::path& p) { fd = open(p.c_str(), O_RDONLY | O_CLOEXEC); }
    ~SysfsInt() { if (fd >= 0) close(fd); }
    SysfsInt(const SysfsInt&) = delete;
    SysfsInt& operator=(const SysfsInt&) = delete;
    bool read(long& v) const {
        char buf[32];
        ssize_t n = pread(fd, buf, sizeof buf - 1, 0);
        if (n <= 0) return false;
        buf[n] = 0;
        v = std::strtol(buf, nullptr, 10);
        return true;
    }
};

struct ImuReader {
    SysfsInt ax, ay, az, gx, gy, gz;
    explicit ImuReader(const Imu& i)
        : ax(i.dir / "in_accel_x_raw"), ay(i.dir / "in_accel_y_raw"), az(i.dir / "in_accel_z_raw"),
          gx(i.dir / "in_anglvel_x_raw"), gy(i.dir / "in_anglvel_y_raw"),
          gz(i.dir / "in_anglvel_z_raw") {}
    bool ok() const { return ax.fd >= 0 && ay.fd >= 0 && az.fd >= 0; }
    bool read_accel(long v[3]) const { return ax.read(v[0]) && ay.read(v[1]) && az.read(v[2]); }
    bool read_gyro(long v[3]) const {
        return gx.fd >= 0 && gx.read(v[0]) && gy.read(v[1]) && gz.read(v[2]);
    }
};

// Sample the slow-moving system sources (battery, rtc, thermal, clocks) into the pool.
static void sample_system(EntropyPool& pool, const fs::path& battery) {
    uint64_t t[2] = {now_ns(CLOCK_MONOTONIC_RAW), now_ns(CLOCK_REALTIME)};
    pool.add(EntropyPool::kClock, t, sizeof t);
    if (!battery.empty()) {
        for (const char* f : {"voltage_now", "current_now", "temp", "charge_now", "power_avg"}) {
            auto v = read_file(battery / f);
            if (v) pool.add(EntropyPool::kBattery, v->data(), v->size());
        }
    }
    auto rtc = read_file("/sys/class/rtc/rtc0/since_epoch");
    if (rtc) pool.add(EntropyPool::kRtc, rtc->data(), rtc->size());
    auto th = read_file("/sys/class/thermal/thermal_zone0/temp");
    if (th) pool.add(EntropyPool::kThermal, th->data(), th->size());
}

// ============================================================== info
static int cmd_info() {
    std::printf("== System\n");
    std::printf("  dt model     : %s\n", read_or("/proc/device-tree/model").c_str());
    std::printf("  kernel       : %s\n", read_or("/proc/sys/kernel/osrelease").c_str());
    auto osr = read_file("/etc/os-release");
    if (osr) {
        std::istringstream ss(*osr);
        std::string line;
        while (std::getline(ss, line))
            if (line.rfind("PRETTY_NAME=", 0) == 0) std::printf("  os           : %s\n", line.c_str() + 12);
    }
    std::printf("  uid/euid     : %d/%d\n", getuid(), geteuid());

    std::printf("\n== Device-tree compatible nodes (FactoryTest's model detection)\n");
    for (const char* c : {"bosch,bmi270", "bosch,bmm150", "sony,imx219", "ti,bq27220", "epson,rx8130"}) {
        std::vector<std::pair<std::string, std::string>> hits;
        dt_find("/proc/device-tree", c, 0, hits);
        if (hits.empty()) std::printf("  %-14s: not in device tree\n", c);
        for (auto& h : hits) std::printf("  %-14s: %s  [status=%s]\n", c, h.first.c_str(), h.second.c_str());
    }

    std::printf("\n== IIO devices\n");
    std::error_code ec;
    for (auto& e : fs::directory_iterator("/sys/bus/iio/devices", ec)) {
        std::printf("  %s  name=%s\n", e.path().filename().c_str(), read_or(e.path() / "name").c_str());
    }
    Imu imu = find_imu();
    fs::path mag = find_iio_by_name("bmm150");
    std::printf("  => BMI270 IMU : %s\n", imu.ok() ? imu.dir.c_str() : "ABSENT");
    std::printf("  => BMM150 mag : %s\n", mag.empty() ? "ABSENT" : mag.c_str());
    if (imu.ok()) {
        std::printf("  accel_scale=%g  gyro_scale=%g\n", imu.accel_scale, imu.gyro_scale);
        std::printf("  attributes:\n");
        std::vector<std::string> names;
        for (auto& e : fs::directory_iterator(imu.dir, ec)) names.push_back(e.path().filename().string());
        std::sort(names.begin(), names.end());
        for (auto& n : names) {
            auto p = imu.dir / n;
            if (fs::is_directory(p, ec)) {
                std::printf("    %s/\n", n.c_str());
            } else if (n.find("raw") != std::string::npos || n.find("scale") != std::string::npos ||
                       n.find("freq") != std::string::npos || n.find("available") != std::string::npos ||
                       n == "name") {
                std::printf("    %-40s %s\n", n.c_str(), read_or(p, "(unreadable)").c_str());
            } else {
                std::printf("    %s\n", n.c_str());
            }
        }
        ImuReader r(imu);
        long a[3];
        if (r.ok() && r.read_accel(a)) {
            double g = std::sqrt(double(a[0]) * a[0] + double(a[1]) * a[1] + double(a[2]) * a[2]) *
                       imu.accel_scale / 9.80665;
            std::printf("  accel raw = %ld %ld %ld  |a| = %.3f g\n", a[0], a[1], a[2], g);
        } else {
            std::printf("  accel read FAILED (errno=%d %s)\n", errno, std::strerror(errno));
        }
    }

    std::printf("\n== Battery\n");
    fs::path bat = find_battery();
    if (bat.empty()) {
        std::printf("  no power_supply of type Battery\n");
    } else {
        std::printf("  %s\n", bat.c_str());
        auto ue = read_file(bat / "uevent");
        if (ue) {
            std::istringstream ss(*ue);
            std::string line;
            while (std::getline(ss, line)) std::printf("    %s\n", line.c_str());
        }
    }
    for (auto& e : fs::directory_iterator("/sys/class/power_supply", ec))
        std::printf("  supply %-20s type=%s\n", e.path().filename().c_str(), read_or(e.path() / "type").c_str());

    std::printf("\n== RTC / clocks / thermal\n");
    std::printf("  rtc0 name    : %s\n", read_or("/sys/class/rtc/rtc0/name").c_str());
    std::printf("  rtc0 date    : %s %s\n", read_or("/sys/class/rtc/rtc0/date").c_str(),
                read_or("/sys/class/rtc/rtc0/time").c_str());
    std::printf("  since_epoch  : %s\n", read_or("/sys/class/rtc/rtc0/since_epoch").c_str());
    std::printf("  /dev/rtc0    : %s\n", access("/dev/rtc0", R_OK) == 0 ? "readable" : "not readable by this user");
    std::printf("  mono_raw ns  : %llu\n", (unsigned long long)now_ns());
    std::printf("  thermal0     : %s (m°C)\n", read_or("/sys/class/thermal/thermal_zone0/temp").c_str());

    std::printf("\n== Framebuffers (/proc/fb)\n%s\n", read_or("/proc/fb", "(none)").c_str());

    std::printf("\n== Input devices\n");
    std::vector<std::string> events;
    for (auto& e : fs::directory_iterator("/dev/input", ec))
        if (e.path().filename().string().rfind("event", 0) == 0) events.push_back(e.path().string());
    std::sort(events.begin(), events.end());
    for (auto& p : events) {
        int fd = open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            std::printf("  %s  (open failed: %s)\n", p.c_str(), std::strerror(errno));
            continue;
        }
        std::printf("  %s  \"%s\"\n", p.c_str(), evdev_name(fd).c_str());
        close(fd);
    }
    for (auto& e : fs::directory_iterator("/dev/input/by-path", ec))
        std::printf("  by-path: %s -> %s\n", e.path().filename().c_str(),
                    fs::read_symlink(e.path(), ec).c_str());
    KeyDev kb = open_keyboard();
    std::printf("  => keyboard  : %s \"%s\"\n", kb.fd >= 0 ? kb.path.c_str() : "NOT FOUND (permissions?)",
                kb.name.c_str());
    if (kb.fd >= 0) close(kb.fd);

    std::printf("\n== Keymap file\n");
    auto km = read_file("/usr/share/keymaps/tca8418_keypad_m5stack_keymap.map");
    std::printf("%s\n", km ? km->c_str() : "  (missing)");

    std::printf("\n== Verdict\n  model guess: %s\n",
                imu.ok() ? (mag.empty() ? "CardputerZero (IMU, no magnetometer -> retail v1.0?)"
                                        : "CardputerZero full (IMU + magnetometer)")
                         : "CardputerZero Lite (no IMU)");
    return 0;
}

// ============================================================== imubench
static int cmd_imubench(int n) {
    Imu imu = find_imu();
    if (!imu.ok()) {
        std::printf("No BMI270 found — this is a Lite (or the driver is not loaded).\n");
        return 1;
    }
    std::printf("BMI270 at %s, %d iterations each\n", imu.dir.c_str(), n);

    // A: open/read/close each time (what M5's Compass/FactoryTest do)
    auto t0 = now_ns();
    for (int i = 0; i < n; ++i)
        for (const char* f : {"in_accel_x_raw", "in_accel_y_raw", "in_accel_z_raw"}) read_file(imu.dir / f);
    double a_us = (now_ns() - t0) / 1e3 / n;

    // B: persistent fd + pread
    ImuReader r(imu);
    if (!r.ok()) {
        std::printf("open failed: %s\n", std::strerror(errno));
        return 1;
    }
    long v[3];
    t0 = now_ns();
    for (int i = 0; i < n; ++i) r.read_accel(v);
    double b_us = (now_ns() - t0) / 1e3 / n;

    // C: accel + gyro via pread
    long g[3];
    t0 = now_ns();
    for (int i = 0; i < n; ++i) { r.read_accel(v); r.read_gyro(g); }
    double c_us = (now_ns() - t0) / 1e3 / n;

    // How often does a raw value actually change between back-to-back reads? (sensor ODR)
    long prev = 0, changes = 0;
    t0 = now_ns();
    for (int i = 0; i < n; ++i) {
        long x = 0;
        r.ax.read(x);
        if (i && x != prev) ++changes;
        prev = x;
    }
    double secs = (now_ns() - t0) / 1e9;

    std::printf("  open/read/close  3-axis accel : %8.1f us/sample  -> %6.0f Hz\n", a_us, 1e6 / a_us);
    std::printf("  pread persistent 3-axis accel : %8.1f us/sample  -> %6.0f Hz\n", b_us, 1e6 / b_us);
    std::printf("  pread persistent accel+gyro   : %8.1f us/sample  -> %6.0f Hz\n", c_us, 1e6 / c_us);
    std::printf("  accel_x value changed %ld times in %.2fs -> effective ODR ~%.0f Hz\n", changes, secs,
                changes / secs);
    std::printf("  sampling_frequency attr       : %s\n", read_or(imu.dir / "in_accel_sampling_frequency",
                                                                   read_or(imu.dir / "sampling_frequency")).c_str());
    return 0;
}

// ============================================================== shake
static int cmd_shake(int seconds) {
    Imu imu = find_imu();
    if (!imu.ok()) {
        std::printf("No BMI270 found — this is a Lite.\n");
        return 1;
    }
    ImuReader r(imu);
    std::printf("Streaming %ds. Hold still, then shake. Columns: t(ms) |a|(g) dev(g) |gyro|(dps)\n", seconds);
    auto start = now_ns();
    double peak_dev = 0, peak_gyro = 0;
    long samples = 0;
    uint64_t last_print = 0;
    while (!g_stop && now_ns() - start < uint64_t(seconds) * 1000000000ull) {
        long a[3], g[3] = {0, 0, 0};
        if (!r.read_accel(a)) break;
        r.read_gyro(g);
        ++samples;
        double mag = std::sqrt(double(a[0]) * a[0] + double(a[1]) * a[1] + double(a[2]) * a[2]) *
                     imu.accel_scale / 9.80665;
        double dev = std::fabs(mag - 1.0);
        double gyro = std::sqrt(double(g[0]) * g[0] + double(g[1]) * g[1] + double(g[2]) * g[2]) *
                      imu.gyro_scale * 180.0 / M_PI;
        peak_dev = std::max(peak_dev, dev);
        peak_gyro = std::max(peak_gyro, gyro);
        auto t = now_ns();
        if (t - last_print > 50000000ull) {  // print at 20 Hz
            last_print = t;
            int bar = std::min(40, int(dev * 20));
            std::printf("%6llu  %5.2f  %5.2f  %7.1f  %s%s\n", (unsigned long long)((t - start) / 1000000), mag,
                        dev, gyro, std::string(bar, '#').c_str(), dev > 0.6 ? "  <SHAKE" : "");
            std::fflush(stdout);
        }
    }
    double secs = (now_ns() - start) / 1e9;
    std::printf("\n%ld samples in %.1fs (%.0f Hz). peak dev %.2f g, peak gyro %.0f dps\n", samples, secs,
                samples / secs, peak_dev, peak_gyro);
    return 0;
}

// ============================================================== keys
static int cmd_keys(int seconds, bool grab) {
    KeyDev kb = open_keyboard();
    if (kb.fd < 0) {
        std::printf("Keyboard not found or not readable. Try: sudo ./dicespike keys  (or add user to 'input')\n");
        return 1;
    }
    if (grab && ioctl(kb.fd, EVIOCGRAB, 1) != 0) std::printf("(EVIOCGRAB failed: %s)\n", std::strerror(errno));
    std::printf("Logging %s \"%s\" for %ds%s. Type on the device. Ctrl-C to stop.\n", kb.path.c_str(),
                kb.name.c_str(), seconds, grab ? " (grabbed)" : "");
    std::printf("%-14s %-10s %-4s %-6s %-16s %s\n", "evtime(us)", "delta(us)", "type", "code", "name", "value");
    auto start = now_ns();
    uint64_t prev_us = 0;
    while (!g_stop && now_ns() - start < uint64_t(seconds) * 1000000000ull) {
        pollfd p{kb.fd, POLLIN, 0};
        if (poll(&p, 1, 100) <= 0) continue;
        input_event ev;
        while (read(kb.fd, &ev, sizeof ev) == sizeof ev) {
            if (ev.type == EV_SYN) continue;
            uint64_t us = uint64_t(ev.input_event_sec) * 1000000ull + ev.input_event_usec;
            const char* type = ev.type == EV_KEY ? "KEY" : ev.type == EV_MSC ? "MSC" : "?";
            std::printf("%-14llu %-10llu %-4s %-6d %-16s %s\n", (unsigned long long)us,
                        (unsigned long long)(prev_us ? us - prev_us : 0), type, ev.code,
                        ev.type == EV_KEY ? key_name(ev.code) : "", ev.type == EV_KEY
                            ? (ev.value == 1 ? "down" : ev.value == 0 ? "up" : "repeat")
                            : std::to_string(ev.value).c_str());
            prev_us = us;
        }
        std::fflush(stdout);
    }
    if (grab) ioctl(kb.fd, EVIOCGRAB, 0);
    close(kb.fd);
    return 0;
}

// ============================================================== dice
struct DieType { int sides; int key; int shifted_code; };
// Keys 3..9 sit directly under the screen. shifted_code = keycode the M5 keymap assigns to the
// symbol on that key (# $ % ^ & * ( ), in case shift produces a different keycode.
static const DieType kDice[] = {{4, KEY_3, 39},  {6, KEY_4, 40},  {8, KEY_5, 41},   {10, KEY_6, 43},
                                {12, KEY_7, 51}, {20, KEY_8, 52}, {100, KEY_9, 53}};

struct Roller {
    int counts[7] = {};
    int modifier = 0;
    int adv = 0;  // +1 advantage, -1 disadvantage
    std::string describe() const {
        std::string s;
        for (int i = 0; i < 7; ++i)
            if (counts[i]) s += std::to_string(counts[i]) + "d" + std::to_string(kDice[i].sides) + " ";
        if (modifier) s += (modifier > 0 ? "+" : "") + std::to_string(modifier) + " ";
        if (adv) s += adv > 0 ? "ADV " : "DIS ";
        return s.empty() ? "(empty — press 3..9 to add dice)" : s;
    }
    bool empty() const {
        for (int c : counts) if (c) return false;
        return true;
    }
};

static void do_roll(Roller& r, EntropyPool& pool, std::mutex& mu, const fs::path& battery, const char* why) {
    if (r.empty()) {
        std::printf("  nothing to roll — add dice with 3..9\n");
        return;
    }
    dice::Blake2s::Digest seed;
    std::map<EntropyPool::Source, uint64_t> counts;
    {
        std::lock_guard<std::mutex> lk(mu);
        sample_system(pool, battery);
        counts = pool.take_counts();
        seed = pool.draw();
    }
    dice::ChaChaRng rng(seed);
    long total = r.modifier;
    std::string detail;
    for (int i = 0; i < 7; ++i) {
        if (!r.counts[i]) continue;
        int sides = kDice[i].sides;
        detail += "d" + std::to_string(sides) + ":";
        for (int k = 0; k < r.counts[i]; ++k) {
            uint32_t v = rng.roll(sides);
            if (sides == 20 && r.adv) {
                uint32_t v2 = rng.roll(sides);
                uint32_t keep = r.adv > 0 ? std::max(v, v2) : std::min(v, v2);
                detail += "[" + std::to_string(v) + "," + std::to_string(v2) + "]->" + std::to_string(keep);
                v = keep;
            } else {
                detail += std::to_string(v);
            }
            if (k + 1 < r.counts[i]) detail += ",";
            total += v;
        }
        detail += "  ";
    }
    if (r.modifier) detail += (r.modifier > 0 ? "+" : "") + std::to_string(r.modifier) + "  ";
    std::printf("\n  ROLL (%s)  %s\n  %s= %ld\n", why, r.describe().c_str(), detail.c_str(), total);
    std::string src;
    for (auto& kv : counts)
        if (kv.first != EntropyPool::kRatchet)
            src += std::string(EntropyPool::name(kv.first)) + "=" + std::to_string(kv.second) + " ";
    std::printf("  seed %s…  fed by: %s\n\n", dice::hex(seed.data(), 6).c_str(), src.c_str());
    std::fflush(stdout);
}

static int cmd_dice(bool grab) {
    KeyDev kb = open_keyboard();
    if (kb.fd < 0) {
        std::printf("Keyboard not found or not readable. Try: sudo ./dicespike dice\n");
        return 1;
    }
    if (grab && ioctl(kb.fd, EVIOCGRAB, 1) != 0) std::printf("(EVIOCGRAB failed: %s)\n", std::strerror(errno));

    Imu imu = find_imu();
    fs::path battery = find_battery();
    EntropyPool pool;
    std::mutex mu;
    sample_system(pool, battery);

    std::atomic<bool> shake_roll{false}, shaking{false};
    std::thread imu_thread;
    if (imu.ok()) {
        imu_thread = std::thread([&] {
            ImuReader r(imu);
            if (!r.ok()) return;
            uint64_t last_motion = 0;
            int hot = 0;
            while (!g_stop) {
                long a[3], g[3] = {0, 0, 0};
                if (!r.read_accel(a)) break;
                r.read_gyro(g);
                uint64_t t = now_ns();
                double mag = std::sqrt(double(a[0]) * a[0] + double(a[1]) * a[1] + double(a[2]) * a[2]) *
                             imu.accel_scale / 9.80665;
                double dev = std::fabs(mag - 1.0);
                if (shaking || dev > 0.3) {  // only spend hash time when something is happening
                    long buf[7] = {a[0], a[1], a[2], g[0], g[1], g[2], long(t)};
                    std::lock_guard<std::mutex> lk(mu);
                    pool.add(EntropyPool::kImu, buf, sizeof buf);
                }
                if (dev > 0.6) {
                    if (++hot >= 3 && !shaking) {  // 3 consecutive hot samples = deliberate shake
                        shaking = true;
                        std::printf("  ~ shaking ~\n");
                        std::fflush(stdout);
                    }
                    last_motion = t;
                } else {
                    hot = 0;
                }
                if (shaking && t - last_motion > 350000000ull) {  // settled for 350 ms
                    shaking = false;
                    shake_roll = true;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });
    }

    Roller r;
    std::printf("Dice spike on %s. IMU: %s\n", kb.path.c_str(), imu.ok() ? "yes (shake to roll)" : "no (Lite)");
    std::printf("  3..9 add d4 d6 d8 d10 d12 d20 d100 | shift+3..9 remove | BKSP clear\n");
    std::printf("  A adv  D dis | - / = (or -/+) modifier | ENTER or SPACE roll | ESC quit\n\n");
    std::printf("  pool: %s\n", r.describe().c_str());
    std::fflush(stdout);

    bool shift_held = false, shift_oneshot = false, other_since_shift = false;
    while (!g_stop) {
        if (shake_roll.exchange(false)) do_roll(r, pool, mu, battery, "shake");
        pollfd p{kb.fd, POLLIN, 0};
        if (poll(&p, 1, 30) <= 0) continue;
        input_event ev;
        while (read(kb.fd, &ev, sizeof ev) == sizeof ev) {
            if (ev.type != EV_KEY) continue;
            {
                // Every key edge (down, up, repeat) feeds its µs timestamp + our ns clock.
                uint64_t buf[3] = {uint64_t(ev.input_event_sec) * 1000000ull + ev.input_event_usec,
                                   now_ns(), uint64_t(ev.code) << 8 | uint64_t(ev.value)};
                std::lock_guard<std::mutex> lk(mu);
                pool.add(EntropyPool::kKey, buf, sizeof buf);
            }
            const int code = ev.code;
            if (code == 383 || code == 389) continue;  // Sym / Fn modifiers: the driver remaps for us
            if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT) {
                if (ev.value == 1) { shift_held = true; other_since_shift = false; }
                if (ev.value == 0) {
                    shift_held = false;
                    shift_oneshot = !other_since_shift;  // tapped alone => applies to next key
                }
                continue;
            }
            if (ev.value != 1) continue;  // act on key-down only
            other_since_shift = true;
            const bool shifted = shift_held || shift_oneshot;
            shift_oneshot = false;

            bool changed = true;
            bool handled = false;
            for (int i = 0; i < 7; ++i) {
                if (code == kDice[i].key || code == kDice[i].shifted_code) {
                    bool remove = shifted || code == kDice[i].shifted_code;
                    if (remove) r.counts[i] = std::max(0, r.counts[i] - 1);
                    else r.counts[i] = std::min(99, r.counts[i] + 1);
                    handled = true;
                }
            }
            if (!handled) {
                switch (code) {
                    case KEY_BACKSPACE: r = Roller{}; break;
                    case KEY_A: r.adv = r.adv == 1 ? 0 : 1; break;
                    case KEY_D: r.adv = r.adv == -1 ? 0 : -1; break;
                    case KEY_MINUS: case KEY_KPMINUS: case 71: r.modifier--; break;
                    case KEY_EQUAL: case KEY_KPPLUS: case 72: case 73: r.modifier++; break;
                    case KEY_ENTER: case KEY_SPACE: case KEY_KPENTER:
                        do_roll(r, pool, mu, battery, "key");
                        changed = false;
                        break;
                    case KEY_ESC: g_stop = true; changed = false; break;
                    default:
                        std::printf("  (unmapped key %d %s%s)\n", code, key_name(code), shifted ? " +shift" : "");
                        changed = false;
                }
            }
            if (changed) std::printf("  pool: %s\n", r.describe().c_str());
            std::fflush(stdout);
        }
    }
    g_stop = true;
    if (imu_thread.joinable()) imu_thread.join();
    if (grab) ioctl(kb.fd, EVIOCGRAB, 0);
    close(kb.fd);
    return 0;
}

// ============================================================== selftest
static bool expect_hex(const char* label, const std::string& got, const char* want) {
    bool ok = got == want;
    std::printf("  %-28s %s\n", label, ok ? "ok" : "FAIL");
    if (!ok) std::printf("    got  %s\n    want %s\n", got.c_str(), want);
    return ok;
}

static int cmd_selftest() {
    bool ok = true;
    std::printf("== Test vectors\n");
    auto e = dice::Blake2s::hash("", 0);
    ok &= expect_hex("BLAKE2s(\"\")", dice::hex(e.data(), 32),
                     "69217a3079908094e11121d042354a7c1f55b6482ca1a51e1b250dfd1ed0eef9");
    auto abc = dice::Blake2s::hash("abc", 3);
    ok &= expect_hex("BLAKE2s(\"abc\")", dice::hex(abc.data(), 32),
                     "508c5e8c327c14e2e1a72ba34eeb452f37458b209ed63a294d999b4c86675982");
    // Multi-block, split across update() calls: must equal one-shot hash.
    std::string big(1000, 'x');
    dice::Blake2s inc;
    inc.update(big.data(), 64);
    inc.update(big.data() + 64, 1);
    inc.update(big.data() + 65, 935);
    ok &= expect_hex("BLAKE2s incremental==oneshot", dice::hex(inc.finalize().data(), 32),
                     dice::hex(dice::Blake2s::hash(big.data(), big.size()).data(), 32).c_str());

    uint8_t key[32], nonce[12] = {0, 0, 0, 9, 0, 0, 0, 0x4a, 0, 0, 0, 0}, out[64];
    for (int i = 0; i < 32; ++i) key[i] = uint8_t(i);
    dice::chacha20_block(key, 1, nonce, out);
    ok &= expect_hex("ChaCha20 RFC8439 2.3.2", dice::hex(out, 32),
                     "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4e");

    std::printf("\n== Fairness (chi-square, 600k rolls per die, p=0.001 critical value)\n");
    struct { int sides; double crit; } cases[] = {{4, 16.27}, {6, 20.52}, {8, 24.32}, {10, 27.88},
                                                  {12, 31.26}, {20, 43.82}, {100, 148.23}};
    for (auto& c : cases) {
        dice::Blake2s::Digest seed = dice::Blake2s::hash(&c.sides, sizeof c.sides);
        dice::ChaChaRng rng(seed);
        const int n = 600000;
        std::vector<long> hist(c.sides + 1, 0);
        for (int i = 0; i < n; ++i) {
            uint32_t v = rng.roll(c.sides);
            if (v < 1 || v > uint32_t(c.sides)) { std::printf("  out of range!\n"); return 1; }
            hist[v]++;
        }
        double expect = double(n) / c.sides, chi = 0;
        for (int f = 1; f <= c.sides; ++f) chi += (hist[f] - expect) * (hist[f] - expect) / expect;
        bool pass = chi < c.crit;
        ok &= pass;
        std::printf("  d%-4d chi2=%7.2f  (crit %6.2f)  %s\n", c.sides, chi, c.crit, pass ? "ok" : "FAIL");
    }

    std::printf("\n== Pool: identical inputs give identical seeds; any change flips it\n");
    EntropyPool p1, p2, p3;
    uint64_t v = 42, w = 43;
    p1.add(EntropyPool::kKey, &v, sizeof v);
    p2.add(EntropyPool::kKey, &v, sizeof v);
    p3.add(EntropyPool::kKey, &w, sizeof w);
    auto s1 = p1.draw(), s2 = p2.draw(), s3 = p3.draw(), s1b = p1.draw();
    bool det = s1 == s2, diff = s1 != s3, ratchet = s1 != s1b;
    ok &= det && diff && ratchet;
    std::printf("  deterministic %s, sensitive %s, ratchets %s\n", det ? "ok" : "FAIL", diff ? "ok" : "FAIL",
                ratchet ? "ok" : "FAIL");

    std::printf("\n%s\n", ok ? "ALL PASS" : "FAILURES");
    return ok ? 0 : 1;
}

// ============================================================== main
int main(int argc, char** argv) {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string cmd = argc > 1 ? argv[1] : "info";
    bool grab = true;
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--no-grab") grab = false;
    auto arg_int = [&](int def) { return argc > 2 && std::isdigit((unsigned char)argv[2][0]) ? std::atoi(argv[2]) : def; };

    if (cmd == "info") return cmd_info();
    if (cmd == "imubench") return cmd_imubench(arg_int(500));
    if (cmd == "shake") return cmd_shake(arg_int(15));
    if (cmd == "keys") return cmd_keys(arg_int(60), grab);
    if (cmd == "dice") return cmd_dice(grab);
    if (cmd == "selftest") return cmd_selftest();
    std::printf("usage: %s [info|imubench [n]|shake [sec]|keys [sec] [--no-grab]|dice [--no-grab]|selftest]\n", argv[0]);
    return 2;
}
