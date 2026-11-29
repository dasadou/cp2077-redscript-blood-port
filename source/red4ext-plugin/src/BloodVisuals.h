#pragma once

#include "bloodsim/BloodSim.h"
#include "PhysXTypes.h"

#include <cstdint>
#include <vector>

namespace cp2077_blood {

// Procedural debug rendering of live droplets through the installed Debug Draw
// plugin. Free function, no state, no OOP. Development aid only.
void draw_droplets(const bloodsim::SimState* sim, int maxDroplets);
void draw_points(const std::vector<physxext::Vec3>& positions, float radius, int maxPoints,
                bool overlay = false);
void draw_triangles(const std::vector<physxext::Vec3>& corners,
                    uint8_t r, uint8_t g, uint8_t b, uint8_t a, bool overlay = true);
void draw_boxes(const std::vector<physxext::Vec3>& positions, float halfExtent,
                int maxPoints, const std::vector<uint8_t>* bounceLevels = nullptr,
                bool gpuTint = false);

} // namespace cp2077_blood
