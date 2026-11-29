#pragma once

#include "PhysXTypes.h"

namespace cp2077_blood {

// Diagnostic overlay: asks the installed Debug Draw plugin for the engine's own
// collision wireframes around a point and draws them. Free functions only.
bool collision_debug_available();
void draw_collision_edges(const physxext::Vec3& center, float radius, float seconds);

} // namespace cp2077_blood
