#pragma once

#include "bloodsim/BloodSim.h"

#include <cstddef>
#include <vector>

namespace cp2077_blood {

// Turns simulation landing events into vanilla blood decals.
// mode 0 = none, 1 = one decal per burst at the landing nearest the centroid,
// 2 = up to 16 decals per frame.
std::size_t SpawnLandingEffects(const std::vector<bloodsim::Landing>& landings,
                                const char* floorPath, const char* wallPath,
                                const char* ceilingPath, int mode,
                                bool& spawnedThisBurst);


} // namespace cp2077_blood
