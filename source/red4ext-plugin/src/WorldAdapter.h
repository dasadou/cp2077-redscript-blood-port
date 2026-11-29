#pragma once

#include "bloodsim/BloodSim.h"

namespace cp2077_blood {

// POD config for the flat fallback world. Systems take it by context pointer.
struct FlatWorld {
    float    groundZ = 0.0f;
    uint32_t surfaceId = 1;
};

bloodsim::Hit flat_raycast(bloodsim::Vec3 origin, bloodsim::Vec3 dir,
                           float maxDistance, void* context);

} // namespace cp2077_blood
