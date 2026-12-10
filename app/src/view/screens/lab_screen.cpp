#include "lab_screen.h"

#include "crypto.hpp"
#include "raw_keys.h"

#include <algorithm>
#include <vector>
#include <cmath>
#include <cstdio>
#include <string>

namespace view {
namespace {
namespace k = platform::keys;

constexpr int kW = 320, kCanvasH = 146;
constexpr float kDeg = float(M_PI) / 180.f;

struct Palette {
    const char* name;
    uint32_t dark, light, ink;
};
constexpr Palette kPalettes[] = {
    {"teal", 0x063a30, 0x7fd8b8, 0xf4f1e6},
    {"bone", 0x3a3833, 0xefe9da, 0x23211d},
    {"red", 0x3d0c0c, 0xe8605c, 0xfff6ea},
    {"violet", 0x1d1848, 0x8f86e6, 0xfad79a},
    {"ink", 0x0c0d10, 0x4a5060, 0xe8e6df},
};

}  // namespace

LabScreen::LabScreen(platform::Entropy& entropy) : entropy_(entropy) {
    const d3::Kind kinds[7] = {d3::Kind::D4, d3::Kind::D6, d3::Kind::D8, d3::Kind::D10,
                               d3::Kind::D12, d3::Kind::D20, d3::Kind::D100};
    std::vector<std::string> labels;
    for (int i = 0; i < 7; ++i) {
        dice_[size_t(i)] = d3::make_die(kinds[i]);
        for (const auto& f : dice_[size_t(i)].faces) labels.push_back(f.label);
        for (const auto& l : dice_[size_t(i)].vertex_label) labels.push_back(l);
    }
    atlas_.build(&lv_font_montserrat_28, labels);

    lv_obj_t* root = lv_screen_active();
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root, lv_color_hex(0x14161a), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

    buf_ = lv_draw_buf_create(kW, kCanvasH, LV_COLOR_FORMAT_ARGB8888, 0);
    canvas_ = lv_canvas_create(root);
    lv_canvas_set_draw_buf(canvas_, buf_);
    lv_obj_set_pos(canvas_, 0, 0);

    hud_ = lv_label_create(root);
    lv_obj_set_style_text_font(hud_, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(hud_, lv_color_hex(0x9a9890), 0);
    lv_obj_set_pos(hud_, 4, kCanvasH + 1);
    lv_obj_set_width(hud_, kW - 8);

    timer_ = lv_timer_create(tick_cb, 16, this);
    select(current_);
}

LabScreen::~LabScreen() {
    if (timer_) lv_timer_delete(timer_);
    if (canvas_) lv_obj_delete(canvas_);
    if (buf_) lv_draw_buf_destroy(buf_);
}

void LabScreen::tick_cb(lv_timer_t* t) { static_cast<LabScreen*>(lv_timer_get_user_data(t))->tick(); }

void LabScreen::select(int index) {
    current_ = index;
    tilt_deg_ = die().rest_tilt_deg;
    target_ = die().max_value;
    rolling_ = false;
    q_ = resting_pose(target_);
    render();
    update_hud();
}

// Face dice: result face toward the viewer, its number upright, then tipped back by the tilt and
// turned a little so neighbouring faces show and it reads as a solid.
// d4: the result corner points straight up with one face square to the viewer, seen from above.
d3::Quat LabScreen::resting_pose(int value) const {
    const auto& d = die();
    const d3::V3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
    if (d.corner_numbers) {
        const int vi = std::max(0, d.vertex_with(value));
        const d3::Quat qa = d3::Quat::from_to(d3::normalize(d.verts[size_t(vi)]), Y);
        float best_z = -2;
        d3::V3 front{0, 0, 1};
        for (const auto& f : d.faces)
            if (std::find(f.verts.begin(), f.verts.end(), vi) != f.verts.end()) {
                const d3::V3 n = qa.rotate(f.normal);
                if (n.z > best_z) {
                    best_z = n.z;
                    front = n;
                }
            }
        const d3::Quat qb = d3::Quat::axis_angle(Y, -std::atan2(front.x, front.z));
        const d3::Quat qt = d3::Quat::axis_angle(X, tilt_deg_ * kDeg);
        // Turn 30 deg off the front face so two faces show (straight-on, a d4 looks flat).
        const d3::Quat qy = d3::Quat::axis_angle(Y, (30 + yaw_deg_) * kDeg);
        return qy * qt * qb * qa;
    }
    const int face = std::max(0, d.face_with(value));
    const auto& f = d.faces[size_t(face)];
    const d3::Quat qa = d3::Quat::from_to(f.normal, Z);
    const d3::V3 up = qa.rotate(f.up);
    const d3::Quat qb = d3::Quat::axis_angle(Z, std::atan2(up.x, up.y));
    const d3::Quat qt = d3::Quat::axis_angle(X, -tilt_deg_ * kDeg);
    const d3::Quat qy = d3::Quat::axis_angle(Y, yaw_deg_ * kDeg);
    return qy * qt * qb * qa;
}

void LabScreen::roll_to(int value) {
    std::string sources;
    dice::ChaChaRng rng(entropy_.draw(sources));  // visual spin randomness, no libc rand()
    spin_axis_ = d3::normalize({float(int(rng.roll(201)) - 101), float(int(rng.roll(201)) - 101),
                                float(int(rng.roll(201)) - 101)});
    spin_speed_ = 11.f + float(rng.roll(800)) / 100.f;
    roll_from_ = q_;
    roll_to_ = resting_pose(value);
    roll_start_ = lv_tick_get();
    landing_ = value;
    rolling_ = true;
}

void LabScreen::key(uint16_t code) {
    const float step = 9 * kDeg;
    auto spin = [&](d3::V3 axis, float a) { q_ = (d3::Quat::axis_angle(axis, a) * q_).normalized(); };
    switch (code) {
        case k::kW: spin({1, 0, 0}, -step); break;
        case k::kS: spin({1, 0, 0}, step); break;
        case k::kA: spin({0, 1, 0}, -step); break;
        case k::kD: spin({0, 1, 0}, step); break;
        case k::kQ: spin({0, 0, 1}, step); break;
        case k::kE: spin({0, 0, 1}, -step); break;
        case k::kSpace:
        case k::kEnter: {
            std::string sources;
            dice::ChaChaRng rng(entropy_.draw(sources));
            const auto& d = die();
            const int n = (d.max_value - d.min_value) / d.value_step + 1;
            roll_to(d.min_value + (int(rng.roll(uint32_t(n))) - 1) * d.value_step);
            break;
        }
        case k::kJ:
            target_ = target_ > die().min_value ? target_ - die().value_step : die().max_value;
            break;
        case k::kK:
            target_ = target_ < die().max_value ? target_ + die().value_step : die().min_value;
            break;
        case k::kT: roll_to(target_); break;
        case k::kF1: roll_to(die().min_value); break;
        case k::kF2: roll_to(die().max_value); break;
        case k::k3: case k::k4: case k::k5: case k::k6: case k::k7: case k::k8: case k::k9:
            select(code - k::k3);
            return;
        case k::kZ: light_az_ -= 10; break;
        case k::kC: light_az_ += 10; break;
        case k::kR: light_el_ = std::min(85.f, light_el_ + 5); break;
        case k::kF: light_el_ = std::max(-20.f, light_el_ - 5); break;
        case k::kV: tilt_deg_ = std::max(0.f, tilt_deg_ - 3); break;
        case k::kB: tilt_deg_ = std::min(45.f, tilt_deg_ + 3); break;
        case k::kN: look_.number_size = std::max(0.3f, look_.number_size - 0.04f); break;
        case k::kM: look_.number_size = std::min(1.0f, look_.number_size + 0.04f); break;
        case k::kG: palette_ = (palette_ + 1) % int(sizeof kPalettes / sizeof kPalettes[0]); break;
        default: return;
    }
    const float az = light_az_ * kDeg, el = light_el_ * kDeg;
    look_.light = d3::normalize({std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az)});
    const auto& p = kPalettes[palette_];
    look_.body_dark = lv_color_hex(p.dark);
    look_.body_light = lv_color_hex(p.light);
    look_.ink = lv_color_hex(p.ink);
    render();
    update_hud();
}

void LabScreen::tick() {
    k::Event ev;
    while (k::poll(ev)) {
        entropy_.add_key(ev.code, ev.pressed, ev.time_us);
        if (ev.code == k::kEsc) {
            esc_down_us_ = ev.pressed ? k::now_us() : 0;
            continue;
        }
        if (ev.pressed) key(ev.code);
    }
    if (esc_down_us_ && k::now_us() - esc_down_us_ > 700000) quit_ = true;

    if (rolling_) {
        // Free tumble that slows down (angle = w*tau*(1 - e^-t/tau)), blended into the resting
        // pose of the result face over the second part of the roll.
        const float t = float(lv_tick_get() - roll_start_) / 1000.f;
        const float p = std::min(1.f, t * 1000.f / float(roll_ms_));
        const float tau = 0.45f;
        const d3::Quat free =
            d3::Quat::axis_angle(spin_axis_, spin_speed_ * tau * (1 - std::exp(-t / tau))) * roll_from_;
        const float b = std::clamp((p - 0.35f) / 0.65f, 0.f, 1.f);
        q_ = d3::slerp(free, roll_to_, b * b * (3 - 2 * b));
        if (p >= 1.f) {
            q_ = roll_to_;
            rolling_ = false;
        }
        render();
        update_hud();
    }
}

void LabScreen::render() {
    lv_canvas_fill_bg(canvas_, lv_color_hex(0x14161a), LV_OPA_COVER);
    d3::draw_die(canvas_, die(), q_, kW / 2.f, kCanvasH / 2.f, 66.f, look_, atlas_);
    lv_obj_invalidate(canvas_);
}

void LabScreen::update_hud() {
    char buf[200];
    static const char* names[7] = {"d4", "d6", "d8", "d10", "d12", "d20", "d%"};
    const int showing = d3::showing_value(die(), q_);
    std::snprintf(buf, sizeof buf,
                  "%s  showing %d%s   target %d   tilt %.0f   size %.2f   light %.0f/%.0f   %s\n"
                  "3-9 die  WASD QE spin  Space roll  JK target  T go  F1/F2 min/max  ZC RF light  VB tilt  NM size  G",
                  names[current_], showing, rolling_ ? " (rolling)" : "", target_, tilt_deg_, look_.number_size, light_az_, light_el_,
                  kPalettes[palette_].name);
    lv_label_set_text(hud_, buf);
}

}  // namespace view
