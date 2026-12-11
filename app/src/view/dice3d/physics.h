// Dice physics for the 3D look: rigid dice thrown into a box (floor, four walls, a ceiling) and
// left to bounce, tumble and settle on a face.
//
// World: x right, y away from the viewer (up the screen), z up off the floor; units are die radii
// (a die's farthest corner is 1 from its centre). A small impulse solver: each die's corners
// against the box planes, and dice against each other (a separating-axis test gives the depth and
// the one normal for the pair; contacts are the corners and edge points of each die inside the
// other, or the closest points of two crossing edges), with restitution and Coulomb friction.
//
// The result never comes from the physics. A throw is simulated ahead of time; the face it lands on
// is then swapped for the rolled one with a symmetry of the die (a rotation that maps the solid onto
// itself), applied to the whole recorded path. The die moves exactly the same way and lands on the
// face the entropy pool chose.
#pragma once

#include "math3d.h"
#include "polyhedron.h"

#include <cstdint>
#include <vector>

namespace d3 {

struct Body {
    const Polyhedron* shape = nullptr;
    V3 p, v, w;  // position, velocity, angular velocity (world)
    Quat q;      // body to world
    bool asleep = false;
    float still_s = 0;   // how long it has been nearly still
    int nudges = 0;      // pushes given to get it off an edge
    bool leaning = false;  // nudged and not yet flat: dice it touches wake to make room
    float last_impact_s = -1;
    V3 dice_push;  // sum of contact normals from other dice in the last step (pointing at this die)
};

struct Impact {
    float t;      // seconds since the throw
    int body;
    float speed;  // closing speed, world units / s
};

struct Box {
    float half_w = 6, half_d = 3, ceiling = 6;
};

struct PhysicsParams {
    // Defaults tuned on the device in the lab.
    float gravity = 50;         // units / s^2
    float restitution = 0.45f;  // bounce off the floor and walls
    float friction = 0.4f;      // Coulomb, against the floor, walls and other dice
    float dice_restitution = 0.5f;
    float spin_damping = 0.6f;  // per second, while touching the floor (rolling resistance)
    float air_damping = 0.05f;  // per second
};

class World {
public:
    Box box;
    PhysicsParams params;
    std::vector<Body> bodies;
    V3 tray_accel;  // extra acceleration on every die (device tilt / shake), world units / s^2
    float time_s = 0;
    std::vector<Impact> impacts;  // appended by step()

    void step(float dt);  // one fixed sub-step (about 1/240 s)
    bool settled() const;

private:
    void step_body(Body& b, int index, float dt);
    void collide_dice(float dt);
    void keep_in_box(Body& b) const;  // push it back out of any box plane it sank into
};

struct Pose {
    V3 p;
    Quat q;
};

// A throw simulated to rest: poses for every die each `frame_s`, and the impacts along the way.
struct Track {
    float frame_s = 1.f / 60.f;
    std::vector<std::vector<Pose>> frames;  // [frame][body]
    std::vector<Impact> impacts;
    float duration() const { return frames.empty() ? 0.f : float(frames.size() - 1) * frame_s; }
    // Interpolated pose of `body` at time t (clamped to the track).
    Pose at(float t, size_t body) const;
};

// Steps a copy of `world` until every die has settled (or `max_s` passes).
Track simulate(World world, float frame_s = 1.f / 60.f, float max_s = 6.f);

// The value a die shows when lying at orientation q: the face pointing up (+z), or for a d4 the
// corner pointing up.
int value_up(const Polyhedron& die, const Quat& q);

// A rotation R of the die onto itself (body space) that takes the part showing `from` (face, or
// d4 corner) to where `to` is. A die at orientation q*R then shows `to` wherever q showed `from`.
Quat symmetry(const Polyhedron& die, int from_value, int to_value);

// Re-labels a simulated throw so that die `body` lands showing `value`.
void land_on(Track& track, size_t body, const Polyhedron& die, int value);

}  // namespace d3
