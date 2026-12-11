#include "lab_screen.h"

#include "dice_colors.h"

#include "audio.h"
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
constexpr float kTableScale = 20.f;  // pixels per die radius on the physics table
const lv_color_t kBg = lv_color_hex(0x14161a);

float pitch_for(d3::Kind k) {  // bigger dice knock lower (as in the roller)
    switch (k) {
        case d3::Kind::D4: return 1.45f;
        case d3::Kind::D6: return 1.28f;
        case d3::Kind::D8: return 1.14f;
        case d3::Kind::D12: return 0.88f;
        case d3::Kind::D20: return 0.78f;
        default: return 1.f;
    }
}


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

    // The table fills the canvas: dice may reach the walls and stay in view.
    box_.half_w = (kW / 2.f - kTableScale) / kTableScale;
    box_.half_d = (kCanvasH / 2.f - kTableScale) / kTableScale;
    box_.ceiling = 4;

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

d3::Quat LabScreen::resting_pose(int value) const { return d3::rest_pose(die(), value, tilt_deg_, yaw_deg_); }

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
    if (code == k::kP) {
        physics_ = !physics_;
        playing_ = false;
        set_ = {current_};
        poses_ = {d3::Pose{{0, 0, 1}, q_}};
        thrown_values_.clear();
        render();
        update_hud();
        return;
    }
    if (physics_) {
        bool handled = true;
        switch (code) {
            case k::kSpace:
            case k::kEnter: throw_dice(Aim::Random); break;
            case k::kT: throw_dice(Aim::Target); break;
            case k::kF1: throw_dice(Aim::Min); break;
            case k::kF2: throw_dice(Aim::Max); break;
            case k::k3: case k::k4: case k::k5: case k::k6: case k::k7: case k::k8: case k::k9:
                if (set_.size() < 8 && !playing_) {
                    set_.push_back(code - k::k3);
                    // Lay the new set out at rest until it's thrown: rows of four, centred, 2.3 apart
                    // (more than two die radii, so they never touch).
                    poses_.clear();
                    thrown_values_.clear();
                    for (size_t i = 0; i < set_.size(); ++i) {
                        const size_t row = i / 4, in_row = std::min<size_t>(4, set_.size() - row * 4);
                        const float x = (float(i % 4) - float(in_row - 1) / 2.f) * 2.3f;
                        poses_.push_back({{x, -1.2f + 2.4f * float(row), 1.f}, q_});
                    }
                }
                break;
            case k::kBackspace:
                if (!playing_) {
                    set_.clear();
                    poses_.clear();
                    thrown_values_.clear();
                }
                break;
            case k::kU: params_.gravity = std::max(10.f, params_.gravity - 10); break;
            case k::kI: params_.gravity = std::min(400.f, params_.gravity + 10); break;
            case k::kO: params_.restitution = std::max(0.f, params_.restitution - 0.05f); break;
            case k::kL: params_.restitution = std::min(0.9f, params_.restitution + 0.05f); break;
            case k::kH: params_.friction = std::max(0.05f, params_.friction - 0.05f); break;
            case k::kY: params_.friction = std::min(1.5f, params_.friction + 0.05f); break;
            case k::kV: cam_tilt_deg_ = std::max(0.f, cam_tilt_deg_ - 2); break;
            case k::kB: cam_tilt_deg_ = std::min(40.f, cam_tilt_deg_ + 2); break;
            case k::kX: slow_ = !slow_; break;
            default: handled = false;
        }
        if (handled) {
            render();
            update_hud();
            return;
        }
    }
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
        case k::kG: palette_ = (palette_ + 1) % dice::kDiceColorCount; break;
        default: return;
    }
    const float az = light_az_ * kDeg, el = light_el_ * kDeg;
    look_.light = d3::normalize({std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az)});
    const auto& p = dice::kDiceColors[palette_];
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

    if (physics_ && playing_) {
        const float prev = play_t_;
        play_t_ = float(lv_tick_get() - play_start_) / 1000.f * (slow_ ? 0.25f : 1.f);
        // One knock per impact, at that die's pitch, louder the harder it hit.
        while (next_impact_ < track_.impacts.size() && track_.impacts[next_impact_].t <= play_t_) {
            const auto& im = track_.impacts[next_impact_++];
            if (im.t < prev || size_t(im.body) >= set_.size()) continue;
            platform::audio::play(platform::audio::Sound::Land, std::clamp(im.speed / 14.f, 0.12f, 1.f) * 0.8f, 0,
                                  pitch_for(dice_[size_t(set_[size_t(im.body)])].kind) * (slow_ ? 0.7f : 1.f));
        }
        for (size_t i = 0; i < poses_.size(); ++i) poses_[i] = track_.at(play_t_, i);
        if (play_t_ >= track_.duration()) playing_ = false;
        render();
        update_hud();
        return;
    }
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
    if (physics_) {
        render_table();
        return;
    }
    lv_canvas_fill_bg(canvas_, lv_color_hex(0x14161a), LV_OPA_COVER);
    d3::draw_die(canvas_, die(), q_, kW / 2.f, kCanvasH / 2.f, 66.f, look_, atlas_);
    lv_obj_invalidate(canvas_);
}

void LabScreen::update_hud() {
    char buf[320];
    static const char* names[7] = {"d4", "d6", "d8", "d10", "d12", "d20", "d%"};
    const int showing = d3::showing_value(die(), q_);
    std::snprintf(buf, sizeof buf,
                  "%s  showing %d%s   target %d   tilt %.0f   size %.2f   light %.0f/%.0f   %s\n"
                  "3-9 die  WASD QE spin  Space roll  JK target  T go  F1/F2 min/max  ZC RF light  VB tilt  NM size  G",
                  names[current_], showing, rolling_ ? " (rolling)" : "", target_, tilt_deg_, look_.number_size, light_az_, light_el_,
                  dice::kDiceColors[palette_].id);
    if (physics_) {
        std::string dice, shows;
        for (size_t i = 0; i < set_.size(); ++i) {
            dice += std::string(i ? " " : "") + names[set_[i]];
            if (i < poses_.size() && !thrown_values_.empty())
                shows += std::string(i ? " " : "") + std::to_string(d3::value_up(dice_[size_t(set_[i])], poses_[i].q));
        }
        std::snprintf(buf, sizeof buf,
                      "%s  %s %s  %.1fs %zu hits sim %.0fms  g%.0f b%.2f f%.2f cam%.0f%s\n"
                      "3-9 add  Bksp clear  Space throw  F1/F2 min/max  UI OL HY VB tune  X slow  P exit",
                      dice.empty() ? "(no dice)" : dice.c_str(), playing_ ? "rolling" : "showing", shows.c_str(),
                      track_.duration(), track_.impacts.size(), sim_ms_, params_.gravity, params_.restitution, params_.friction,
                      cam_tilt_deg_, slow_ ? " SLOW" : "");
    }
    lv_label_set_text(hud_, buf);
}

// Camera: looking down at the table, tipped toward the viewer by cam_tilt_deg_. World x right,
// y away, z up; view x right, y up the screen, z toward the viewer.
d3::Quat LabScreen::camera() const { return d3::Quat::axis_angle({1, 0, 0}, -cam_tilt_deg_ * kDeg); }

void LabScreen::throw_dice(Aim aim) {
    if (set_.empty()) return;
    std::string sources;
    dice::ChaChaRng rng(entropy_.draw(sources));  // how they're thrown, and (here) what they show
    auto uni = [&](float lo, float hi) { return lo + (hi - lo) * float(rng.roll(10001) - 1) / 10000.f; };
    d3::World world;
    world.box = box_;
    world.params = params_;
    for (size_t i = 0; i < set_.size(); ++i) {
        // From the left, in two rows, one column per pair; all heading right.
        d3::Body b;
        b.shape = &dice_[size_t(set_[i])];
        const float row = (i % 2) ? 1.f : -1.f;
        b.p = {-box_.half_w + 1.2f + float(i / 2) * 2.1f, row * uni(1.1f, std::max(1.1f, box_.half_d - 1.1f)),
               uni(1.5f, 3.f)};
        b.v = {uni(8, 16), uni(-3, 3), uni(1, 4)};
        b.w = {uni(-25, 25), uni(-25, 25), uni(-25, 25)};
        b.q = d3::Quat::axis_angle({uni(-1, 1), uni(-1, 1), uni(-1, 1)}, uni(0, 6.28f));
        world.bodies.push_back(b);
    }
    const uint64_t t0 = k::now_us();
    track_ = d3::simulate(world);
    sim_ms_ = float(k::now_us() - t0) / 1000.f;
    thrown_values_.clear();
    for (size_t i = 0; i < set_.size(); ++i) {
        const auto& d = dice_[size_t(set_[i])];
        const int n = (d.max_value - d.min_value) / d.value_step + 1;
        int v = d.min_value + (int(rng.roll(uint32_t(n))) - 1) * d.value_step;
        if (aim == Aim::Min) v = d.min_value;
        if (aim == Aim::Max) v = d.max_value;
        if (aim == Aim::Target && target_ >= d.min_value && target_ <= d.max_value &&
            (target_ - d.min_value) % d.value_step == 0)
            v = target_;
        d3::land_on(track_, i, d, v);
        thrown_values_.push_back(v);
    }
    poses_.assign(set_.size(), {});
    play_start_ = lv_tick_get();
    play_t_ = 0;
    next_impact_ = 0;
    playing_ = true;
}

void LabScreen::render_table() {
    lv_canvas_fill_bg(canvas_, kBg, LV_OPA_COVER);
    const d3::Quat cam = camera();
    const float cx = kW / 2.f, cy = kCanvasH / 2.f, focal = 14.f;
    auto to_screen = [&](d3::V3 world, float* scale) {
        const d3::V3 v = cam.rotate(world);
        const float k = focal / (focal - v.z);  // a little perspective: higher is bigger
        if (scale) *scale = k;
        return lv_point_precise_t{cx + v.x * kTableScale * k, cy - v.y * kTableScale * k};
    };

    lv_layer_t layer;
    lv_canvas_init_layer(canvas_, &layer);
    // Floor outline.
    lv_draw_line_dsc_t ld;
    lv_draw_line_dsc_init(&ld);
    ld.color = lv_color_hex(0x2c2f36);
    ld.width = 1;
    const d3::V3 corners[4] = {{-box_.half_w, -box_.half_d, 0}, {box_.half_w, -box_.half_d, 0},
                               {box_.half_w, box_.half_d, 0}, {-box_.half_w, box_.half_d, 0}};
    for (int i = 0; i < 4; ++i) {
        ld.p1 = to_screen(corners[i], nullptr);
        ld.p2 = to_screen(corners[(i + 1) % 4], nullptr);
        lv_draw_line(&layer, &ld);
    }
    // Shadows under the dice: smaller and fainter the higher they are.
    const float c = std::cos(cam_tilt_deg_ * kDeg);
    for (const auto& pose : poses_) {
        const float h = std::max(0.f, pose.p.z - 0.6f);
        float ks = 1;
        const lv_point_precise_t sp = to_screen({pose.p.x, pose.p.y, 0}, &ks);
        const float rs = kTableScale * ks * 0.85f * std::max(0.4f, 1 - h * 0.12f);
        lv_draw_rect_dsc_t rd;
        lv_draw_rect_dsc_init(&rd);
        rd.bg_color = lv_color_hex(0x000000);
        rd.bg_opa = lv_opa_t(std::clamp(110.f * (1 - h / 4.f), 20.f, 110.f));
        rd.radius = LV_RADIUS_CIRCLE;
        const lv_area_t sa = {int32_t(sp.x - rs), int32_t(sp.y - rs * c), int32_t(sp.x + rs), int32_t(sp.y + rs * c)};
        lv_draw_rect(&layer, &rd, &sa);
    }
    lv_canvas_finish_layer(canvas_, &layer);

    // Farthest from the eye first: a die in the air covers one on the floor, and of two side by side
    // the one nearer the middle (whose top leans outward in the perspective) covers the other.
    std::vector<size_t> order(poses_.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    auto eye_dist = [&](size_t i) {
        const d3::V3 v = cam.rotate(poses_[i].p);
        return v.x * v.x + v.y * v.y + (focal - v.z) * (focal - v.z);
    };
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return eye_dist(a) > eye_dist(b); });
    for (size_t i : order) {
        if (i >= set_.size()) continue;
        float k = 1;
        const lv_point_precise_t dp = to_screen(poses_[i].p, &k);
        d3::draw_die(canvas_, dice_[size_t(set_[i])], (cam * poses_[i].q).normalized(), float(dp.x), float(dp.y),
                     kTableScale * k, look_, atlas_);
    }
    lv_obj_invalidate(canvas_);
}

}  // namespace view
