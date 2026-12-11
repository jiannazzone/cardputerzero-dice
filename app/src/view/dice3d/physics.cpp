#include "physics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace d3 {
namespace {

constexpr float kInvMass = 1.f;
constexpr float kInvInertia = 1.f / 0.24f;  // roughly a solid of radius 1 (isotropic is close enough)
constexpr int kIterations = 10;
constexpr int kMaxNudges = 4;  // then it slumps flat where it is (rare: boxed in by other dice)

struct Plane {
    V3 n;     // inward
    float c;  // inside where dot(n, x) + c >= 0
};

// Floor, ceiling and the four walls.
std::array<Plane, 6> box_planes(const Box& box) {
    return {{{{0, 0, 1}, 0},
             {{0, 0, -1}, box.ceiling},
             {{1, 0, 0}, box.half_w},
             {{-1, 0, 0}, box.half_w},
             {{0, 1, 0}, box.half_d},
             {{0, -1, 0}, box.half_d}}};
}

struct Contact {
    V3 r, n, t1, t2;
    float jn = 0, j1 = 0, j2 = 0, bounce = 0;
};

Quat integrate(Quat q, V3 w, float dt) {
    const Quat dq = Quat{0, w.x, w.y, w.z} * q;
    const float h = 0.5f * dt;
    return Quat{q.w + dq.w * h, q.x + dq.x * h, q.y + dq.y * h, q.z + dq.z * h}.normalized();
}

// Rotation matrix (columns are the images of x, y, z) to a unit quaternion.
Quat from_matrix(const float m[3][3]) {
    const float tr = m[0][0] + m[1][1] + m[2][2];
    Quat q;
    if (tr > 0) {
        const float s = std::sqrt(tr + 1.f) * 2;
        q = {0.25f * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const float s = std::sqrt(1.f + m[0][0] - m[1][1] - m[2][2]) * 2;
        q = {(m[2][1] - m[1][2]) / s, 0.25f * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
    } else if (m[1][1] > m[2][2]) {
        const float s = std::sqrt(1.f + m[1][1] - m[0][0] - m[2][2]) * 2;
        q = {(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25f * s, (m[1][2] + m[2][1]) / s};
    } else {
        const float s = std::sqrt(1.f + m[2][2] - m[0][0] - m[1][1]) * 2;
        q = {(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25f * s};
    }
    return q.normalized();
}

// Orthonormal frame from a main direction and a second, non-parallel one.
void frame(V3 a, V3 b, V3 out[3]) {
    out[0] = normalize(a);
    out[1] = normalize(b - out[0] * dot(b, out[0]));
    out[2] = cross(out[0], out[1]);
}

// The rotation taking frame f onto frame g (both orthonormal, right-handed): sum of g_i f_i^T.
Quat between(const V3 f[3], const V3 g[3]) {
    float m[3][3] = {};
    for (int i = 0; i < 3; ++i) {
        const float gi[3] = {g[i].x, g[i].y, g[i].z}, fi[3] = {f[i].x, f[i].y, f[i].z};
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) m[r][c] += gi[r] * fi[c];
    }
    return from_matrix(m);
}

bool maps_onto_itself(const Polyhedron& die, const Quat& r) {
    for (const V3& v : die.verts) {
        const V3 w = r.rotate(v);
        bool hit = false;
        for (const V3& u : die.verts)
            if (length(w - u) < 1e-3f) {
                hit = true;
                break;
            }
        if (!hit) return false;
    }
    return true;
}

}  // namespace

void World::keep_in_box(Body& b) const {
    const auto planes = box_planes(box);
    for (const Plane& pl : planes) {
        float deepest = 0;
        for (const V3& corner : b.shape->verts) deepest = std::min(deepest, dot(pl.n, b.p + b.q.rotate(corner)) + pl.c);
        if (deepest < 0) b.p = b.p + pl.n * -deepest;
    }
}

void World::step_body(Body& b, int index, float dt) {
    if (b.asleep) return;
    b.v = b.v + (V3{0, 0, -params.gravity} + tray_accel) * dt;

    const auto planes = box_planes(box);
    Contact cs[32];
    int n = 0, floor_contacts = 0;
    float hardest = 0;
    for (const V3& corner : b.shape->verts) {
        const V3 x = b.p + b.q.rotate(corner);
        for (int pi = 0; pi < 6 && n < 32; ++pi) {
            const Plane& pl = planes[pi];
            if (dot(pl.n, x) + pl.c >= 0.01f) continue;
            Contact& c = cs[n++];
            c.r = x - b.p;
            c.n = pl.n;
            c.t1 = normalize(cross(pl.n, std::fabs(pl.n.x) < 0.9f ? V3{1, 0, 0} : V3{0, 1, 0}));
            c.t2 = cross(pl.n, c.t1);
            const float vn = dot(b.v + cross(b.w, c.r), pl.n);
            c.bounce = vn < -1.f ? -params.restitution * vn : 0.f;
            hardest = std::max(hardest, -vn);
            if (pi == 0) ++floor_contacts;
        }
    }
    if (hardest > 1.5f && time_s - b.last_impact_s > 0.06f) {
        impacts.push_back({time_s, index, hardest});
        b.last_impact_s = time_s;
    }

    auto apply = [&](V3 r, V3 impulse) {
        b.v = b.v + impulse * kInvMass;
        b.w = b.w + cross(r, impulse) * kInvInertia;
    };
    for (int it = 0; it < kIterations; ++it) {
        for (int i = 0; i < n; ++i) {
            Contact& c = cs[i];
            // Normal: no closing speed (or bounce back), and never pull.
            V3 vel = b.v + cross(b.w, c.r);
            const V3 rn = cross(c.r, c.n);
            const float kn = kInvMass + kInvInertia * dot(rn, rn);
            const float jn = std::max(c.jn + (c.bounce - dot(vel, c.n)) / kn, 0.f);
            apply(c.r, c.n * (jn - c.jn));
            c.jn = jn;
            // Friction: stop sliding, within mu times the normal impulse.
            vel = b.v + cross(b.w, c.r);
            const V3 r1 = cross(c.r, c.t1), r2 = cross(c.r, c.t2);
            float j1 = c.j1 - dot(vel, c.t1) / (kInvMass + kInvInertia * dot(r1, r1));
            float j2 = c.j2 - dot(vel, c.t2) / (kInvMass + kInvInertia * dot(r2, r2));
            const float mag = std::sqrt(j1 * j1 + j2 * j2), lim = params.friction * c.jn;
            if (mag > lim && mag > 0) {
                j1 *= lim / mag;
                j2 *= lim / mag;
            }
            apply(c.r, c.t1 * (j1 - c.j1) + c.t2 * (j2 - c.j2));
            c.j1 = j1;
            c.j2 = j2;
        }
    }

    b.v = b.v * std::max(0.f, 1 - params.air_damping * dt);
    if (floor_contacts) b.w = b.w * std::max(0.f, 1 - params.spin_damping * dt);
    if (floor_contacts >= 3) b.w.z *= std::max(0.f, 1 - 5.f * dt);  // a die lying flat stops twirling
    b.p = b.p + b.v * dt;
    b.q = integrate(b.q, b.w, dt);

    keep_in_box(b);

    // Asleep once it has lain still on a face, on the floor, for a moment. Still but not flat (on
    // an edge, cocked against a wall or another die, or sitting on another die), it gets a hop that
    // tips it toward the face it is nearest to lying on and moves it away from the dice it leans on;
    // after kMaxNudges (or once the throw runs long) it slumps flat onto that face where it is. It
    // never sleeps cocked. "Still" is looser after 2.5 s, and keeps loosening for a die wedged
    // against another: it keeps getting small contact kicks, which mustn't keep it (and the roll)
    // going.
    // Only a die touching other dice gets ever looser; one sliding free at most twice as loose.
    const float late = std::max(0.f, time_s - 2.5f);
    const float tired = 1 + (length(b.dice_push) > 0 ? late : std::min(late, 1.f));
    if (length(b.v) > 0.25f * tired || length(b.w) > 0.5f * tired) {
        b.still_s = 0;
        return;
    }
    b.still_s += dt;
    if (time_s > 4.5f) b.nudges = std::max(b.nudges, kMaxNudges);  // running long: no more hops, slump
    const bool flat = floor_contacts >= 3;
    V3 down;  // the face pointing most toward the floor
    float lowest = 2;
    for (const auto& f : b.shape->faces) {
        const V3 n = b.q.rotate(f.normal);
        if (n.z < lowest) {
            lowest = n.z;
            down = n;
        }
    }
    const bool level = lowest < -0.9986f;  // within 3 degrees: flat on the floor or on another die
    const V3 tip = cross(down, V3{0, 0, -1});
    if (flat || level) b.leaning = false;
    if ((flat || (b.nudges >= kMaxNudges && level)) && b.still_s > 0.2f) {
        b.asleep = true;
        b.leaning = false;
        b.v = b.w = V3{};
    } else if (b.nudges >= kMaxNudges && !level) {
        // Boxed in and still leaning after every nudge: let it slump flat onto that face.
        const float angle = std::acos(std::clamp(-lowest, -1.f, 1.f));
        if (length(tip) > 1e-4f) b.q = (Quat::axis_angle(normalize(tip), std::min(angle, 2.5f * dt)) * b.q).normalized();
        b.v = V3{0, 0, std::min(b.v.z, 0.f)};
        b.w = V3{};
    } else if (!flat && b.still_s > 0.3f) {
        const V3 in = normalize(V3{-b.p.x, -b.p.y * 2, 0});  // toward the middle of the box
        V3 away{b.dice_push.x, b.dice_push.y, 0};
        away = length(away) > 0.1f ? normalize(away) + in * 0.7f : in;
        const float push = 1.5f + 0.5f * float(b.nudges);
        b.v = b.v + normalize(away) * push + V3{0, 0, 3.f};
        if (length(tip) > 1e-3f) b.w = b.w + normalize(tip) * (5.f + float(b.nudges));
        ++b.nudges;
        b.leaning = true;
        b.still_s = 0;
    }
}

namespace {

// A die's shape for dice-on-dice contacts: its face planes, and the points tested against the other
// die (its corners plus points along every edge, so edge-on-edge hits are caught too).
struct Hull {
    std::vector<V3> points;                    // corners first, then points along the edges
    std::vector<std::pair<V3, float>> planes;  // outward normal, offset: inside where dot(n, x) < d
    std::vector<std::pair<int, int>> edges;    // corner indices
    std::vector<V3> edge_dirs;                 // unit, one per set of parallel edges
};

const Hull& hull_for(const Polyhedron* die) {
    // By kind, which fixes the shape (not by address: a Polyhedron may be rebuilt elsewhere). A map,
    // so references stay valid as it grows.
    static std::map<Kind, Hull> cache;
    if (auto it = cache.find(die->kind); it != cache.end()) return it->second;
    Hull h;
    h.points = die->verts;
    std::vector<std::pair<int, int>> edges;
    for (const auto& f : die->faces) {
        h.planes.push_back({f.normal, dot(f.normal, die->verts[size_t(f.verts[0])])});
        for (size_t i = 0; i < f.verts.size(); ++i) {
            int a = f.verts[i], b = f.verts[(i + 1) % f.verts.size()];
            if (a > b) std::swap(a, b);
            if (std::find(edges.begin(), edges.end(), std::make_pair(a, b)) == edges.end()) edges.push_back({a, b});
        }
    }
    for (auto [a, b] : edges) {
        const V3 d = die->verts[size_t(b)] - die->verts[size_t(a)];
        for (float t : {0.25f, 0.5f, 0.75f}) h.points.push_back(die->verts[size_t(a)] + d * t);
        const V3 u = normalize(d);
        if (std::none_of(h.edge_dirs.begin(), h.edge_dirs.end(), [&](V3 e) { return std::fabs(dot(e, u)) > 0.999f; }))
            h.edge_dirs.push_back(u);
    }
    h.edges = std::move(edges);
    return cache.emplace(die->kind, std::move(h)).first->second;
}

Quat conj(const Quat& q) { return {q.w, -q.x, -q.y, -q.z}; }

struct PairContact {
    V3 x, n;  // contact point; normal from b toward a
    float depth;
    V3 t1, t2;
    float jn = 0, j1 = 0, j2 = 0, bounce = 0;
};

// Points of `from` inside `into`; normal is the face of `into` it is least deep behind.
void points_inside(const Body& from, const Body& into, bool flip, std::vector<PairContact>& out) {
    const Hull& hf = hull_for(from.shape);
    const Hull& hi = hull_for(into.shape);
    const Quat inv = conj(into.q);
    for (const V3& pt : hf.points) {
        const V3 x = from.p + from.q.rotate(pt);
        const V3 local = inv.rotate(x - into.p);
        float best = -1e9f;
        V3 n;
        bool inside = true;
        for (const auto& [pn, pd] : hi.planes) {
            const float d = dot(pn, local) - pd;  // < 0 inside
            if (d >= 0) {
                inside = false;
                break;
            }
            if (d > best) {
                best = d;
                n = pn;
            }
        }
        if (!inside) continue;
        V3 nw = into.q.rotate(n);  // out of `into`, toward `from`
        if (flip) nw = -nw;
        PairContact c;
        c.x = x;
        c.n = nw;
        c.depth = -best;
        out.push_back(c);
    }
}


// Separating-axis test between two convex dice: the shallowest way to push `a` out of `b`. The
// sampled points above find most contacts; this gives the true depth and one normal for the whole
// pair, and catches edges crossing edges between the samples.
struct Sat {
    float depth = -1;  // <= 0: apart
    V3 n;              // world, from b toward a
    V3 edge_point;     // world; set when the axis is edge against edge
    bool edge = false;
};

void closest_on_segments(V3 p1, V3 q1, V3 p2, V3 q2, V3& c1, V3& c2) {
    const V3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    const float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r), c = dot(d1, r), b = dot(d1, d2);
    const float denom = a * e - b * b;
    float s = denom > 1e-6f ? std::clamp((b * f - c * e) / denom, 0.f, 1.f) : 0.f;
    float t = (b * s + f) / e;
    if (t < 0) {
        t = 0;
        s = std::clamp(-c / a, 0.f, 1.f);
    } else if (t > 1) {
        t = 1;
        s = std::clamp((b - c) / a, 0.f, 1.f);
    }
    c1 = p1 + d1 * s;
    c2 = p2 + d2 * t;
}

Sat separate(const Body& a, const Body& b) {
    const Hull& ha = hull_for(a.shape);
    const Hull& hb = hull_for(b.shape);
    // Work in a's frame.
    const Quat ia = conj(a.q), rq = ia * b.q;
    const V3 rp = ia.rotate(b.p - a.p);
    const size_t na = a.shape->verts.size(), nb = b.shape->verts.size();
    constexpr size_t kMaxVerts = 32;  // the d12 has the most: 20
    if (nb > kMaxVerts) return {};
    V3 bv[kMaxVerts];
    for (size_t i = 0; i < nb; ++i) bv[i] = rp + rq.rotate(b.shape->verts[i]);
    const std::vector<V3>& av = a.shape->verts;

    float best_face = 1e9f, best_edge = 1e9f;
    V3 n_face, n_edge;
    size_t ea = 0, eb = 0;
    // Depth along `ax` (unit) and the direction to push a; false when the axis separates them.
    auto test = [&](V3 ax, float& depth, V3& n) {
        float a0 = 1e9f, a1 = -1e9f, b0 = 1e9f, b1 = -1e9f;
        for (size_t i = 0; i < na; ++i) {
            const float d = dot(av[i], ax);
            a0 = std::min(a0, d);
            a1 = std::max(a1, d);
        }
        for (size_t i = 0; i < nb; ++i) {
            const float d = dot(bv[i], ax);
            b0 = std::min(b0, d);
            b1 = std::max(b1, d);
        }
        const float up = b1 - a0, down = a1 - b0;  // push a along +ax, or along -ax
        if (up <= 0 || down <= 0) return false;
        depth = std::min(up, down);
        n = up < down ? ax : -ax;
        return true;
    };
    float d;
    V3 n;
    for (const auto& pl : ha.planes) {
        if (!test(pl.first, d, n)) return {};
        if (d < best_face) best_face = d, n_face = n;
    }
    for (const auto& pl : hb.planes) {
        if (!test(rq.rotate(pl.first), d, n)) return {};
        if (d < best_face) best_face = d, n_face = n;
    }
    for (size_t i = 0; i < ha.edge_dirs.size(); ++i)
        for (size_t j = 0; j < hb.edge_dirs.size(); ++j) {
            const V3 c = cross(ha.edge_dirs[i], rq.rotate(hb.edge_dirs[j]));
            const float l = length(c);
            if (l < 1e-3f) continue;
            if (!test(c * (1 / l), d, n)) return {};
            if (d < best_edge) best_edge = d, n_edge = n, ea = i, eb = j;
        }

    Sat out;
    if (best_edge < 0.95f * best_face - 0.005f) {
        // The edges of a and b along those directions that reach deepest into each other.
        const V3 da = ha.edge_dirs[ea], db = rq.rotate(hb.edge_dirs[eb]);
        float sa = 1e9f, sb = -1e9f;
        V3 pa, qa, pb, qb;
        for (auto [i, j] : ha.edges) {
            const V3 p = av[size_t(i)], q = av[size_t(j)];
            if (std::fabs(dot(normalize(q - p), da)) < 0.999f) continue;
            const float s = dot(p + q, n_edge);
            if (s < sa) sa = s, pa = p, qa = q;
        }
        for (auto [i, j] : hb.edges) {
            const V3 p = bv[size_t(i)], q = bv[size_t(j)];
            if (std::fabs(dot(normalize(q - p), db)) < 0.999f) continue;
            const float s = dot(p + q, n_edge);
            if (s > sb) sb = s, pb = p, qb = q;
        }
        V3 c1, c2;
        closest_on_segments(pa, qa, pb, qb, c1, c2);
        out.depth = best_edge;
        out.n = a.q.rotate(n_edge);
        out.edge = true;
        out.edge_point = a.p + a.q.rotate((c1 + c2) * 0.5f);
    } else {
        out.depth = best_face;
        out.n = a.q.rotate(n_face);
    }
    return out;
}

}  // namespace

void World::collide_dice(float dt) {
    for (Body& b : bodies) b.dice_push = V3{};
    std::vector<PairContact> cs;
    for (size_t i = 0; i < bodies.size(); ++i)
        for (size_t j = i + 1; j < bodies.size(); ++j) {
            Body &a = bodies[i], &b = bodies[j];
            if (a.asleep && b.asleep) continue;
            if (length(b.p - a.p) >= 2.f) continue;  // farther apart than two corner radii
            const Sat sat = separate(a, b);
            if (sat.depth <= 0) continue;
            cs.clear();
            points_inside(a, b, false, cs);  // a's points in b
            points_inside(b, a, true, cs);   // b's points in a
            if (sat.edge || cs.empty()) {
                PairContact c;
                c.x = sat.edge ? sat.edge_point : (a.p + b.p) * 0.5f;
                c.depth = sat.depth;
                cs.push_back(c);
            }
            if (cs.size() > 12) {  // keep the deepest
                std::partial_sort(cs.begin(), cs.begin() + 12, cs.end(),
                                  [](const PairContact& l, const PairContact& r) { return l.depth > r.depth; });
                cs.resize(12);
            }
            for (auto& c : cs) c.n = sat.n;  // one normal for the pair: the way out
            a.dice_push = a.dice_push + sat.n;
            b.dice_push = b.dice_push - sat.n;
            float hardest = 0;
            for (auto& c : cs) {
                c.t1 = normalize(cross(c.n, std::fabs(c.n.x) < 0.9f ? V3{1, 0, 0} : V3{0, 1, 0}));
                c.t2 = cross(c.n, c.t1);
                const V3 ra = c.x - a.p, rb = c.x - b.p;
                const float vn = dot((a.v + cross(a.w, ra)) - (b.v + cross(b.w, rb)), c.n);
                c.bounce = vn < -1.f ? -params.dice_restitution * vn : 0.f;
                hardest = std::max(hardest, -vn);
            }
            // A real hit wakes a resting die; a gentle nudge treats it as fixed to the floor. A die
            // that is stuck leaning on it (it has been nudged) wakes it too, to make room.
            if (hardest > 1.f || (a.leaning && !a.asleep) || (b.leaning && !b.asleep)) {
                if (a.asleep) a.asleep = false, a.still_s = 0;
                if (b.asleep) b.asleep = false, b.still_s = 0;
            }
            const float ma = a.asleep ? 0.f : 1.f, mb = b.asleep ? 0.f : 1.f;
            // The knock is the moving die's (its pitch, its rate limit): the awake one, or the faster.
            const bool a_hit = mb == 0 || (ma != 0 && length(a.v) >= length(b.v));
            Body& hitter = a_hit ? a : b;
            if (hardest > 1.5f && time_s - hitter.last_impact_s > 0.06f) {
                impacts.push_back({time_s, int(a_hit ? i : j), hardest});
                hitter.last_impact_s = time_s;
            }
            auto apply = [&](const V3& x, const V3& imp) {  // +imp on a, -imp on b
                a.v = a.v + imp * (kInvMass * ma);
                a.w = a.w + cross(x - a.p, imp) * (kInvInertia * ma);
                b.v = b.v - imp * (kInvMass * mb);
                b.w = b.w - cross(x - b.p, imp) * (kInvInertia * mb);
            };
            for (int it = 0; it < kIterations; ++it)
                for (auto& c : cs) {
                    const V3 ra = c.x - a.p, rb = c.x - b.p;
                    auto rel = [&] { return (a.v + cross(a.w, ra)) - (b.v + cross(b.w, rb)); };
                    auto mass = [&](V3 d) {
                        const V3 ca = cross(ra, d), cb = cross(rb, d);
                        return (ma + mb) * kInvMass + kInvInertia * (ma * dot(ca, ca) + mb * dot(cb, cb));
                    };
                    const float jn = std::max(c.jn + (c.bounce - dot(rel(), c.n)) / mass(c.n), 0.f);
                    apply(c.x, c.n * (jn - c.jn));
                    c.jn = jn;
                    const V3 v = rel();
                    float j1 = c.j1 - dot(v, c.t1) / mass(c.t1), j2 = c.j2 - dot(v, c.t2) / mass(c.t2);
                    const float mag = std::sqrt(j1 * j1 + j2 * j2), lim = params.friction * c.jn;
                    if (mag > lim && mag > 0) {
                        j1 *= lim / mag;
                        j2 *= lim / mag;
                    }
                    apply(c.x, c.t1 * (j1 - c.j1) + c.t2 * (j2 - c.j2));
                    c.j1 = j1;
                    c.j2 = j2;
                }
            // Separate what still overlaps (shared between the dice that can move).
            const float corr = std::max(0.f, sat.depth - 0.005f) / (ma + mb);
            a.p = a.p + sat.n * (corr * ma);
            b.p = b.p - sat.n * (corr * mb);
        }
    (void)dt;
}

void World::step(float dt) {
    for (size_t i = 0; i < bodies.size(); ++i) step_body(bodies[i], int(i), dt);
    collide_dice(dt);
    // Pushing dice apart can move one into the floor or a wall: out again before the pose is used.
    for (Body& b : bodies)
        if (!b.asleep) keep_in_box(b);
    time_s += dt;
}

bool World::settled() const {
    for (const Body& b : bodies)
        if (!b.asleep) return false;
    return true;
}

Pose Track::at(float t, size_t body) const {
    if (frames.empty()) return {};
    const float f = std::clamp(t / frame_s, 0.f, float(frames.size() - 1));
    const size_t i = std::min(size_t(f), frames.size() - 1), j = std::min(i + 1, frames.size() - 1);
    const float u = f - float(i);
    const Pose &a = frames[i][body], &b = frames[j][body];
    return {a.p + (b.p - a.p) * u, slerp(a.q, b.q, u)};
}

Track simulate(World world, float frame_s, float max_s) {
    Track track;
    track.frame_s = frame_s;
    const int sub = std::max(1, int(std::lround(frame_s * 240.f)));
    const float dt = frame_s / float(sub);
    auto record = [&] {
        std::vector<Pose> poses;
        for (const Body& b : world.bodies) poses.push_back({b.p, b.q});
        track.frames.push_back(std::move(poses));
    };
    world.impacts.clear();
    record();
    while (!world.settled() && world.time_s < max_s) {
        for (int s = 0; s < sub; ++s) world.step(dt);
        record();
    }
    track.impacts = world.impacts;
    return track;
}

int value_up(const Polyhedron& die, const Quat& q) {
    if (die.corner_numbers) {
        size_t best = 0;
        for (size_t i = 1; i < die.verts.size(); ++i)
            if (q.rotate(die.verts[i]).z > q.rotate(die.verts[best]).z) best = i;
        return die.vertex_value[best];
    }
    size_t best = 0;
    for (size_t i = 1; i < die.faces.size(); ++i)
        if (q.rotate(die.faces[i].normal).z > q.rotate(die.faces[best].normal).z) best = i;
    return die.faces[best].value;
}

Quat symmetry(const Polyhedron& die, int from_value, int to_value) {
    // Anchor: the face's normal (or the d4 corner's direction), plus one more corner of the solid.
    V3 from_dir, to_dir;
    std::vector<V3> from_seconds;  // candidates for where `to`'s second anchor may go
    V3 to_second;
    if (die.corner_numbers) {
        const int a = std::max(0, die.vertex_with(from_value)), b = std::max(0, die.vertex_with(to_value));
        from_dir = die.verts[size_t(a)];
        to_dir = die.verts[size_t(b)];
        to_second = die.verts[size_t(b == 0 ? 1 : 0)];
        for (size_t i = 0; i < die.verts.size(); ++i)
            if (int(i) != a) from_seconds.push_back(die.verts[i]);
    } else {
        const auto& fa = die.faces[size_t(std::max(0, die.face_with(from_value)))];
        const auto& fb = die.faces[size_t(std::max(0, die.face_with(to_value)))];
        from_dir = fa.normal;
        to_dir = fb.normal;
        to_second = die.verts[size_t(fb.verts[0])] - fb.center;
        for (int v : fa.verts) from_seconds.push_back(die.verts[size_t(v)] - fa.center);
    }
    V3 f[3], g[3];
    frame(to_dir, to_second, f);
    for (const V3& s : from_seconds) {
        frame(from_dir, s, g);
        const Quat r = between(f, g);
        if (maps_onto_itself(die, r)) return r;
    }
    return Quat{};  // not reachable for the dice we build; keeps the physics' own result
}

void land_on(Track& track, size_t body, const Polyhedron& die, int value) {
    if (track.frames.empty()) return;
    const int landed = value_up(die, track.frames.back()[body].q);
    const Quat r = symmetry(die, landed, value);
    for (auto& f : track.frames) f[body].q = (f[body].q * r).normalized();
}

}  // namespace d3
