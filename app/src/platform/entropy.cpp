#include "entropy.h"

#include "raw_keys.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <time.h>

#if !USE_DESKTOP
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace platform {
namespace {

std::string read_text(const fs::path& p) {
    std::ifstream f(p);
    if (!f) return {};
    std::stringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

uint64_t clock_ns(clockid_t clk) {
    timespec ts{};
    clock_gettime(clk, &ts);
    return uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec);
}

std::string find_iio(const std::string& needle) {
    std::error_code ec;
    for (auto& e : fs::directory_iterator("/sys/bus/iio/devices", ec)) {
        std::string n = read_text(e.path() / "name");
        std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return std::tolower(c); });
        if (n.find(needle) != std::string::npos) return e.path().string();
    }
    return {};
}

std::string find_battery() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator("/sys/class/power_supply", ec))
        if (read_text(e.path() / "type") == "Battery") return e.path().string();
    return {};
}

}  // namespace

Entropy::Entropy() = default;
Entropy::~Entropy() { stop(); }

void Entropy::start() {
    battery_dir_ = find_battery();
#if !USE_DESKTOP
    imu_dir_ = find_iio("bmi270");
    if (!imu_dir_.empty()) {
        accel_scale_ = std::atof(read_text(fs::path(imu_dir_) / "in_accel_scale").c_str());
        has_imu_ = accel_scale_ > 0;
    }
#endif
    {
        std::lock_guard<std::mutex> lk(mu_);
        sample_system_locked();
    }
    if (has_imu_) {
        running_ = true;
        imu_thread_ = std::thread([this] { imu_loop(); });
    }
}

void Entropy::stop() {
    running_ = false;
    if (imu_thread_.joinable()) imu_thread_.join();
}

void Entropy::add_key(uint16_t code, bool pressed, uint64_t time_us) {
    // Key-down timestamps carry the unpredictable bits; key-ups are quantised to ~23 ms by the
    // driver on device, but hashing them in costs nothing.
    uint64_t buf[3] = {time_us, clock_ns(CLOCK_MONOTONIC), uint64_t(code) << 1 | uint64_t(pressed)};
    std::lock_guard<std::mutex> lk(mu_);
    pool_.add(dice::EntropyPool::kKey, buf, sizeof buf);
}

void Entropy::sample_system_locked() {
    uint64_t t[2] = {clock_ns(CLOCK_MONOTONIC), clock_ns(CLOCK_REALTIME)};
    pool_.add(dice::EntropyPool::kClock, t, sizeof t);
    if (!battery_dir_.empty()) {
        for (const char* f : {"voltage_now", "current_now", "temp", "charge_now", "power_avg"}) {
            const std::string v = read_text(fs::path(battery_dir_) / f);
            if (!v.empty()) pool_.add(dice::EntropyPool::kBattery, v.data(), v.size());
        }
    }
    const std::string rtc = read_text("/sys/class/rtc/rtc0/since_epoch");
    if (!rtc.empty()) pool_.add(dice::EntropyPool::kRtc, rtc.data(), rtc.size());
    const std::string th = read_text("/sys/class/thermal/thermal_zone0/temp");
    if (!th.empty()) pool_.add(dice::EntropyPool::kThermal, th.data(), th.size());
}

dice::Blake2s::Digest Entropy::draw(std::string& sources) {
    std::lock_guard<std::mutex> lk(mu_);
    sample_system_locked();
    auto counts = pool_.take_counts();
    sources.clear();
    for (auto& kv : counts) {
        if (kv.first == dice::EntropyPool::kRatchet) continue;
        if (!sources.empty()) sources += ", ";
        sources += std::string(dice::EntropyPool::name(kv.first)) + " " + std::to_string(kv.second);
    }
    return pool_.draw();
}

void Entropy::set_simulated_shake(bool on) {
    if (on) {
        sim_held_ = true;
        shaking_ = true;
        energy_ = 1.2f;
    } else if (sim_held_) {
        sim_held_ = false;
        sim_release_us_ = keys::now_us();
    }
}

void Entropy::tick() {
    if (!has_imu_ && sim_release_us_ && keys::now_us() - sim_release_us_ > 150000) {
        sim_release_us_ = 0;
        shaking_ = false;
        energy_ = 0.f;
        shake_roll_ = true;
    }
}

void Entropy::imu_loop() {
#if !USE_DESKTOP
    // Persistent fds + pread: ~0.5 ms per axis read on device (see spike/FINDINGS.md).
    const fs::path dir(imu_dir_);
    int fds[6];
    const char* files[6] = {"in_accel_x_raw", "in_accel_y_raw", "in_accel_z_raw",
                            "in_anglvel_x_raw", "in_anglvel_y_raw", "in_anglvel_z_raw"};
    for (int i = 0; i < 6; ++i) fds[i] = open((dir / files[i]).c_str(), O_RDONLY | O_CLOEXEC);
    auto read_axis = [&](int i, long& v) {
        char buf[32];
        if (fds[i] < 0) return false;
        ssize_t n = pread(fds[i], buf, sizeof buf - 1, 0);
        if (n <= 0) return false;
        buf[n] = 0;
        v = std::strtol(buf, nullptr, 10);
        return true;
    };

    // Shake detector on |a| deviation from 1 g (tilting barely moves |a|). Two moving averages:
    //   slow (tau ~140 ms) starts a shake above 0.35 g, so a single bump doesn't;
    //   fast (tau ~30 ms) ends it: 150 ms below 0.15 g and the roll fires, so the dice land
    //   right after the hand stops rather than ~0.6 s later.
    // After a roll, a new shake can start only once the slow average has come back down (or
    // 400 ms have passed), so its tail can't immediately start (and roll) a second one, yet
    // shaking on after a roll that fired early starts a fresh shake rather than being ignored.
    float ema = 0.f, fast = 0.f;
    bool armed = true;
    uint64_t calm_since = 0, rolled_at = 0;
    while (running_) {
        long a[3], g[3] = {0, 0, 0};
        if (!read_axis(0, a[0]) || !read_axis(1, a[1]) || !read_axis(2, a[2])) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }
        const bool moving = shaking_ || ema > 0.05f;
        if (moving) {  // gyro only when something is happening: halves the I2C traffic at rest
            read_axis(3, g[0]);
            read_axis(4, g[1]);
            read_axis(5, g[2]);
        }
        const uint64_t now = keys::now_us();
        const double mag = std::sqrt(double(a[0]) * a[0] + double(a[1]) * a[1] + double(a[2]) * a[2]) *
                           accel_scale_ / 9.80665;
        const float dev = static_cast<float>(std::fabs(mag - 1.0));
        ema += 0.08f * (dev - ema);
        fast += 0.3f * (dev - fast);
        energy_ = ema;
        if (moving) {
            long buf[7] = {a[0], a[1], a[2], g[0], g[1], g[2], long(now)};
            std::lock_guard<std::mutex> lk(mu_);
            pool_.add(dice::EntropyPool::kImu, buf, sizeof buf);
        }
        if (!armed && (ema < 0.15f || now - rolled_at > 400000)) armed = true;
        if (!shaking_) {
            if (armed && ema > 0.35f) {
                shaking_ = true;
                calm_since = 0;
            }
        } else if (fast < 0.15f) {
            if (!calm_since) calm_since = now;
            if (now - calm_since > 150000) {
                shaking_ = false;
                armed = false;
                rolled_at = now;
                shake_roll_ = true;
            }
        } else {
            calm_since = 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    for (int fd : fds)
        if (fd >= 0) close(fd);
#endif
}

}  // namespace platform
