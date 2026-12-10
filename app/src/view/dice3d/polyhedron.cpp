#include "polyhedron.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <set>

namespace d3 {
namespace {

const float kPhi = (1 + std::sqrt(5.f)) / 2;

// Faces of a convex point set: every plane through three points with all others on one side.
std::vector<Face> hull(const std::vector<V3>& v) {
    std::vector<Face> faces;
    std::set<std::vector<int>> seen;
    const float eps = 1e-4f;
    const int n = static_cast<int>(v.size());
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            for (int k = j + 1; k < n; ++k) {
                V3 nrm = cross(v[j] - v[i], v[k] - v[i]);
                if (length(nrm) < eps) continue;
                nrm = normalize(nrm);
                float d = dot(nrm, v[i]);
                int pos = 0, neg = 0;
                for (const auto& p : v) {
                    const float s = dot(nrm, p) - d;
                    if (s > eps) ++pos;
                    else if (s < -eps) ++neg;
                }
                if (pos && neg) continue;
                if (pos) {
                    nrm = -nrm;
                    d = -d;
                }
                std::vector<int> idx;
                for (int q = 0; q < n; ++q)
                    if (std::fabs(dot(nrm, v[q]) - d) < eps) idx.push_back(q);
                if (!seen.insert(idx).second) continue;
                Face f;
                for (int q : idx) f.center = f.center + v[q];
                f.center = f.center * (1.f / float(idx.size()));
                f.normal = nrm;
                const V3 a = normalize(v[idx[0]] - f.center), b = cross(nrm, a);
                std::sort(idx.begin(), idx.end(), [&](int p, int q) {
                    const V3 dp = v[p] - f.center, dq = v[q] - f.center;
                    return std::atan2(dot(dp, b), dot(dp, a)) < std::atan2(dot(dq, b), dot(dq, a));
                });
                f.verts = idx;
                f.inradius = std::numeric_limits<float>::max();
                for (size_t e = 0; e < idx.size(); ++e) {
                    const V3 p = v[idx[e]], q = v[idx[(e + 1) % idx.size()]];
                    const V3 edge = normalize(q - p);
                    const V3 to_c = f.center - p;
                    f.inradius = std::min(f.inradius, length(to_c - edge * dot(to_c, edge)));
                }
                faces.push_back(f);
            }
    for (size_t i = 0; i < faces.size(); ++i) {  // parallel face if there is one, else the most opposite
        float best = 2;
        for (size_t j = 0; j < faces.size(); ++j) {
            const float d = dot(faces[i].normal, faces[j].normal);
            if (j != i && d < best) {
                best = d;
                faces[i].opposite = int(j);
            }
        }
    }
    return faces;
}

Polyhedron solid(Kind kind, std::vector<V3> v) {
    float r = 0;
    for (const auto& p : v) r = std::max(r, length(p));
    for (auto& p : v) p = p * (1.f / r);
    Polyhedron p;
    p.kind = kind;
    p.verts = v;
    p.faces = hull(v);
    return p;
}

bool adjacent(const Face& a, const Face& b) {
    int shared = 0;
    for (int x : a.verts)
        for (int y : b.verts) shared += x == y;
    return shared == 2;
}

// Reference direction projected into a face's plane (model "up", or +z if the face is level).
V3 face_ref(const Face& f) {
    V3 ref = V3{0, 1, 0} - f.normal * dot(f.normal, V3{0, 1, 0});
    if (length(ref) < 0.2f) ref = V3{0, 0, 1} - f.normal * dot(f.normal, V3{0, 0, 1});
    return normalize(ref);
}

void up_to_vertex(Polyhedron& p) {  // triangles and pentagons: numbers point at a corner
    for (auto& f : p.faces) {
        const V3 ref = face_ref(f);
        float best = -2;
        for (int v : f.verts) {
            const V3 dir = normalize(p.verts[size_t(v)] - f.center);
            if (dot(dir, ref) > best) {
                best = dot(dir, ref);
                f.up = dir;
            }
        }
    }
}

void up_to_edge(Polyhedron& p) {  // squares: numbers sit square to an edge
    for (auto& f : p.faces) {
        const V3 ref = face_ref(f);
        float best = -2;
        for (size_t e = 0; e < f.verts.size(); ++e) {
            const V3 mid = (p.verts[size_t(f.verts[e])] + p.verts[size_t(f.verts[(e + 1) % f.verts.size()])]) * 0.5f;
            const V3 dir = normalize(mid - f.center);
            if (dot(dir, ref) > best) {
                best = dot(dir, ref);
                f.up = dir;
            }
        }
    }
}

void up_to_pole(Polyhedron& p) {  // d10 kites: numbers point at the pole the kite comes from
    for (auto& f : p.faces) {
        int pole = f.verts[0];
        for (int v : f.verts)
            if (std::fabs(p.verts[size_t(v)].y) > std::fabs(p.verts[size_t(pole)].y)) pole = v;
        f.up = normalize(p.verts[size_t(pole)] - f.center);
    }
}

// Try every way to put the number pairs on the free opposite-face pairs (all orders and both
// orientations); keep the one whose corner sums are most even. `accept` can veto layouts.
void balance(Polyhedron& p, const std::vector<std::array<int, 2>>& pairs,
             const std::function<bool(const Polyhedron&)>& accept = nullptr) {
    std::vector<int> reps;
    for (size_t i = 0; i < p.faces.size(); ++i) {
        const auto& f = p.faces[i];
        if (f.value == 0 && p.faces[size_t(f.opposite)].value == 0 && f.opposite > int(i)) reps.push_back(int(i));
    }
    std::vector<std::vector<int>> vertex_faces(p.verts.size());
    for (size_t i = 0; i < p.faces.size(); ++i)
        for (int v : p.faces[i].verts) vertex_faces[size_t(v)].push_back(int(i));
    std::vector<int> order(pairs.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    float best = std::numeric_limits<float>::max();
    std::vector<int> best_values;
    const int n = int(reps.size());
    do {
        for (int flips = 0; flips < (1 << n); ++flips) {
            for (int k = 0; k < n; ++k) {
                const auto& pr = pairs[size_t(order[size_t(k)])];
                const bool flip = flips >> k & 1;
                p.faces[size_t(reps[size_t(k)])].value = pr[flip];
                p.faces[size_t(p.faces[size_t(reps[size_t(k)])].opposite)].value = pr[!flip];
            }
            if (accept && !accept(p)) continue;
            float mean = 0;
            std::vector<float> sums;
            for (const auto& vf : vertex_faces) {
                float s = 0;
                for (int fi : vf) s += float(p.faces[size_t(fi)].value);
                sums.push_back(s);
                mean += s;
            }
            mean /= float(sums.size());
            float cost = 0;
            for (float s : sums) cost += (s - mean) * (s - mean);
            if (cost < best - 1e-3f) {
                best = cost;
                best_values.clear();
                for (const auto& f : p.faces) best_values.push_back(f.value);
            }
        }
    } while (std::next_permutation(order.begin(), order.end()));
    for (size_t i = 0; i < p.faces.size(); ++i) p.faces[i].value = best_values[i];
}

void label_faces(Polyhedron& p, int scale = 1, int width = 1) {
    for (auto& f : p.faces) {
        std::string s = std::to_string(f.value * scale);
        while (int(s.size()) < width) s = "0" + s;
        f.label = s;
    }
}

Polyhedron make_d4() {
    Polyhedron p = solid(Kind::D4, {{1, 1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, 1}});
    p.corner_numbers = true;
    for (int i = 0; i < 4; ++i) {
        p.vertex_value.push_back(i + 1);
        p.vertex_label.push_back(std::to_string(i + 1));
    }
    for (auto& f : p.faces) f.value = -1;  // faces carry no number of their own
    p.rest_tilt_deg = 28;
    p.min_value = 1;
    p.max_value = 4;
    return p;
}

Polyhedron make_d6() {
    std::vector<V3> v;
    for (float x : {-1.f, 1.f})
        for (float y : {-1.f, 1.f})
            for (float z : {-1.f, 1.f}) v.push_back({x, y, z});
    Polyhedron p = solid(Kind::D6, v);
    // Western convention: 1, 2 and 3 go counter-clockwise around the corner they share.
    balance(p, {{{1, 6}}, {{2, 5}}, {{3, 4}}}, [](const Polyhedron& d) {
        const Face *a = nullptr, *b = nullptr, *c = nullptr;
        for (const auto& f : d.faces) {
            if (f.value == 1) a = &f;
            if (f.value == 2) b = &f;
            if (f.value == 3) c = &f;
        }
        const V3 corner = normalize(a->normal + b->normal + c->normal);
        return dot(cross(a->normal, b->normal), corner) > 0;
    });
    label_faces(p);
    up_to_edge(p);
    p.rest_tilt_deg = 22;
    p.max_value = 6;
    return p;
}

Polyhedron make_d8() {
    Polyhedron p = solid(Kind::D8, {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}});
    balance(p, {{{1, 8}}, {{2, 7}}, {{3, 6}}, {{4, 5}}});
    label_faces(p);
    up_to_vertex(p);
    p.rest_tilt_deg = 18;
    p.max_value = 8;
    return p;
}

// Pentagonal trapezohedron, axis along y. Ring corners alternate slightly above and below the
// equator; the pole height is what makes every kite flat.
Polyhedron make_trapezohedron(Kind kind) {
    const float z0 = 0.13f;
    const float h = z0 * (1 + std::cos(float(M_PI) / 5)) / (1 - std::cos(float(M_PI) / 5));
    std::vector<V3> v = {{0, h, 0}, {0, -h, 0}};
    for (int i = 0; i < 10; ++i) {
        const float a = float(i) * float(M_PI) / 5;
        v.push_back({std::cos(a), i % 2 ? -z0 : z0, std::sin(a)});
    }
    Polyhedron p = solid(kind, v);
    // Evens round the top pole, odds round the bottom; opposite faces sum to 9.
    std::vector<int> top;
    for (size_t i = 0; i < p.faces.size(); ++i)
        if (p.faces[i].normal.y > 0) top.push_back(int(i));
    std::sort(top.begin(), top.end(), [&](int a, int b) {
        return std::atan2(p.faces[size_t(a)].center.z, p.faces[size_t(a)].center.x) <
               std::atan2(p.faces[size_t(b)].center.z, p.faces[size_t(b)].center.x);
    });
    const int ring[5] = {0, 6, 2, 8, 4};
    for (size_t i = 0; i < top.size() && i < 5; ++i) {
        p.faces[size_t(top[i])].value = ring[i];
        p.faces[size_t(p.faces[size_t(top[i])].opposite)].value = 9 - ring[i];
    }
    up_to_pole(p);
    p.rest_tilt_deg = 14;
    p.min_value = 0;
    if (kind == Kind::D100) {
        for (auto& f : p.faces) f.value *= 10;
        label_faces(p, 1, 2);  // 00, 10 ... 90
        p.max_value = 90;
        p.value_step = 10;
    } else {
        label_faces(p);
        p.max_value = 9;
    }
    return p;
}

Polyhedron make_d12() {
    std::vector<V3> v;
    for (float x : {-1.f, 1.f})
        for (float y : {-1.f, 1.f})
            for (float z : {-1.f, 1.f}) v.push_back({x, y, z});
    const float a = 1 / kPhi, b = kPhi;
    for (float s : {-1.f, 1.f})
        for (float t : {-1.f, 1.f}) {
            v.push_back({0, s * a, t * b});
            v.push_back({s * a, t * b, 0});
            v.push_back({s * b, 0, t * a});
        }
    Polyhedron p = solid(Kind::D12, v);
    balance(p, {{{1, 12}}, {{2, 11}}, {{3, 10}}, {{4, 9}}, {{5, 8}}, {{6, 7}}});
    label_faces(p);
    up_to_vertex(p);
    p.rest_tilt_deg = 18;
    p.max_value = 12;
    return p;
}

Polyhedron make_d20() {
    std::vector<V3> v;
    for (float s : {-1.f, 1.f})
        for (float t : {-1.f, 1.f}) {
            v.push_back({0, s, t * kPhi});
            v.push_back({s, t * kPhi, 0});
            v.push_back({s * kPhi, 0, t});
        }
    Polyhedron p = solid(Kind::D20, v);
    auto& f = p.faces;
    // 20 on the face pointing most "up", 1 opposite; 2, 8, 14 around the 20 (19, 13, 7 opposite).
    int top = 0;
    for (size_t i = 1; i < f.size(); ++i)
        if (f[i].normal.y > f[size_t(top)].normal.y) top = int(i);
    f[size_t(top)].value = 20;
    f[size_t(f[size_t(top)].opposite)].value = 1;
    std::vector<int> ring;
    for (size_t i = 0; i < f.size(); ++i)
        if (int(i) != top && adjacent(f[size_t(top)], f[i])) ring.push_back(int(i));
    const V3 a = normalize(f[size_t(ring[0])].center - f[size_t(top)].center), b = cross(f[size_t(top)].normal, a);
    std::sort(ring.begin(), ring.end(), [&](int x, int y) {
        const V3 dx = f[size_t(x)].center - f[size_t(top)].center, dy = f[size_t(y)].center - f[size_t(top)].center;
        return std::atan2(dot(dx, b), dot(dx, a)) < std::atan2(dot(dy, b), dot(dy, a));
    });
    const int around[3] = {2, 8, 14};
    for (int i = 0; i < 3; ++i) {
        f[size_t(ring[size_t(i)])].value = around[i];
        f[size_t(f[size_t(ring[size_t(i)])].opposite)].value = 21 - around[i];
    }
    balance(p, {{{3, 18}}, {{4, 17}}, {{5, 16}}, {{6, 15}}, {{9, 12}}, {{10, 11}}});
    label_faces(p);
    up_to_vertex(p);
    p.rest_tilt_deg = 12;
    p.max_value = 20;
    return p;
}

}  // namespace

int Polyhedron::face_with(int value) const {
    for (size_t i = 0; i < faces.size(); ++i)
        if (faces[i].value == value) return int(i);
    return -1;
}

int Polyhedron::vertex_with(int value) const {
    for (size_t i = 0; i < vertex_value.size(); ++i)
        if (vertex_value[i] == value) return int(i);
    return -1;
}

Polyhedron make_die(Kind kind) {
    switch (kind) {
        case Kind::D4: return make_d4();
        case Kind::D6: return make_d6();
        case Kind::D8: return make_d8();
        case Kind::D10: return make_trapezohedron(Kind::D10);
        case Kind::D12: return make_d12();
        case Kind::D20: return make_d20();
        case Kind::D100: return make_trapezohedron(Kind::D100);
    }
    return make_d20();
}

}  // namespace d3
