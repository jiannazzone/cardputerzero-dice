// Key geometry matches the simulator shell images (cp0-*.png) from M5Stack's Template (MIT).
#include "desktop_virtual_keypad.h"

#if USE_DESKTOP

#include "raw_keys.h"

#include <SDL_render.h>

#include <array>
#include <cstddef>

namespace app {
namespace {
namespace k = platform::keys;

constexpr int32_t kColumns = 11, kRows = 4;
constexpr int32_t kKeyX = 8, kKeyY = 195, kKeyW = 50, kKeyH = 47, kStepX = 57, kStepY = 49;
constexpr size_t kMatrix = kColumns * kRows;
constexpr size_t kEscIndex = kMatrix, kTabIndex = kMatrix + 1;

// evdev code for each drawn key, row by row, then Esc and Tab above the keyboard.
constexpr std::array<uint16_t, kMatrix + 2> kCodes = {{
    k::k1, k::k2, k::k3, k::k4, k::k5, k::k6, k::k7, k::k8, k::k9, k::k0, k::kBackspace,
    k::kSym, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,               // q w e r t y u i o p
    k::kLeftShift, 30, 31, 32, 33, 34, 35, 36, 37, 38, k::kEnter,  // a s d f g h j k l
    k::kFn, 29, 56, 44, 45, 46, 47, 48, 49, 50, k::kSpace,         // ctrl alt z x c v b n m
    k::kEsc, k::kTab,
}};

// What the device's keyboard driver does with Fn + key (only the combos this app uses).
uint16_t fn_layer(uint16_t code) {
    switch (code) {
        case k::k1: return k::kF1;
        case k::k2: return k::kF2;
        case k::kS: return k::kVolumeDown;
        case k::kD: return k::kVolumeUp;
        case k::kF: return k::kUp;
        case k::kX: return k::kDown;
        case k::kZ: return k::kLeft;
        case k::kC: return k::kRight;
        default: return code;
    }
}

SDL_Rect key_rect(size_t i) {
    if (i < kMatrix) {
        const auto row = int32_t(i) / kColumns, col = int32_t(i) % kColumns;
        return {kKeyX + col * kStepX, kKeyY + row * kStepY, kKeyW, kKeyH};
    }
    return i == kEscIndex ? SDL_Rect{8, 142, 67, 52} : SDL_Rect{575, 142, 48, 52};
}

int16_t key_at(int32_t x, int32_t y) {
    for (size_t i = 0; i < kCodes.size(); ++i) {
        const auto r = key_rect(i);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return int16_t(i);
    }
    return -1;
}

void fill(SDL_Renderer* r, size_t i, uint32_t rgb, uint8_t alpha) {
    SDL_SetRenderDrawColor(r, uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb), alpha);
    const auto rect = key_rect(i);
    SDL_RenderFillRect(r, &rect);
}

void send(uint16_t code, bool pressed) { k::push({code, pressed, k::now_us()}); }

}  // namespace

bool DesktopVirtualKeypad::handle_pointer(int32_t x, int32_t y, bool pressed) {
    if (pressed) {
        const int16_t hit = key_at(x, y);
        if (hit < 0) return false;
        const uint16_t code = kCodes[size_t(hit)];
        if (code == k::kLeftShift || code == k::kSym || code == k::kFn) {
            bool& latch = code == k::kLeftShift ? shift_ : code == k::kSym ? sym_ : fn_;
            latch = !latch;  // click again to cancel
            send(code, latch);
            return true;
        }
        pressed_key_ = hit;
        pressed_code_ = fn_ ? fn_layer(code) : code;
        send(pressed_code_, true);
        return true;
    }
    if (pressed_key_ < 0) return false;
    send(pressed_code_, false);
    pressed_key_ = -1;
    // One-shot modifiers end after the key, as on the device.
    if (shift_) send(k::kLeftShift, shift_ = false);
    if (sym_) send(k::kSym, sym_ = false);
    if (fn_) send(k::kFn, fn_ = false);
    return true;
}

void DesktopVirtualKeypad::render(SDL_Renderer* renderer) const {
    if (!renderer) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    if (shift_) fill(renderer, 22, 0xa000a0, 77);
    if (sym_) fill(renderer, 11, 0x3976a8, 77);
    if (fn_) fill(renderer, 33, 0xff6542, 77);
    if (pressed_key_ >= 0) fill(renderer, size_t(pressed_key_), 0xffffff, 51);
}

}  // namespace app

#endif
