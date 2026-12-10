// Desktop simulator only: the keyboard drawn on the device shell is clickable. Clicks become the
// same raw evdev key events the CardputerZero sends (see platform/raw_keys.h), so the app can't
// tell them apart. Shift/Sym/Fn latch until the next key, like the device's one-shot modifiers.
#pragma once

#if USE_DESKTOP

#include <cstdint>

struct SDL_Renderer;

namespace app {

class DesktopVirtualKeypad {
public:
    // x/y are in shell (window logical) coordinates. Returns true if a key was hit.
    bool handle_pointer(int32_t x, int32_t y, bool pressed);
    void render(SDL_Renderer* renderer) const;

private:
    int16_t pressed_key_ = -1;
    uint16_t pressed_code_ = 0;
    bool shift_ = false, sym_ = false, fn_ = false;
};

}  // namespace app

#endif
