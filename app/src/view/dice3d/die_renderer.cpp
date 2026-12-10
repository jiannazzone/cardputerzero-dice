#include "die_renderer.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace d3 {
namespace {

lv_color_t mix(lv_color_t a, lv_color_t b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return lv_color_make(uint8_t(a.red + (b.red - a.red) * t), uint8_t(a.green + (b.green - a.green) * t),
                         uint8_t(a.blue + (b.blue - a.blue) * t));
}

lv_point_precise_t project(V3 p, float cx, float cy, float r) {
    return {static_cast<lv_value_precise_t>(cx + p.x * r), static_cast<lv_value_precise_t>(cy - p.y * r)};
}

float sample(const Glyph& g, float u, float v) {  // bilinear coverage, 0 outside
    u -= 0.5f;
    v -= 0.5f;
    const int x0 = int(std::floor(u)), y0 = int(std::floor(v));
    const float fx = u - float(x0), fy = v - float(y0);
    auto at = [&](int x, int y) -> float {
        return (x < 0 || y < 0 || x >= g.w || y >= g.h) ? 0.f : float(g.alpha[size_t(y * g.w + x)]);
    };
    const float top = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * fx;
    const float bot = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * fx;
    return (top + (bot - top) * fy) / 255.f;
}

struct NumberFit {
    float k = 0;       // world units per glyph pixel
    float shift = 0;   // offset of the glyph centre along the face's "up", world units
};

// Largest size (up to the preferred one) and best shift along the reading direction that keep all
// four corners of the glyph's box at least `margin` inside every edge of the face. A triangle
// narrows toward the corner the number points at, so the best spot is a little below the centroid.
NumberFit fit_number(const Polyhedron& die, const Face& f, const Glyph& g, const Look& look) {
    const V3 right = normalize(cross(f.up, f.normal));
    std::vector<std::pair<float, float>> poly;  // face corners in (right, up) coordinates
    for (int v : f.verts) {
        const V3 d = die.verts[size_t(v)] - f.center;
        poly.push_back({dot(d, right), dot(d, f.up)});
    }
    const float margin = look.number_margin * f.inradius;
    const float k_pref = look.number_size * 2 * f.inradius / float(g.h);
    const float hw = g.w / 2.f, hh = g.h / 2.f;
    NumberFit best;
    for (int step = -20; step <= 8; ++step) {  // shift from -0.5 to +0.2 inradius
        const float shift = step * 0.025f * f.inradius;
        float k = k_pref;
        for (size_t e = 0; e < poly.size(); ++e) {
            const auto [x0, y0] = poly[e];
            const auto [x1, y1] = poly[(e + 1) % poly.size()];
            float nx = y1 - y0, ny = x0 - x1;  // edge normal, flipped to point outward
            const float len = std::sqrt(nx * nx + ny * ny);
            nx /= len;
            ny /= len;
            float dist = x0 * nx + y0 * ny;
            if (dist < 0) {
                nx = -nx;
                ny = -ny;
                dist = -dist;
            }
            const float room = dist - margin - shift * ny;  // centre offset is (0, shift)
            for (float sx : {-hw, hw})
                for (float sy : {-hh, hh}) {
                    const float reach = sx * nx + sy * ny;
                    if (reach > 0) k = std::min(k, room / reach);
                }
        }
        if (k > best.k + 1e-6f || (std::fabs(k - best.k) <= 1e-6f && std::fabs(shift) < std::fabs(best.shift))) {
            best.k = k;
            best.shift = shift;
        }
    }
    return best;
}

}  // namespace

void GlyphAtlas::build(const lv_font_t* font, const std::vector<std::string>& labels) {
    glyphs_.clear();
    const int line_h = lv_font_get_line_height(font);
    const int cw = line_h * 3, ch = line_h + 8;
    lv_draw_buf_t* buf = lv_draw_buf_create(uint32_t(cw), uint32_t(ch), LV_COLOR_FORMAT_ARGB8888, 0);
    lv_obj_t* canvas = lv_canvas_create(lv_layer_sys());
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_canvas_set_draw_buf(canvas, buf);
    for (const std::string& text : labels) {
        if (text.empty() || glyphs_.count(text)) continue;
        lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_TRANSP);
        lv_layer_t layer;
        lv_canvas_init_layer(canvas, &layer);
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.font = font;
        d.color = lv_color_white();
        d.text = text.c_str();
        d.text_local = 1;
        d.align = LV_TEXT_ALIGN_CENTER;
        lv_area_t area = {0, 2, cw - 1, 2 + line_h};
        lv_draw_label(&layer, &d, &area);
        if (text == "6" || text == "9") {  // underline, so 6 and 9 can't be confused upside down
            lv_point_t size;
            lv_text_get_size(&size, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            lv_draw_line_dsc_t l;
            lv_draw_line_dsc_init(&l);
            l.color = lv_color_white();
            l.width = std::max(2, line_h / 12);
            const float y = 2 + line_h * 0.86f + 2;
            l.p1 = {static_cast<lv_value_precise_t>(cw / 2.f - size.x * 0.42f), static_cast<lv_value_precise_t>(y)};
            l.p2 = {static_cast<lv_value_precise_t>(cw / 2.f + size.x * 0.42f), static_cast<lv_value_precise_t>(y)};
            lv_draw_line(&layer, &l);
        }
        lv_canvas_finish_layer(canvas, &layer);

        // Crop to the ink so the number centres on the face by its visible shape.
        const uint32_t stride = buf->header.stride;
        auto alpha_at = [&](int x, int y) { return buf->data[size_t(y) * stride + size_t(x) * 4 + 3]; };
        int x0 = cw, y0 = ch, x1 = -1, y1 = -1;
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x)
                if (alpha_at(x, y) > 8) {
                    x0 = std::min(x0, x);
                    y0 = std::min(y0, y);
                    x1 = std::max(x1, x);
                    y1 = std::max(y1, y);
                }
        if (x1 < 0) continue;
        Glyph& g = glyphs_[text];
        g.w = x1 - x0 + 3;  // 1 px transparent border keeps the bilinear edges soft
        g.h = y1 - y0 + 3;
        g.alpha.assign(size_t(g.w * g.h), 0);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) g.alpha[size_t((y - y0 + 1) * g.w + (x - x0 + 1))] = alpha_at(x, y);
    }
    lv_obj_delete(canvas);
    lv_draw_buf_destroy(buf);
}

const Glyph* GlyphAtlas::get(const std::string& label) const {
    const auto it = glyphs_.find(label);
    return it == glyphs_.end() ? nullptr : &it->second;
}

int facing_face(const Polyhedron& die, const Quat& q) {
    int best = 0;
    float best_z = -2;
    for (size_t i = 0; i < die.faces.size(); ++i) {
        const float z = q.rotate(die.faces[i].normal).z;
        if (z > best_z) {
            best_z = z;
            best = int(i);
        }
    }
    return best;
}

int showing_value(const Polyhedron& die, const Quat& q) {
    if (!die.corner_numbers) return die.faces[size_t(facing_face(die, q))].value;
    int best = 0;
    for (size_t i = 1; i < die.verts.size(); ++i)
        if (q.rotate(die.verts[i]).y > q.rotate(die.verts[size_t(best)]).y) best = int(i);
    return die.vertex_value[size_t(best)];
}

namespace {

// One die, one pass: with `layer` set, draw its faces into the LVGL layer; otherwise paint its
// numbers straight into `buf` (which must already hold the rendered faces).
void draw_pass(lv_layer_t* layer, lv_draw_buf_t* buf, const Polyhedron& die, const Quat& q, float cx, float cy,
               float r, const Look& look, const GlyphAtlas& atlas) {
    std::vector<V3> pv(die.verts.size());
    for (size_t i = 0; i < die.verts.size(); ++i) pv[i] = q.rotate(die.verts[i]);

    // 1. Faces: flat shading from one light, drawn through LVGL. Front faces of a convex solid
    //    never overlap, so no depth sorting is needed.
    if (layer) {
    for (const auto& f : die.faces) {
        const V3 n = q.rotate(f.normal);
        if (n.z <= 0.f) continue;
        const float lum = 0.22f + 0.78f * std::max(0.f, dot(n, look.light));
        const lv_color_t fill = mix(look.body_dark, look.body_light, lum);
        lv_draw_triangle_dsc_t t;
        lv_draw_triangle_dsc_init(&t);
        t.color = fill;
        t.opa = LV_OPA_COVER;
        const auto p0 = project(pv[size_t(f.verts[0])], cx, cy, r);
        for (size_t i = 1; i + 1 < f.verts.size(); ++i) {
            t.p[0] = p0;
            t.p[1] = project(pv[size_t(f.verts[i])], cx, cy, r);
            t.p[2] = project(pv[size_t(f.verts[i + 1])], cx, cy, r);
            lv_draw_triangle(layer, &t);
        }
        // Faces with more than three corners are drawn as a fan of triangles; their anti-aliased
        // shared edges leave a faint seam, so paint over each internal diagonal in the face colour.
        if (f.verts.size() > 3) {
            lv_draw_line_dsc_t seam;
            lv_draw_line_dsc_init(&seam);
            seam.color = fill;
            seam.width = 2;
            for (size_t i = 2; i + 1 < f.verts.size(); ++i) {
                seam.p1 = p0;
                seam.p2 = project(pv[size_t(f.verts[i])], cx, cy, r);
                lv_draw_line(layer, &seam);
            }
        }
        lv_draw_line_dsc_t e;  // edges: a slightly darker seam (also hides anti-aliasing gaps)
        lv_draw_line_dsc_init(&e);
        e.color = mix(look.body_dark, fill, 0.55f);
        e.width = 1;
        for (size_t i = 0; i < f.verts.size(); ++i) {
            e.p1 = project(pv[size_t(f.verts[i])], cx, cy, r);
            e.p2 = project(pv[size_t(f.verts[(i + 1) % f.verts.size()])], cx, cy, r);
            lv_draw_line(layer, &e);
        }
    }
    return;
    }

    // 2. Numbers: map each glyph onto its face plane exactly (orthographic view of a plane is an
    //    affine map), inverse-map every covered pixel, and blend with 4x supersampling.
    const int bw = int(buf->header.w), bh = int(buf->header.h);
    const uint32_t stride = buf->header.stride;

    // Paint glyph `g` centred on model point `center`, reading along model direction `up` on the
    // plane with model normal `normal`, `height` model units tall.
    auto paint = [&](const Glyph& g, V3 center, V3 up_m, V3 normal_m, float height) {
        const V3 n = q.rotate(normal_m);
        const V3 right = q.rotate(normalize(cross(up_m, normal_m)));
        const V3 up = q.rotate(up_m);
        const V3 c = q.rotate(center);
        const float k = r * height / float(g.h);           // screen px per glyph px
        const float ax = right.x * k, ay = -right.y * k;  // d(screen)/d(glyph x)
        const float bx = -up.x * k, by = up.y * k;        // d(screen)/d(glyph y), glyph y runs down
        const float det = ax * by - ay * bx;
        if (std::fabs(det) < 1e-4f) return;
        const float sx = cx + c.x * r, sy = cy - c.y * r;
        const float hw = g.w / 2.f, hh = g.h / 2.f;
        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        for (float u : {-hw, hw})
            for (float v : {-hh, hh}) {
                const float x = sx + ax * u + bx * v, y = sy + ay * u + by * v;
                minx = std::min(minx, x), maxx = std::max(maxx, x);
                miny = std::min(miny, y), maxy = std::max(maxy, y);
            }
        const float lum = 0.22f + 0.78f * std::max(0.f, dot(n, look.light));
        const lv_color_t ink = mix(look.body_dark, look.ink, 0.55f + 0.45f * lum);
        const float fade = std::clamp((n.z - 0.15f) / 0.25f, 0.f, 1.f);  // numbers fade at grazing angles
        const int px0 = std::max(0, int(minx)), px1 = std::min(bw - 1, int(maxx) + 1);
        const int py0 = std::max(0, int(miny)), py1 = std::min(bh - 1, int(maxy) + 1);
        for (int py = py0; py <= py1; ++py) {
            auto* row = reinterpret_cast<lv_color32_t*>(buf->data + size_t(py) * stride);
            for (int px = px0; px <= px1; ++px) {
                float cov = 0;
                for (float ox : {0.25f, 0.75f})
                    for (float oy : {0.25f, 0.75f}) {
                        const float dx = px + ox - sx, dy = py + oy - sy;
                        cov += sample(g, (by * dx - bx * dy) / det + hw, (-ay * dx + ax * dy) / det + hh);
                    }
                const float a = cov / 4 * fade;
                if (a <= 0.002f) continue;
                lv_color32_t& d = row[px];
                d.red = uint8_t(d.red + (ink.red - d.red) * a);
                d.green = uint8_t(d.green + (ink.green - d.green) * a);
                d.blue = uint8_t(d.blue + (ink.blue - d.blue) * a);
            }
        }
    };

    if (die.corner_numbers) {
        // d4: every face shows the number of each of its corners, near that corner, pointing at it.
        for (const auto& f : die.faces) {
            if (q.rotate(f.normal).z <= 0.15f) continue;
            for (int vi : f.verts) {
                const Glyph* g = atlas.get(die.vertex_label[size_t(vi)]);
                if (!g) continue;
                const V3 toward = die.verts[size_t(vi)] - f.center;
                paint(*g, f.center + toward * 0.5f, normalize(toward), f.normal,
                      look.number_size * 0.95f * f.inradius);
            }
        }
        return;
    }

    // All numbers share one printed height, like a real die: the tallest that fits on every face.
    float height = 1e9f;
    for (const auto& f : die.faces)
        if (const Glyph* g = atlas.get(f.label)) height = std::min(height, fit_number(die, f, *g, look).k * float(g->h));
    for (const auto& f : die.faces) {
        if (q.rotate(f.normal).z <= 0.15f) continue;  // skip faces seen nearly edge-on
        const Glyph* g = atlas.get(f.label);
        if (!g) continue;
        const NumberFit fit = fit_number(die, f, *g, look);
        if (fit.k <= 0) continue;
        paint(*g, f.center + f.up * fit.shift, f.up, f.normal, height);
    }
}

}  // namespace

void draw_dice(lv_obj_t* canvas, const std::vector<DieDraw>& dice, const GlyphAtlas& atlas) {
    if (dice.empty()) return;
    lv_layer_t layer;  // all faces in one LVGL pass, then all numbers
    lv_canvas_init_layer(canvas, &layer);
    for (const auto& d : dice) draw_pass(&layer, nullptr, *d.die, d.q, d.cx, d.cy, d.r, *d.look, atlas);
    lv_canvas_finish_layer(canvas, &layer);
    lv_draw_buf_t* buf = lv_canvas_get_draw_buf(canvas);
    for (const auto& d : dice) draw_pass(nullptr, buf, *d.die, d.q, d.cx, d.cy, d.r, *d.look, atlas);
}

void draw_die(lv_obj_t* canvas, const Polyhedron& die, const Quat& q, float cx, float cy, float r,
              const Look& look, const GlyphAtlas& atlas) {
    draw_dice(canvas, {DieDraw{&die, q, cx, cy, r, &look}}, atlas);
}

Quat rest_pose(const Polyhedron& d, int value, float tilt_deg, float yaw_deg, float roll_deg) {
    const float deg = float(M_PI) / 180.f;
    const V3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
    const Quat qr = Quat::axis_angle(Z, roll_deg * deg);
    if (d.corner_numbers) {
        // d4: the result corner straight up, one face square to the viewer, turned 30 deg so two
        // faces show (straight-on it looks flat), seen from above.
        const int vi = std::max(0, d.vertex_with(value));
        const Quat qa = Quat::from_to(normalize(d.verts[size_t(vi)]), Y);
        float best_z = -2;
        V3 front{0, 0, 1};
        for (const auto& f : d.faces)
            if (std::find(f.verts.begin(), f.verts.end(), vi) != f.verts.end()) {
                const V3 n = qa.rotate(f.normal);
                if (n.z > best_z) {
                    best_z = n.z;
                    front = n;
                }
            }
        const Quat qb = Quat::axis_angle(Y, -std::atan2(front.x, front.z));
        const Quat qt = Quat::axis_angle(X, tilt_deg * deg);
        const Quat qy = Quat::axis_angle(Y, (30 + yaw_deg) * deg);
        return qr * qy * qt * qb * qa;
    }
    // Result face toward the viewer with its number upright, tipped back and turned a little so it
    // reads as a solid.
    const int face = std::max(0, d.face_with(value));
    const auto& f = d.faces[size_t(face)];
    const Quat qa = Quat::from_to(f.normal, Z);
    const V3 up = qa.rotate(f.up);
    const Quat qb = Quat::axis_angle(Z, std::atan2(up.x, up.y));
    const Quat qt = Quat::axis_angle(X, -tilt_deg * deg);
    const Quat qy = Quat::axis_angle(Y, yaw_deg * deg);
    return qr * qy * qt * qb * qa;
}

}  // namespace d3
