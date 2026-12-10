// Minimal 3D math for the dice renderer: vectors and unit quaternions.
// Screen convention: x right, y up, z toward the viewer (orthographic projection).
#pragma once

#include <cmath>

namespace d3 {

struct V3 {
    float x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline V3 operator-(V3 a) { return {-a.x, -a.y, -a.z}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a) {
    const float l = length(a);
    return l > 0 ? a * (1.f / l) : a;
}

struct Quat {
    float w = 1, x = 0, y = 0, z = 0;

    static Quat axis_angle(V3 axis, float radians) {
        axis = normalize(axis);
        const float s = std::sin(radians / 2);
        return {std::cos(radians / 2), axis.x * s, axis.y * s, axis.z * s};
    }
    // Shortest rotation taking unit vector a onto unit vector b.
    static Quat from_to(V3 a, V3 b) {
        const float c = dot(a, b);
        if (c < -0.9999f) {  // opposite: any perpendicular axis
            V3 axis = cross(a, {1, 0, 0});
            if (length(axis) < 1e-3f) axis = cross(a, {0, 1, 0});
            return axis_angle(axis, float(M_PI));
        }
        const V3 v = cross(a, b);
        return Quat{1 + c, v.x, v.y, v.z}.normalized();
    }
    Quat normalized() const {
        const float l = std::sqrt(w * w + x * x + y * y + z * z);
        return {w / l, x / l, y / l, z / l};
    }
    Quat operator*(const Quat& b) const {  // apply b first, then this
        return {w * b.w - x * b.x - y * b.y - z * b.z, w * b.x + x * b.w + y * b.z - z * b.y,
                w * b.y - x * b.z + y * b.w + z * b.x, w * b.z + x * b.y - y * b.x + z * b.w};
    }
    V3 rotate(V3 v) const {
        const V3 q{x, y, z};
        const V3 t = cross(q, v) * 2.f;
        return v + t * w + cross(q, t);
    }
};

inline Quat slerp(Quat a, Quat b, float t) {
    float c = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (c < 0) {  // take the short way round
        b = {-b.w, -b.x, -b.y, -b.z};
        c = -c;
    }
    if (c > 0.9995f) {
        return Quat{a.w + (b.w - a.w) * t, a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}
            .normalized();
    }
    const float th = std::acos(c), s = std::sin(th);
    const float wa = std::sin((1 - t) * th) / s, wb = std::sin(t * th) / s;
    return {a.w * wa + b.w * wb, a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb};
}

}  // namespace d3
