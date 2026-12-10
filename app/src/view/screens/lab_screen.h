// "3D lab": a hidden test screen with one large 3D die, for developing the 3D dice look.
// Start the simulator with DICE_LAB=1. Keys:
//   3-9           pick d4 d6 d8 d10 d12 d20 d%  (as in the roller)
//   W/S A/D Q/E   spin (pitch / yaw / roll)      Space, Enter  roll to a random face
//   J/K           target -/+                     T             roll to the target
//   F1 / F2       roll to lowest / highest       Z/C  R/F      light azimuth / elevation
//   V/B           resting tilt -/+               N/M           number size -/+
//   G             next colour                    Esc (hold)    quit
#pragma once

#include "die_renderer.h"
#include "entropy.h"
#include "lvgl.h"
#include "polyhedron.h"

#include <array>
#include <cstdint>
#include <memory>

namespace view {

class LabScreen {
public:
    explicit LabScreen(platform::Entropy& entropy);
    ~LabScreen();
    bool quit_requested() const { return quit_; }

private:
    static void tick_cb(lv_timer_t* t);
    void tick();
    void key(uint16_t code);
    void roll_to(int value);
    void select(int index);
    d3::Quat resting_pose(int value) const;
    const d3::Polyhedron& die() const { return dice_[size_t(current_)]; }
    void render();
    void update_hud();

    platform::Entropy& entropy_;
    std::array<d3::Polyhedron, 7> dice_;
    int current_ = 5;  // d20
    d3::GlyphAtlas atlas_;
    d3::Look look_;
    lv_obj_t* canvas_ = nullptr;
    lv_draw_buf_t* buf_ = nullptr;
    lv_obj_t* hud_ = nullptr;
    lv_timer_t* timer_ = nullptr;

    d3::Quat q_;
    int target_ = 20;
    // Resting tilt starts at the die's own default (a d20's neighbours are only 41.8 deg away, so
    // it must stay small there or a neighbour faces the viewer more than the result).
    float tilt_deg_ = 12, yaw_deg_ = 8;
    float light_az_ = -34, light_el_ = 37;
    int palette_ = 0;

    bool rolling_ = false;
    uint32_t roll_start_ = 0, roll_ms_ = 1200;
    d3::Quat roll_from_, roll_to_;
    d3::V3 spin_axis_{1, 0, 0};
    float spin_speed_ = 14;
    int landing_ = 0;

    uint64_t esc_down_us_ = 0;
    bool quit_ = false;
};

}  // namespace view
