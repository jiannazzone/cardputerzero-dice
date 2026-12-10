// On-device entropy: key timing, battery gauge, RTC, thermal, clocks, and (when present) the
// BMI270 IMU. Everything is hashed into a BLAKE2s pool; each roll draws a 32-byte seed.
// No libc rand(), no /dev/urandom.
//
// The IMU, when found, is polled on a worker thread that also runs shake detection.
#pragma once

#include "crypto.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace platform {

class Entropy {
public:
    Entropy();
    ~Entropy();
    Entropy(const Entropy&) = delete;
    Entropy& operator=(const Entropy&) = delete;

    // Discover hardware and start the IMU thread if there is an IMU.
    void start();
    void stop();

    void add_key(uint16_t code, bool pressed, uint64_t time_us);
    // Sample the slow system sources, then draw a seed. `sources` summarises what fed it.
    dice::Blake2s::Digest draw(std::string& sources);

    bool has_imu() const { return has_imu_; }
    bool shaking() const { return shaking_.load(); }
    // 0..~3: smoothed deviation from 1 g, for animation intensity.
    float shake_energy() const { return energy_.load(); }
    // True once each time a shake settles (the moment to roll).
    bool take_shake_roll() { return shake_roll_.exchange(false); }

    // Desktop simulator: hold a key to pretend to shake.
    void set_simulated_shake(bool on);
    // Call regularly from the UI loop (drives the simulated shake's settle timer).
    void tick();

private:
    void imu_loop();
    void sample_system_locked();

    std::mutex mu_;
    dice::EntropyPool pool_;
    std::string battery_dir_;
    std::string imu_dir_;
    double accel_scale_ = 0;
    bool has_imu_ = false;
    std::thread imu_thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> shaking_{false};
    std::atomic<bool> shake_roll_{false};
    std::atomic<float> energy_{0.f};
    bool sim_held_ = false;
    uint64_t sim_release_us_ = 0;
};

}  // namespace platform
