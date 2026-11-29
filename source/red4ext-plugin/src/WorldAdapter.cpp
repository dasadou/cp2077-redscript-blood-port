#include "WorldAdapter.h"

namespace cp2077_blood {

bloodsim::Hit flat_raycast(bloodsim::Vec3 origin, bloodsim::Vec3 dir,
                           float maxDistance, void* context) {
    bloodsim::Hit hit{};
    const auto* world = static_cast<const FlatWorld*>(context);
    if (!world || dir.z >= -1e-6f) {
        return hit;
    }
    const float t = (world->groundZ - origin.z) / dir.z;
    if (t < 0.0f || t > maxDistance) {
        return hit;
    }
    hit.hit       = true;
    hit.distance  = t;
    hit.point     = origin + dir * t;
    hit.normal    = {0.0f, 0.0f, 1.0f};
    hit.surfaceId = world->surfaceId;
    return hit;
}

} // namespace cp2077_blood
