#pragma once

#include "bloodsim/BloodSim.h"

namespace cp2077_blood {

// Game collision system adapter. Pure function: no state, no virtuals.
bloodsim::Hit game_raycast(bloodsim::Vec3 origin, bloodsim::Vec3 dir,
                           float maxDistance, void* context);

} // namespace cp2077_blood
