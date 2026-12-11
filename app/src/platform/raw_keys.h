// Raw key events with press AND release for every key, so the app can do chords
// (hold a die key + F/X) and timed long presses. LVGL's keypad indev only tracks one key.
//
// Codes are Linux evdev codes (linux/input-event-codes.h), as reported by the CardputerZero's
// tca8418 keyboard driver. The desktop simulator maps SDL keys onto the same codes.
#pragma once

#include <cstdint>

namespace platform::keys {

// Subset of linux/input-event-codes.h (that header is not available on macOS).
enum Code : uint16_t {
    kEsc = 1,
    k1 = 2, k2 = 3, k3 = 4, k4 = 5, k5 = 6, k6 = 7, k7 = 8, k8 = 9, k9 = 10, k0 = 11,
    kBackspace = 14,
    kTab = 15,
    kQ = 16, kW = 17, kE = 18, kR = 19, kT = 20, kY = 21, kU = 22, kI = 23, kO = 24, kP = 25,
    kEnter = 28,
    kF1 = 59, kF2 = 60,  // Fn+1 / Fn+2: debug, force the next d20 to 1 / 20
    kA = 30, kS = 31, kD = 32, kF = 33, kG = 34, kH = 35, kJ = 36, kK = 37, kL = 38,
    kLeftShift = 42,
    kZ = 44, kX = 45, kC = 46, kV = 47, kB = 48, kN = 49, kM = 50,
    kRightShift = 54,
    kSpace = 57,
    kUp = 103, kLeft = 105, kRight = 106, kDown = 108,
    kVolumeDown = 114, kVolumeUp = 115,  // Fn+S / Fn+D (printed on the keys)
    // tca8418_keypad_m5stack reuses these for its Sym and Fn modifiers (measured on device).
    kSym = 383,
    kFn = 389,
    // Desktop simulator only: hold to simulate shaking the device.
    kSimShake = 0x2ff,
};

struct Event {
    uint16_t code;
    bool pressed;
    uint64_t time_us;  // driver timestamp on device, host clock on desktop
};

// Open the device keyboard (no-op on desktop). Returns false if no keyboard was found.
bool init();
// Desktop simulator: queue an event.
void push(const Event& event);
// Drain one queued/available event. Returns false when there are none.
bool poll(Event& out);
// Monotonic microseconds, same clock family as desktop push() timestamps.
uint64_t now_us();

}  // namespace platform::keys
