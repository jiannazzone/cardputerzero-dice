// The dice roller's single screen (320 x 170):
//   tray (dice, left)  | total panel (right, 64 px)
//   breakdown line     |
//   key legend: 3..9 -> d4 d6 d8 d10 d12 d20 d%
#pragma once

#include "dice_controller.h"
#include "die_renderer.h"
#include "lvgl.h"
#include "polyhedron.h"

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
        float rx = 0, ry = 0, ra = 0;  // drawn position/angle (flat look)
        std::string flicker;
        // 3D look: the value to rest on (-1 while unrolled), and the tumble state.
        int value3d = -1;
        d3::Quat q, q_from, q_rest;
        d3::V3 spin_axis{1, 0, 0};
        float spin_speed = 0;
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
    void start_tumble(uint32_t duration_ms, bool from_shake);
    void animate(uint32_t now_ms);
    void rattle(float gain);
    static float pitch_for(dice::Die d);
    void apply_colors();
    void draw_preview(lv_obj_t* canvas);
    static float shake_spin(float energy);
    static float shake_gain(float energy);
    void draw_tray(lv_layer_t* layer);
    bool use_3d() const { return c_.dice_3d(); }
    const d3::Polyhedron& solid_for(dice::Die d) const { return solids_[static_cast<size_t>(d)]; }
    void set_rest_poses();
    void render_3d();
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
    float tumble_gain_ = 0.9f;  // rattle level a landing starts from (a shake's, after one)
    uint32_t last_flicker_ms_ = 0;
    std::unique_ptr<dice::ChaChaRng> vrng_;
    uint32_t vrng_counter_ = 0;
    bool pending_flash_ = false;

    // 3D look
    std::array<d3::Polyhedron, dice::kDieKinds> solids_;  // indexed like dice::Die
    d3::GlyphAtlas atlas_;
    std::array<d3::Look, 6> looks3d_{};  // indexed like Look
    lv_obj_t* canvas_ = nullptr;
    lv_draw_buf_t* canvas_buf_ = nullptr;
    static constexpr int kPreviewSize = 84;   // Settings page colour preview
    lv_draw_buf_t* preview_buf_ = nullptr;
    int colors_ = -1;                         // applied kDiceColors index
    lv_color_t flat_color_{};                 // flat look: outline and number of rolled dice
    bool shown_3d_ = false;
    uint32_t last_frame_ms_ = 0;
};

}  // namespace view
