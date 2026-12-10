// The dice roller's single screen (320 x 170):
//   tray (dice, left)  | total panel (right, 64 px)
//   breakdown line     |
//   key legend: 3..9 -> d4 d6 d8 d10 d12 d20 d%
#pragma once

#include "dice_controller.h"
#include "lvgl.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace view {

class DiceScreen {
public:
    explicit DiceScreen(app::DiceController& controller);
    ~DiceScreen();
    DiceScreen(const DiceScreen&) = delete;
    DiceScreen& operator=(const DiceScreen&) = delete;

private:
    enum class Look : uint8_t { Pending, Normal, Kept, Dropped, Nat20, Nat1 };
    struct VDie {
        dice::Die shape;  // d% is drawn as two D10s
        std::string text;
        Look look;
        int sides_for_flicker;
        float x = 0, y = 0, r = 10;  // settled position in tray coordinates
        float rest_angle = 0;
        float rx = 0, ry = 0, ra = 0;  // drawn position/angle (3D will animate these)
        std::string flicker;
    };

    static void tick_cb(lv_timer_t* t);
    static void tray_draw_cb(lv_event_t* e);
    void tick();
    void rebuild();
    void build_vdice();
    void layout_vdice();
    void update_panel();
    void update_legend();
    void update_overlay();
    void start_tumble(uint32_t duration_ms, bool from_current);
    void animate(uint32_t now_ms);
    void rattle(float gain);
    static float pitch_for(dice::Die d);
    void draw_tray(lv_layer_t* layer);
    void flash(bool good);
    uint32_t vrand(uint32_t n);

    app::DiceController& c_;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* tray_ = nullptr;
    lv_obj_t* line_ = nullptr;
    lv_obj_t* formula_ = nullptr;
    lv_obj_t* total_ = nullptr;
    lv_obj_t* badge_ = nullptr;
    lv_obj_t* roll_hint_ = nullptr;
    std::array<lv_obj_t*, dice::kDieKinds> cells_{};
    std::array<lv_obj_t*, dice::kDieKinds> cell_names_{};
    std::array<lv_obj_t*, dice::kDieKinds> cell_keys_{};
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* flash_ = nullptr;
    lv_timer_t* timer_ = nullptr;

    std::vector<VDie> vdice_;
    uint32_t seen_version_ = 0;
    bool tumbling_ = false;
    uint32_t tumble_start_ms_ = 0;
    uint32_t tumble_ms_ = 0;
    bool perf_shown_ = false;
    bool was_shaking_ = false;
    uint32_t last_flicker_ms_ = 0;
    std::unique_ptr<dice::ChaChaRng> vrng_;
    uint32_t vrng_counter_ = 0;
    bool pending_flash_ = false;
};

}  // namespace view
