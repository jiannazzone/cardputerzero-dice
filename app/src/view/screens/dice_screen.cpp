#include "dice_screen.h"

#include "audio.h"
#include "raw_keys.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace view {
namespace {

constexpr int kW = 320, kH = 170;
constexpr int kTrayW = 256, kTrayH = 127;
constexpr int kPanelX = 257, kPanelW = kW - kPanelX;
constexpr int kLegendY = 143, kLegendH = kH - kLegendY;

const lv_color_t BG = lv_color_hex(0x14161a);
const lv_color_t LINE = lv_color_hex(0x2c2f36);
const lv_color_t TXT = lv_color_hex(0xe8e6df);
const lv_color_t MUTED = lv_color_hex(0x9a9890);
const lv_color_t DIM = lv_color_hex(0x6d6b64);
const lv_color_t PENDING = lv_color_hex(0x8a877e);
const lv_color_t TEAL = lv_color_hex(0x5dcaa5);
const lv_color_t TEAL_BG = lv_color_hex(0x085041);
const lv_color_t TEAL_LIGHT = lv_color_hex(0x9fe1cb);
const lv_color_t DROP = lv_color_hex(0x55534e);
const lv_color_t GREEN = lv_color_hex(0x8fd16a);
const lv_color_t RED = lv_color_hex(0xe5534b);
const lv_color_t LIT_BG = lv_color_hex(0x1f2a24);
const lv_color_t HELD_BG = lv_color_hex(0x2c4a3e);

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t bg, bool filled) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, bg, 0);
    lv_obj_set_style_bg_opa(o, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    return o;
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, int x, int y, int w,
                lv_text_align_t align, const char* text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_remove_style_all(l);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, align, 0);
    lv_obj_set_pos(l, x, y);
    if (w > 0) lv_obj_set_width(l, w);
    lv_label_set_text(l, text);
    return l;
}

const lv_font_t* font_for_radius(float r) {
    if (r >= 21) return &lv_font_montserrat_20;
    if (r >= 16) return &lv_font_montserrat_16;
    if (r >= 12) return &lv_font_montserrat_12;
    return &lv_font_montserrat_10;
}

// Unrotated outline for each die shape, as offsets from the centre in units of r.
std::vector<lv_point_precise_t> outline(dice::Die d, float r, float angle) {
    std::vector<std::pair<float, float>> p;
    auto ring = [&](int n, float rad, float start_deg, float dy) {
        for (int i = 0; i < n; ++i) {
            const float a = (start_deg + i * 360.f / n) * float(M_PI) / 180.f;
            p.push_back({rad * std::cos(a), rad * std::sin(a) + dy});
        }
    };
    switch (d) {
        case dice::Die::D4: ring(3, 1.2f, -90, 0.18f); break;
        case dice::Die::D6: p = {{-0.86f, -0.86f}, {0.86f, -0.86f}, {0.86f, 0.86f}, {-0.86f, 0.86f}}; break;
        case dice::Die::D8: p = {{0, -1.18f}, {1.0f, 0}, {0, 1.18f}, {-1.0f, 0}}; break;
        case dice::Die::D10:
        case dice::Die::D100: p = {{0, -1.22f}, {0.98f, 0.22f}, {0, 0.92f}, {-0.98f, 0.22f}}; break;
        case dice::Die::D12: ring(5, 1.1f, -90, 0.04f); break;
        case dice::Die::D20: ring(6, 1.12f, -90, 0); break;
    }
    const float c = std::cos(angle), s = std::sin(angle);
    std::vector<lv_point_precise_t> out;
    for (auto& q : p) {
        const float x = q.first * r, y = q.second * r;
        out.push_back({static_cast<lv_value_precise_t>(x * c - y * s), static_cast<lv_value_precise_t>(x * s + y * c)});
    }
    return out;
}

// Extra facet strokes that tell similar silhouettes apart: the d10's lower "V" of adjacent faces.
std::vector<std::pair<lv_point_precise_t, lv_point_precise_t>> facets(dice::Die d, float r, float angle) {
    std::vector<std::pair<lv_point_precise_t, lv_point_precise_t>> out;
    if (d != dice::Die::D10 && d != dice::Die::D100) return out;
    const float c = std::cos(angle), s = std::sin(angle);
    auto rot = [&](float x, float y) {
        return lv_point_precise_t{static_cast<lv_value_precise_t>((x * c - y * s) * r),
                                  static_cast<lv_value_precise_t>((x * s + y * c) * r)};
    };
    out.push_back({rot(-0.98f, 0.22f), rot(0, 0.58f)});
    out.push_back({rot(0.98f, 0.22f), rot(0, 0.58f)});
    out.push_back({rot(0, 0.58f), rot(0, 0.92f)});
    return out;
}

float label_dy(dice::Die d) {
    switch (d) {
        case dice::Die::D4: return 0.32f;
        case dice::Die::D10:
        case dice::Die::D100: return -0.24f;
        default: return 0.f;
    }
}

void set_opa_cb(void* obj, int32_t v) { lv_obj_set_style_opa(static_cast<lv_obj_t*>(obj), v, 0); }

}  // namespace

DiceScreen::DiceScreen(app::DiceController& controller) : c_(controller) {
    root_ = lv_screen_active();
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root_, BG, 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);

    tray_ = box(root_, 0, 0, kTrayW, kTrayH, BG, false);
    lv_obj_add_event_cb(tray_, tray_draw_cb, LV_EVENT_DRAW_MAIN, this);

    // 3D look: real solids drawn into a canvas over the tray (see dice3d/).
    const d3::Kind kinds[dice::kDieKinds] = {d3::Kind::D4,  d3::Kind::D6,  d3::Kind::D8,  d3::Kind::D10,
                                             d3::Kind::D12, d3::Kind::D20, d3::Kind::D100};
    std::vector<std::string> labels;
    for (int i = 0; i < dice::kDieKinds; ++i) {
        solids_[size_t(i)] = d3::make_die(kinds[i]);
        for (const auto& f : solids_[size_t(i)].faces) labels.push_back(f.label);
        for (const auto& l : solids_[size_t(i)].vertex_label) labels.push_back(l);
    }
    atlas_.build(&lv_font_montserrat_20, labels);
    apply_colors();
    preview_buf_ = lv_draw_buf_create(kPreviewSize, kPreviewSize, LV_COLOR_FORMAT_ARGB8888, 0);
    canvas_buf_ = lv_draw_buf_create(kTrayW, kTrayH, LV_COLOR_FORMAT_ARGB8888, 0);
    canvas_ = lv_canvas_create(root_);
    lv_canvas_set_draw_buf(canvas_, canvas_buf_);
    lv_obj_set_pos(canvas_, 0, 0);
    lv_obj_add_flag(canvas_, LV_OBJ_FLAG_HIDDEN);

    line_ = label(root_, &lv_font_montserrat_12, MUTED, 4, 127, kTrayW - 8, LV_TEXT_ALIGN_LEFT, "");
    lv_label_set_long_mode(line_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(line_, 15);

    box(root_, kTrayW, 0, 1, kLegendY - 1, LINE, true);
    box(root_, 0, kLegendY - 1, kW, 1, LINE, true);

    formula_ = label(root_, &lv_font_montserrat_10, MUTED, kPanelX + 1, 8, kPanelW - 2, LV_TEXT_ALIGN_CENTER, "");
    lv_label_set_long_mode(formula_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(formula_, 36);
    total_ = label(root_, &lv_font_montserrat_28, TXT, kPanelX, 52, kPanelW, LV_TEXT_ALIGN_CENTER, "");
    badge_ = label(root_, &lv_font_montserrat_10, TEAL_LIGHT, kPanelX + 10, 96, kPanelW - 20, LV_TEXT_ALIGN_CENTER, "ADV");
    lv_obj_set_style_bg_color(badge_, TEAL_BG, 0);
    lv_obj_set_style_bg_opa(badge_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(badge_, 3, 0);
    lv_obj_set_style_pad_ver(badge_, 2, 0);
    roll_hint_ = label(root_, &lv_font_montserrat_10, DIM, kPanelX, 124, kPanelW, LV_TEXT_ALIGN_CENTER, "");

    for (int i = 0; i < dice::kDieKinds; ++i) {
        const int x0 = i * kW / dice::kDieKinds, x1 = (i + 1) * kW / dice::kDieKinds;
        cells_[i] = box(root_, x0, kLegendY, x1 - x0, kLegendH, BG, true);
        if (i < dice::kDieKinds - 1) {
            lv_obj_set_style_border_color(cells_[i], LINE, 0);
            lv_obj_set_style_border_width(cells_[i], 1, 0);
            lv_obj_set_style_border_side(cells_[i], LV_BORDER_SIDE_RIGHT, 0);
        }
        cell_names_[i] = label(cells_[i], &lv_font_montserrat_12, TXT, 0, 2, x1 - x0, LV_TEXT_ALIGN_CENTER,
                               dice::name(dice::die_at(i)));
        cell_keys_[i] = label(cells_[i], &lv_font_montserrat_10, DIM, 0, 15, x1 - x0, LV_TEXT_ALIGN_CENTER, "");
    }

    flash_ = box(lv_layer_top(), 0, 0, kW, kH, BG, false);
    lv_obj_set_style_border_width(flash_, 3, 0);
    lv_obj_add_flag(flash_, LV_OBJ_FLAG_HIDDEN);

    timer_ = lv_timer_create(tick_cb, 16, this);
    rebuild();
}

DiceScreen::~DiceScreen() {
    if (timer_) lv_timer_delete(timer_);
    if (canvas_) lv_obj_delete(canvas_);
    if (canvas_buf_) lv_draw_buf_destroy(canvas_buf_);
    if (preview_buf_) lv_draw_buf_destroy(preview_buf_);
}

void DiceScreen::tick_cb(lv_timer_t* t) { static_cast<DiceScreen*>(lv_timer_get_user_data(t))->tick(); }

void DiceScreen::tray_draw_cb(lv_event_t* e) {
    auto* self = static_cast<DiceScreen*>(lv_event_get_user_data(e));
    self->draw_tray(lv_event_get_layer(e));
}

uint32_t DiceScreen::vrand(uint32_t n) {
    if (!vrng_) vrng_ = std::make_unique<dice::ChaChaRng>(c_.anim_seed());
    return vrng_->roll(n) - 1;
}

void DiceScreen::tick() {
    platform::keys::Event ev;
    while (platform::keys::poll(ev)) c_.handle_key(ev);
    c_.update(platform::keys::now_us());
    const uint32_t now = lv_tick_get();
    for (int n = std::min(c_.take_clicks(), 3); n > 0; --n) platform::audio::play(platform::audio::Sound::Tick);

    const bool shaking = c_.shaking();
    if (shaking && !was_shaking_) {
        // Fresh visual randomness for this shake (still no libc RNG).
        dice::Blake2s h;
        h.update(c_.anim_seed().data(), 32);
        ++vrng_counter_;
        h.update(&vrng_counter_, sizeof vrng_counter_);
        vrng_ = std::make_unique<dice::ChaChaRng>(h.finalize());
        if (c_.result_matches_pool()) {  // show the pool as "unrolled" while shaking
            for (auto& v : vdice_) v.flicker = "?";
        }
        for (auto& v : vdice_) {  // 3D: each die starts spinning about its own axis
            v.spin_axis = d3::normalize({float(int(vrand(201)) - 100), float(int(vrand(201)) - 100),
                                         float(int(vrand(201)) - 100)});
        }
        last_frame_ms_ = now;
    }

    const bool new_roll = c_.take_new_roll();
    if (new_roll) {
        std::vector<VDie> before = vdice_;
        build_vdice();
        layout_vdice();
        const bool same_dice = before.size() == vdice_.size();
        if (same_dice)  // 3D: tumble from wherever each die was, about the axis it was spinning on
            for (size_t i = 0; i < vdice_.size(); ++i) {
                vdice_[i].q = before[i].q;
                vdice_[i].spin_axis = before[i].spin_axis;
            }
        vrng_ = std::make_unique<dice::ChaChaRng>(c_.anim_seed());
        // After a shake the dice are already spinning: carry that spin on and land sooner.
        // (If the dice changed, there's no spin to carry, so they get a fresh one.)
        start_tumble(was_shaking_ ? 450 : 900, was_shaking_ && same_dice);
        pending_flash_ = c_.result() && (c_.result()->any_nat20() || c_.result()->any_nat1());
        seen_version_ = 0;  // force panel refresh below
    }
    was_shaking_ = shaking;

    if (c_.version() != seen_version_) {
        if (c_.dice_color() != colors_) apply_colors();  // before the Settings preview redraws
#if LV_USE_PERF_MONITOR
        if (c_.perf_overlay() != perf_shown_) {
            perf_shown_ = c_.perf_overlay();
            if (perf_shown_) lv_sysmon_show_performance(nullptr);
            else lv_sysmon_hide_performance(nullptr);
        }
#endif
        if (!new_roll && !tumbling_) {
            build_vdice();
            layout_vdice();
        }
        update_panel();
        update_legend();
        update_overlay();
        lv_obj_invalidate(tray_);
        seen_version_ = c_.version();
        if (use_3d() != shown_3d_) {
            shown_3d_ = use_3d();
            if (shown_3d_) lv_obj_remove_flag(canvas_, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(canvas_, LV_OBJ_FLAG_HIDDEN);
        }
        if (shown_3d_) render_3d();
    }

    if (tumbling_ || shaking) {
        animate(now);
        if (shown_3d_) render_3d();
        else lv_obj_invalidate(tray_);
    }
}

void DiceScreen::rebuild() {
    build_vdice();
    layout_vdice();
    shown_3d_ = use_3d();
    if (shown_3d_) {
        lv_obj_remove_flag(canvas_, LV_OBJ_FLAG_HIDDEN);
        render_3d();
    }
    update_panel();
    update_legend();
    update_overlay();
    lv_obj_invalidate(tray_);
    seen_version_ = c_.version();
}

void DiceScreen::build_vdice() {
    vdice_.clear();
    const auto& pool = c_.pool();
    if (c_.result_matches_pool()) {
        const bool adv = pool.adv != dice::Advantage::None;
        for (const auto& d : c_.result()->dice) {
            if (d.die == dice::Die::D100) {
                vdice_.push_back({dice::Die::D100, d.tens_text(), Look::Normal, 10});
                vdice_.back().value3d = (d.value % 100) / 10 * 10;  // tens die: 00 ... 90
                vdice_.push_back({dice::Die::D10, d.ones_text(), Look::Normal, 10});
                vdice_.back().value3d = d.value % 10;               // ones die: 0 ... 9
                continue;
            }
            Look look = Look::Normal;
            if (d.die == dice::Die::D20) {
                if (d.dropped) look = Look::Dropped;
                else if (d.nat20) look = Look::Nat20;
                else if (d.nat1) look = Look::Nat1;
                else if (adv) look = Look::Kept;
            }
            vdice_.push_back({d.die, std::to_string(d.value), look, dice::sides(d.die)});
            vdice_.back().value3d = (d.die == dice::Die::D10 && d.value == 10) ? 0 : d.value;  // d10 "0" is 10
        }
    } else {
        for (int i = 0; i < dice::kDieKinds; ++i) {
            const dice::Die d = dice::die_at(i);
            for (int n = 0; n < pool.counts[i]; ++n) {
                if (d == dice::Die::D100) {
                    vdice_.push_back({dice::Die::D100, "", Look::Pending, 10});
                    vdice_.push_back({dice::Die::D10, "", Look::Pending, 10});
                } else if (d == dice::Die::D20 && pool.adv != dice::Advantage::None) {
                    vdice_.push_back({d, "", Look::Pending, 20});
                    vdice_.push_back({d, "", Look::Pending, 20});
                } else {
                    vdice_.push_back({d, "", Look::Pending, dice::sides(d)});
                }
            }
        }
    }
}

void DiceScreen::layout_vdice() {
    // A slot holds one die, or a d% pair (tens + ones d10s side by side, kept together).
    std::vector<std::pair<int, int>> slots;  // first index, die count (1 or 2)
    for (int i = 0; i < static_cast<int>(vdice_.size());) {
        const bool pair = vdice_[i].shape == dice::Die::D100 && i + 1 < static_cast<int>(vdice_.size());
        slots.push_back({i, pair ? 2 : 1});
        i += pair ? 2 : 1;
    }
    const int n = static_cast<int>(slots.size());
    if (!n) return;
    float r = use_3d() ? 40 : 24, cell = 0;  // solids read better a bit larger when there's room
    int cols = 1, rows = 1;
    for (; r >= 7; r -= 1) {
        cell = r * 2.5f;
        cols = std::max(1, int((kTrayW - 8) / cell));
        rows = std::max(1, int((kTrayH - 6) / cell));
        if (cols * rows >= n) break;
    }
    int count = std::min(n, cols * rows);
    if (count < n) {  // too many to draw; the breakdown line still lists everything
        vdice_.resize(slots[count].first);
        slots.resize(count);
    }
    const int rows_used = (count + cols - 1) / cols;
    const float y0 = (kTrayH - rows_used * cell) / 2 + cell / 2;
    // Deterministic small tilt per position so the tray looks tossed, not gridded.
    static const float kTilt[] = {-0.18f, 0.11f, -0.05f, 0.2f, -0.13f, 0.07f, 0.16f, -0.09f, 0.02f};
    for (int s = 0; s < count; ++s) {
        const int row = s / cols, col = s % cols;
        const int in_row = std::min(cols, count - row * cols);
        const float x0 = (kTrayW - in_row * cell) / 2 + cell / 2;
        const float sx = x0 + col * cell + ((row % 2) ? cell * 0.08f : -cell * 0.08f);
        const float sy = y0 + row * cell;
        const auto [first, len] = slots[s];
        for (int j = 0; j < len; ++j) {
            auto& v = vdice_[first + j];
            if (len == 2) {
                v.r = r * 0.62f;
                v.x = sx + (j ? 1.f : -1.f) * v.r * 1.02f;
            } else {
                v.r = r;
                v.x = sx;
            }
            v.y = sy;
            v.rest_angle = kTilt[(first + j) % 9] * (len == 2 ? 0.5f : 1.f);
            v.ra = v.rest_angle;
            v.rx = v.x;
            v.ry = v.y;
        }
    }
    set_rest_poses();
}

// 3D resting orientation per die: the result face toward the viewer (unrolled dice show an
// arbitrary but stable face), with a little per-slot yaw and in-plane turn so the tray looks tossed.
void DiceScreen::set_rest_poses() {
    static const float kYaw[] = {-8, 6, -3, 9, -6, 4};
    for (size_t i = 0; i < vdice_.size(); ++i) {
        auto& v = vdice_[i];
        const auto& s = solid_for(v.shape);
        int value = v.value3d;
        if (value < 0) {
            const int n = (s.max_value - s.min_value) / s.value_step + 1;
            value = s.min_value + int((i * 7 + 3) % size_t(n)) * s.value_step;
        }
        const float yaw = kYaw[i % 6] * (v.shape == dice::Die::D20 ? 0.5f : 1.f);
        v.q_rest = d3::rest_pose(s, value, s.rest_tilt_deg, yaw, v.rest_angle * 180.f / float(M_PI));
        v.q = v.q_rest;
    }
}

void DiceScreen::render_3d() {
    lv_canvas_fill_bg(canvas_, BG, LV_OPA_COVER);
    const bool animating = tumbling_ || c_.shaking();
    std::vector<d3::DieDraw> items;
    items.reserve(vdice_.size());
    for (const auto& v : vdice_) {
        Look look = v.look;
        // Nothing is revealed until the dice land: not the crit colours, not which d20 is dropped.
        if (animating && look != Look::Pending) look = Look::Normal;
        items.push_back({&solid_for(v.shape), v.q, v.rx, v.ry, v.r * 1.12f, &looks3d_[size_t(look)]});
    }
    d3::draw_dice(canvas_, items, atlas_);
    lv_obj_invalidate(canvas_);
}

void DiceScreen::start_tumble(uint32_t duration_ms, bool from_shake) {
    // Flat dice don't move: the numbers on their faces spin like a slot machine, slow down,
    // and land. (Movement and physics are reserved for the 3D look.)
    // From a shake, the landing continues the shake's motion (same axes, speed and rattle level)
    // and only slows it down; a fresh spin here would look like a second roll.
    tumble_gain_ = from_shake ? shake_gain(c_.shake_energy()) : 0.9f;
    const float shake_w = shake_spin(c_.shake_energy());
    for (auto& v : vdice_) {
        v.flicker = std::to_string(1 + vrand(v.sides_for_flicker));
        // 3D: tumble in place about a random axis, slowing down, then turn to the result.
        v.q_from = v.q;
        if (from_shake) {
            v.spin_speed = shake_w;
            continue;
        }
        v.spin_axis = d3::normalize({float(int(vrand(201)) - 100), float(int(vrand(201)) - 100),
                                     float(int(vrand(201)) - 100)});
        v.spin_speed = 9.f + float(vrand(700)) / 100.f;
    }
    tumbling_ = true;
    tumble_start_ms_ = last_flicker_ms_ = lv_tick_get();
    tumble_ms_ = duration_ms;
    update_panel();
}

// The chosen dice colour: 3D shading for every look, and the flat look's outline colour. Unrolled
// dice are a muted version of it; crits and the dropped d20 keep fixed colours (see dice_colors.h).
void DiceScreen::apply_colors() {
    colors_ = c_.dice_color();
    const auto& p = dice::kDiceColors[colors_];
    auto look = [](uint32_t dark, uint32_t light, uint32_t ink) {
        d3::Look l;
        l.body_dark = lv_color_hex(dark);
        l.body_light = lv_color_hex(light);
        l.ink = lv_color_hex(ink);
        return l;
    };
    auto mute = [](uint32_t c, uint32_t grey, int keep_pct) {  // blend toward a grey
        auto ch = [&](int s) { return ((int(c >> s & 0xff) * keep_pct + int(grey >> s & 0xff) * (100 - keep_pct)) / 100) << s; };
        return uint32_t(ch(16) | ch(8) | ch(0));
    };
    looks3d_[size_t(Look::Normal)] = look(p.dark, p.light, p.ink);
    looks3d_[size_t(Look::Kept)] = looks3d_[size_t(Look::Normal)];
    looks3d_[size_t(Look::Pending)] =  // not rolled yet
        look(mute(p.dark, 0x1a1c1e, 40), mute(p.light, 0x50555a, 40), mute(p.ink, 0xa0a4a6, 50));
    looks3d_[size_t(Look::Dropped)] = look(0x1c1d20, 0x4a4c52, 0x9a9ca2);
    looks3d_[size_t(Look::Nat20)] = look(0x1b4210, 0x6cc04a, 0xf7fff0);
    looks3d_[size_t(Look::Nat1)] = p.nat1_ink ? look(p.nat1_dark, p.nat1_light, p.nat1_ink)
                                              : look(0x3d0c0c, 0xe8605c, 0xfff6ea);
    flat_color_ = lv_color_hex(p.flat);
}

// Settings page: one d20 in the chosen colour and look.
void DiceScreen::draw_preview(lv_obj_t* canvas) {
    lv_canvas_fill_bg(canvas, BG, LV_OPA_COVER);
    constexpr float c = kPreviewSize / 2.f;
    if (c_.dice_3d()) {
        const auto& s = solid_for(dice::Die::D20);
        d3::draw_die(canvas, s, d3::rest_pose(s, 17, s.rest_tilt_deg, 14.f), c, c, c * 0.86f,
                     looks3d_[size_t(Look::Normal)], atlas_);
        return;
    }
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    const auto pts = outline(dice::Die::D20, c * 0.8f, 0.f);
    lv_draw_line_dsc_t ld;
    lv_draw_line_dsc_init(&ld);
    ld.color = flat_color_;
    ld.width = 2;
    ld.round_start = ld.round_end = 1;
    for (size_t i = 0; i < pts.size(); ++i) {
        ld.p1 = {c + pts[i].x, c + pts[i].y};
        ld.p2 = {c + pts[(i + 1) % pts.size()].x, c + pts[(i + 1) % pts.size()].y};
        lv_draw_line(&layer, &ld);
    }
    lv_draw_label_dsc_t td;
    lv_draw_label_dsc_init(&td);
    td.color = flat_color_;
    td.font = &lv_font_montserrat_20;
    td.align = LV_TEXT_ALIGN_CENTER;
    td.text = "17";
    lv_area_t a = {0, int32_t(c - 11), kPreviewSize - 1, int32_t(c + 11)};
    lv_draw_label(&layer, &td, &a);
    lv_canvas_finish_layer(canvas, &layer);
}

// While shaking: 3D spin rate (rad/s) and rattle level, from the shake's energy. The landing after a
// shake starts from the same values, read at that moment, so the motion carries on unbroken.
float DiceScreen::shake_spin(float energy) { return 6.f + 10.f * std::clamp(energy, 0.f, 1.5f); }
float DiceScreen::shake_gain(float energy) { return std::clamp(0.3f + 0.35f * energy, 0.3f, 0.9f); }

// Bigger dice sound lower: playback rate by size (d% is a pair of d10s).
float DiceScreen::pitch_for(dice::Die d) {
    switch (d) {
        case dice::Die::D4: return 1.45f;
        case dice::Die::D6: return 1.28f;
        case dice::Die::D8: return 1.14f;
        case dice::Die::D10:
        case dice::Die::D100: return 1.0f;
        case dice::Die::D12: return 0.88f;
        case dice::Die::D20: return 0.78f;
    }
    return 1.f;
}

void DiceScreen::rattle(float gain) {
    // Up to 5 dice click per number change: each at its own size's pitch, nudged +-10%, with a
    // random delay (0-45 ms), a random level, and some dice sitting a beat out.
    const int n = static_cast<int>(vdice_.size());
    if (!n) return;
    const int clicks = std::min(n, 5);
    const float each = gain / std::sqrt(float(clicks));  // a crowd of clicks, not a louder one
    bool any = false;
    for (int i = 0; i < clicks; ++i) {
        const auto& v = vdice_[n <= 5 ? i : int(vrand(uint32_t(n)))];
        if (vrand(4) == 0 && (any || i + 1 < clicks)) continue;  // skip ~1 in 4, but never all
        any = true;
        const float rate = pitch_for(v.shape) * (0.9f + vrand(21) / 100.f);
        platform::audio::play(platform::audio::Sound::Rattle, each * (0.55f + vrand(46) / 100.f),
                              int(vrand(46)), rate);
    }
}

void DiceScreen::animate(uint32_t now) {
    const float dt = std::clamp(float(now - last_frame_ms_) / 1000.f, 0.f, 0.05f);
    last_frame_ms_ = now;
    if (tumbling_) {
        const float p = std::min(1.f, float(now - tumble_start_ms_) / float(tumble_ms_));
        if (shown_3d_) {
            const float t = float(now - tumble_start_ms_) / 1000.f, tau = 0.4f;
            const float b = std::clamp((p - 0.35f) / 0.65f, 0.f, 1.f), s = b * b * (3 - 2 * b);
            for (auto& v : vdice_) {
                const d3::Quat free =
                    d3::Quat::axis_angle(v.spin_axis, v.spin_speed * tau * (1 - std::exp(-t / tau))) * v.q_from;
                v.q = p >= 1.f ? v.q_rest : d3::slerp(free, v.q_rest, s);
            }
        }
        // Number changes every 45 ms at first, slowing to ~220 ms just before landing.
        const uint32_t interval = 45 + uint32_t(175.f * p * p);
        if (now - last_flicker_ms_ >= interval && p < 1.f) {
            last_flicker_ms_ = now;
            for (auto& v : vdice_) v.flicker = std::to_string(1 + vrand(v.sides_for_flicker));
            // Rattle clicks per number change, one per die (up to 5), staggered a few ms:
            // more dice sound busier. It slows and softens with the spin.
            rattle(tumble_gain_ * (1.f - 0.55f * p));
        }
        if (p >= 1.f) {
            tumbling_ = false;
            for (auto& v : vdice_) v.flicker.clear();
            update_panel();
            // One knock per die (up to 8) in a quick, uneven cascade; the crit sting follows the last.
            const int knocks = std::clamp(int(vdice_.size()), 1, 8);
            int at = 0;
            for (int i = 0; i < knocks; ++i) {
                const auto& v = vdice_[size_t(i) % vdice_.size()];
                const float rate = pitch_for(v.shape) * (0.96f + vrand(9) / 100.f);
                platform::audio::play(platform::audio::Sound::Land, i ? 0.55f + vrand(30) / 100.f : 0.85f, at, rate);
                at += 22 + int(vrand(30));
            }
            const int sting_at = at + 20;
            if (const auto& r = c_.result(); r && r->any_nat20()) platform::audio::play(platform::audio::Sound::Nat20, 1.f, sting_at);
            else if (r && r->any_nat1()) platform::audio::play(platform::audio::Sound::Nat1, 1.f, sting_at);
            if (pending_flash_) {
                pending_flash_ = false;
                flash(c_.result() && c_.result()->any_nat20());
            }
        }
        return;
    }
    // Shaking: 3D dice spin about wandering axes, faster the harder it's shaken.
    if (shown_3d_) {
        const float w = shake_spin(c_.shake_energy());
        for (auto& v : vdice_) {
            v.spin_axis = d3::normalize(v.spin_axis + d3::V3{float(int(vrand(21)) - 10) / 100.f,
                                                             float(int(vrand(21)) - 10) / 100.f,
                                                             float(int(vrand(21)) - 10) / 100.f});
            v.q = (d3::Quat::axis_angle(v.spin_axis, w * dt) * v.q).normalized();
        }
    }
    // Shaking: numbers keep spinning fast until the device settles and the roll lands.
    if (now - last_flicker_ms_ >= 45) {
        last_flicker_ms_ = now;
        for (auto& v : vdice_) v.flicker = std::to_string(1 + vrand(v.sides_for_flicker));
        // Rattle with the shake: louder the harder it's shaken, a few beats skipped for texture.
        if (vrand(3)) rattle(shake_gain(c_.shake_energy()));
    }
    update_panel();
}

void DiceScreen::draw_tray(lv_layer_t* layer) {
    if (shown_3d_) return;  // the 3D canvas covers the tray
    lv_area_t a;
    lv_obj_get_coords(tray_, &a);
    const bool animating = tumbling_ || c_.shaking();
    for (const auto& v : vdice_) {
        lv_color_t stroke = TXT, text = TXT;
        bool fill = false;
        switch (v.look) {
            case Look::Pending: stroke = PENDING; text = TXT; break;
            case Look::Normal:
            case Look::Kept: stroke = flat_color_; text = flat_color_; break;
            case Look::Dropped: stroke = DROP; text = DROP; break;
            case Look::Nat20: stroke = GREEN; text = GREEN; fill = true; break;
            case Look::Nat1: stroke = RED; text = RED; fill = true; break;
        }
        if (animating) stroke = TXT, text = TXT, fill = false;  // reveal kept/dropped and crits on landing
        const float cx = a.x1 + v.rx, cy = a.y1 + v.ry;
        auto pts = outline(v.shape, v.r, v.ra);
        if (fill) {
            lv_draw_triangle_dsc_t t;
            lv_draw_triangle_dsc_init(&t);
            t.color = stroke;
            t.opa = LV_OPA_20;
            for (size_t i = 1; i + 1 < pts.size(); ++i) {
                t.p[0] = {cx + pts[0].x, cy + pts[0].y};
                t.p[1] = {cx + pts[i].x, cy + pts[i].y};
                t.p[2] = {cx + pts[i + 1].x, cy + pts[i + 1].y};
                lv_draw_triangle(layer, &t);
            }
        }
        lv_draw_line_dsc_t ld;
        lv_draw_line_dsc_init(&ld);
        ld.color = stroke;
        ld.width = v.r >= 12 ? 2 : 1;
        ld.round_start = 1;
        ld.round_end = 1;
        for (size_t i = 0; i < pts.size(); ++i) {
            const auto& p = pts[i];
            const auto& q = pts[(i + 1) % pts.size()];
            ld.p1 = {cx + p.x, cy + p.y};
            ld.p2 = {cx + q.x, cy + q.y};
            lv_draw_line(layer, &ld);
        }
        for (const auto& f : facets(v.shape, v.r, v.ra)) {
            ld.p1 = {cx + f.first.x, cy + f.first.y};
            ld.p2 = {cx + f.second.x, cy + f.second.y};
            lv_draw_line(layer, &ld);
        }
        const std::string& s = !v.flicker.empty() ? v.flicker : v.text;
        if (s.empty()) continue;
        const lv_font_t* font = font_for_radius(v.r);
        lv_draw_label_dsc_t td;
        lv_draw_label_dsc_init(&td);
        td.font = font;
        td.color = text;
        td.text = s.c_str();
        td.text_local = 1;
        td.align = LV_TEXT_ALIGN_CENTER;
        const int h = lv_font_get_line_height(font);
        const int ty = int(cy + label_dy(v.shape) * v.r - h / 2.f);
        lv_area_t ta = {int(cx - v.r), ty, int(cx + v.r), ty + h};
        lv_draw_label(layer, &td, &ta);
    }
}

void DiceScreen::update_panel() {
    const auto& pool = c_.pool();
    const bool animating = tumbling_ || c_.shaking();
    // One die group per line ("3d6" / "+d8" / "+d20") so the narrow panel never breaks mid-token.
    std::string formula = pool.formula();
    for (size_t i = 1; i < formula.size(); ++i) {
        if (formula[i] == '+') formula.insert(i++, "\n");
    }
    lv_label_set_text(formula_, pool.empty() ? "no dice" : formula.c_str());

    std::string total;
    if (animating) total = "...";
    else if (c_.result_matches_pool()) total = std::to_string(c_.result()->total);
    else if (!pool.empty()) total = "-";
    const lv_font_t* f = total.size() <= 2 ? &lv_font_montserrat_28
                         : total.size() == 3 ? &lv_font_montserrat_24 : &lv_font_montserrat_18;
    lv_obj_set_style_text_font(total_, f, 0);
    lv_obj_set_style_text_color(total_, c_.result_matches_pool() && !animating ? TXT : MUTED, 0);
    lv_label_set_text(total_, total.c_str());

    if (pool.adv == dice::Advantage::None) {
        lv_obj_add_flag(badge_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(badge_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(badge_, pool.adv == dice::Advantage::Advantage ? "ADV" : "DIS");
    }
    lv_label_set_text(roll_hint_, c_.sound_on() ? "M help" : LV_SYMBOL_MUTE "  M help");

    std::string line;
    lv_color_t line_color = MUTED;
    if (!c_.hint().empty()) {
        line = c_.hint();
        line_color = TXT;
    } else if (animating) {
        line = "Rolling...";
    } else if (c_.result_matches_pool()) {
        line = c_.result()->breakdown();
        line_color = TXT;
    } else if (pool.empty()) {
        line = "Press 3-9 to add dice";
    } else {
        line = c_.has_imu() ? "Enter or shake to roll" : "Enter to roll";
    }
    lv_obj_set_style_text_color(line_, line_color, 0);
    lv_label_set_text(line_, line.c_str());
}

void DiceScreen::update_legend() {
    const auto& pool = c_.pool();
    for (int i = 0; i < dice::kDieKinds; ++i) {
        const int n = pool.counts[i];
        const bool held = c_.held_die() == i;
        lv_obj_set_style_bg_color(cells_[i], held ? HELD_BG : n ? LIT_BG : BG, 0);
        lv_obj_set_style_text_color(cell_names_[i], n || held ? TEAL : TXT, 0);
        char buf[16];
        if (n) std::snprintf(buf, sizeof buf, "%d  x%d", i + 3, n);
        else std::snprintf(buf, sizeof buf, "%d", i + 3);
        lv_label_set_text(cell_keys_[i], buf);
    }
}

void DiceScreen::update_overlay() {
    using O = app::DiceController::Overlay;
    if (overlay_) {
        lv_obj_delete(overlay_);
        overlay_ = nullptr;
    }
    const O which = c_.overlay();
    if (which == O::None) return;

    overlay_ = box(root_, 0, 0, kW, kLegendY - 1, BG, true);
    auto title = [&](const char* t, const char* close_hint) {
        label(overlay_, &lv_font_montserrat_12, MUTED, 8, 4, 0, LV_TEXT_ALIGN_LEFT, t);
        label(overlay_, &lv_font_montserrat_10, DIM, 160, 6, 152, LV_TEXT_ALIGN_RIGHT, close_hint);
    };

    if (which == O::Help) {
        title("Keys", "M / Esc to close");
        struct Row { const char* key; const char* what; };
        std::vector<Row> left = {{"3 - 9", "add d4 ... d%"},    {"hold 3-9 + F", "one more"},
                                 {"hold 3-9 + X", "one fewer"},   {"A / D", "adv / disadv"},
                                 {"Bksp", "clear dice"},          {"V", "sound on / off"},
                                 {"Fn + S / D", "volume"}};
        std::vector<Row> right = {{"Enter", c_.has_imu() ? "roll (or shake)" : "roll"},
                                  {"S", "save preset"},           {"L", "load preset"},
                                  {"Tab", "history"},             {"E", "entropy"},
                                  {"O", "settings"},              {"hold Esc", "quit"}};
        auto column = [&](const std::vector<Row>& rows, int x, int key_w) {
            int y = 22;
            for (const auto& r : rows) {
                label(overlay_, &lv_font_montserrat_10, TEAL, x, y, key_w, LV_TEXT_ALIGN_LEFT, r.key);
                label(overlay_, &lv_font_montserrat_10, TXT, x + key_w + 4, y, 160 - key_w - 8, LV_TEXT_ALIGN_LEFT, r.what);
                y += 16;
            }
        };
        column(left, 8, 68);
        column(right, 168, 48);
        return;
    }

    if (which == O::Settings) {
        using C = app::DiceController;
        title("Settings", "F/X move   Z/C change");
        struct Row { const char* name; std::string value; };
        Row rows[C::kSettingsRows] = {
            {"Dice look", c_.dice_3d() ? "3D" : "Flat"},
            {"Dice colour", dice::kDiceColors[c_.dice_color()].name},
            {"Sound", c_.sound_on() ? "On" : "Off"},
        };
        auto& sel = rows[c_.settings_selection()].value;  // the selected value shows it can change
        sel = "< " + sel + " >";
        constexpr int kRowW = kW - 8 - kPreviewSize - 6;
        for (int i = 0; i < C::kSettingsRows; ++i) {
            const bool on = i == c_.settings_selection();
            auto* row = box(overlay_, 4, 22 + i * 24, kRowW, 22, on ? LIT_BG : BG, on);
            lv_obj_set_style_radius(row, 3, 0);
            label(row, &lv_font_montserrat_14, on ? TEAL : TXT, 8, 3, 110, LV_TEXT_ALIGN_LEFT, rows[i].name);
            label(row, &lv_font_montserrat_14, TXT, 110, 3, kRowW - 118, LV_TEXT_ALIGN_RIGHT, rows[i].value.c_str());
        }
        // Live preview of the dice colour, in whichever look is chosen.
        auto* pv = lv_canvas_create(overlay_);
        lv_canvas_set_draw_buf(pv, preview_buf_);
        lv_obj_set_pos(pv, kW - 4 - kPreviewSize, 22);
        draw_preview(pv);
        return;
    }

    if (which == O::SaveName) {
        title("Save preset", "Enter save   Esc cancel");
        auto* field = box(overlay_, 8, 30, kW - 16, 30, lv_color_hex(0x1c1f24), true);
        lv_obj_set_style_border_color(field, TEAL, 0);
        lv_obj_set_style_border_width(field, 1, 0);
        lv_obj_set_style_radius(field, 4, 0);
        const std::string text = c_.name_text() + (c_.name_pristine() ? "" : "_");
        auto* t = label(field, &lv_font_montserrat_16, c_.name_pristine() ? MUTED : TXT, 8, 6, kW - 32,
                        LV_TEXT_ALIGN_LEFT, text.c_str());
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_CLIP);
        std::string dice_line = "Dice: " + c_.pool().formula();
        label(overlay_, &lv_font_montserrat_12, TXT, 8, 70, kW - 16, LV_TEXT_ALIGN_LEFT, dice_line.c_str());
        label(overlay_, &lv_font_montserrat_10, DIM, 8, 92, kW - 16, LV_TEXT_ALIGN_LEFT,
              c_.name_pristine() ? "Type a name (e.g. Longsword) or press Enter to keep this one."
                                 : "Same name replaces the old preset. Advantage isn't saved.");
        return;
    }

    if (which == O::Presets) {
        title("Presets", "Enter load   Bksp delete   Esc");
        const auto& items = c_.presets().items();
        if (!c_.hint().empty()) {  // e.g. a failed write: the main screen's hint line is hidden here
            label(overlay_, &lv_font_montserrat_10, RED, 8, kLegendY - 15, 300, LV_TEXT_ALIGN_LEFT, c_.hint().c_str());
        }
        if (items.empty()) {
            label(overlay_, &lv_font_montserrat_12, TXT, 8, 30, 304, LV_TEXT_ALIGN_LEFT, "No presets yet.");
            label(overlay_, &lv_font_montserrat_10, MUTED, 8, 50, 304, LV_TEXT_ALIGN_LEFT,
                  "Pick dice with 3-9, then press S to save them.");
            return;
        }
        constexpr int kRowH = 22, kRows = 5;
        const int n = static_cast<int>(items.size());
        const int sel = std::clamp(c_.preset_selection(), 0, n - 1);
        const int first = std::clamp(sel - kRows / 2, 0, std::max(0, n - kRows));
        for (int i = first; i < std::min(n, first + kRows); ++i) {
            const int y = 21 + (i - first) * kRowH;
            const bool on = i == sel;
            auto* row = box(overlay_, 4, y, kW - 8, kRowH - 2, on ? LIT_BG : BG, on);
            lv_obj_set_style_radius(row, 3, 0);
            auto* nm = label(row, &lv_font_montserrat_14, on ? TEAL : TXT, 6, 2, 160, LV_TEXT_ALIGN_LEFT,
                             items[i].name.c_str());
            lv_label_set_long_mode(nm, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_height(nm, 17);
            auto* f = label(row, &lv_font_montserrat_12, on ? TXT : MUTED, 170, 3, kW - 8 - 176,
                            LV_TEXT_ALIGN_RIGHT, items[i].formula().c_str());
            lv_label_set_long_mode(f, LV_LABEL_LONG_MODE_DOTS);
        }
        if (!c_.hint().empty()) return;
        const char* footer = c_.delete_armed() ? "Press Bksp again to delete" : "F / X to move";
        label(overlay_, &lv_font_montserrat_10, c_.delete_armed() ? RED : DIM, 8, kLegendY - 15, 200,
              LV_TEXT_ALIGN_LEFT, footer);
        return;
    }

    if (which == O::History) {
        title("History", "Tab / Esc to close");
        const auto& items = c_.history().items();
        if (items.empty()) {
            label(overlay_, &lv_font_montserrat_12, TXT, 8, 30, 300, LV_TEXT_ALIGN_LEFT, "No rolls yet.");
            return;
        }
        int y = 22;
        for (size_t i = 0; i < items.size() && y + 22 <= kLegendY - 1; ++i, y += 23) {
            const auto& r = items[i];
            const lv_color_t tc = r.any_nat20() ? GREEN : r.any_nat1() ? RED : TXT;
            label(overlay_, &lv_font_montserrat_16, tc, 8, y + 2, 40, LV_TEXT_ALIGN_RIGHT, std::to_string(r.total).c_str());
            std::string head = "#" + std::to_string(r.id) + "  " + r.pool.formula();
            if (r.pool.adv == dice::Advantage::Advantage) head += "  ADV";
            if (r.pool.adv == dice::Advantage::Disadvantage) head += "  DIS";
            auto* h = label(overlay_, &lv_font_montserrat_10, MUTED, 58, y, 256, LV_TEXT_ALIGN_LEFT, head.c_str());
            lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_DOTS);
            auto* b = label(overlay_, &lv_font_montserrat_10, TXT, 58, y + 11, 256, LV_TEXT_ALIGN_LEFT, r.breakdown().c_str());
            lv_label_set_long_mode(b, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_height(b, 12);
        }
        return;
    }

    // Entropy view
    const auto& res = c_.result();
    std::string t = res ? "Entropy for roll #" + std::to_string(res->id) : std::string("Entropy");
    title(t.c_str(), "E / Esc to close");
    std::string body;
    if (res) body = "Fed by: " + (res->sources.empty() ? std::string("clock only") : res->sources) + "\n\n";
    else body = "Roll once to see what fed it.\n\n";
    body += std::string("IMU: ") + (c_.has_imu() ? "BMI270 (shake adds motion noise)" : "none on this model") + "\n";
    body += "Samples -> BLAKE2s pool -> ChaCha20 -> unbiased dice.\nNo rand(), no /dev/urandom.";
    auto* l = label(overlay_, &lv_font_montserrat_12, TXT, 8, 24, 304, LV_TEXT_ALIGN_LEFT, body.c_str());
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
}

void DiceScreen::flash(bool good) {
    lv_obj_set_style_border_color(flash_, good ? GREEN : RED, 0);
    lv_obj_remove_flag(flash_, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, flash_);
    lv_anim_set_values(&anim, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_duration(&anim, 700);
    lv_anim_set_exec_cb(&anim, set_opa_cb);
    lv_anim_set_completed_cb(&anim, [](lv_anim_t* a) {
        lv_obj_add_flag(static_cast<lv_obj_t*>(a->var), LV_OBJ_FLAG_HIDDEN);
    });
    lv_anim_start(&anim);
}

}  // namespace view
