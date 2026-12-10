// Dice as real polyhedra: vertices, faces (found as a convex hull), the number on each face (or
// corner, for the d4), and which way each number reads.
#pragma once

#include "math3d.h"

#include <string>
#include <vector>

namespace d3 {

enum class Kind { D4, D6, D8, D10, D12, D20, D100 };

struct Face {
    std::vector<int> verts;  // counter-clockwise seen from outside
    V3 normal;               // outward, unit length
    V3 center;               // centroid
    V3 up;                   // reading direction of the number, unit, in the face plane
    float inradius = 0;      // distance from centroid to the nearest edge
    int value = 0;           // what the face is worth (d10: 0-9, d%: 0, 10 ... 90)
    std::string label;       // what is printed ("0", "00", "20" ...)
    int opposite = -1;       // index of the parallel (or most opposite) face
};

struct Polyhedron {
    Kind kind = Kind::D20;
    std::vector<V3> verts;  // scaled so the farthest vertex is at radius 1
    std::vector<Face> faces;
    // d4 only: the number is printed at each corner (on all three faces meeting there) and the
    // result is read from the corner pointing up.
    bool corner_numbers = false;
    std::vector<int> vertex_value;
    std::vector<std::string> vertex_label;
    float rest_tilt_deg = 12;  // resting view tilt that keeps the result face the most visible
    int min_value = 1, max_value = 20, value_step = 1;

    int face_with(int value) const;
    int vertex_with(int value) const;
};

// Built with the usual numbering conventions:
//   d4  corners 1-4                       d6  opposite faces sum to 7, 1-2-3 counter-clockwise
//   d8  opposite faces sum to 9           d10 0-9, opposite sum 9, evens on one half, odds on the other
//   d12 opposite faces sum to 13          d20 opposite faces sum to 21, 2/8/14 around the 20
//   d%  a d10 printed 00, 10 ... 90
// and, where there is a choice, the arrangement whose corner sums are most even.
Polyhedron make_die(Kind kind);

}  // namespace d3
