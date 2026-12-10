// Draws a 3D die into an LVGL canvas: flat-shaded faces through LVGL's triangle/line drawing, then
// the numbers painted onto each visible face with an exact affine map of real font glyphs.
// (LVGL's software renderer can rotate and scale images but not skew them, so the glyph mapping
// is done here.)
#pragma once

#include "lvgl.h"
#include "math3d.h"
#include "polyhedron.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace d3 {

struct Glyph {
    int w = 0, h = 0;
    std::vector<uint8_t> alpha;  // w*h coverage, tightly cropped to the ink
};

// Each number rendered once with a real font (6 and 9 underlined), kept as alpha bitmaps.
class GlyphAtlas {
public:
    void build(const lv_font_t* font, const std::vector<std::string>& labels);
    const Glyph* get(const std::string& label) const;

private:
    std::map<std::string, Glyph> glyphs_;
};

struct Look {
    V3 light = normalize(V3{-0.45f, 0.6f, 0.66f});  // toward the light, view space
    lv_color_t body_dark = lv_color_hex(0x063a30);
    lv_color_t body_light = lv_color_hex(0x7fd8b8);
    lv_color_t ink = lv_color_hex(0xf4f1e6);
    float number_size = 0.62f;   // largest glyph height, as a fraction of the face's inscribed diameter
    float number_margin = 0.2f;  // minimum gap from any glyph corner to a face edge, x inradius
};

// Draws `die` at orientation `q`, centred at (cx, cy) with radius `r` pixels, into `canvas`
// (an ARGB8888 lv_canvas). Faces are drawn through an LVGL layer; numbers are blended directly
// into the canvas buffer afterwards.
void draw_die(lv_obj_t* canvas, const Polyhedron& die, const Quat& q, float cx, float cy, float r,
              const Look& look, const GlyphAtlas& atlas);

struct DieDraw {
    const Polyhedron* die;
    Quat q;
    float cx, cy, r;
    const Look* look;
};

// Several dice in one go (one LVGL layer pass for all faces, then all numbers). Dice must not
// overlap on screen.
void draw_dice(lv_obj_t* canvas, const std::vector<DieDraw>& dice, const GlyphAtlas& atlas);

// Orientation that shows `value` as the result (see the comments in the implementation for the
// d4). `roll_deg` turns the whole die in the screen plane.
Quat rest_pose(const Polyhedron& die, int value, float tilt_deg, float yaw_deg, float roll_deg = 0);

// Index of the face pointing most toward the viewer.
int facing_face(const Polyhedron& die, const Quat& q);
// The value showing: the face toward the viewer, or for a d4 the corner pointing up.
int showing_value(const Polyhedron& die, const Quat& q);

}  // namespace d3
