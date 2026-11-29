#include "LandingEffects.h"
#include "Effects.h"

#include <cmath>

namespace cp2077_blood {
namespace {

constexpr std::size_t kMaxLandingDecalsPerFrame = 16;

const char* ChoosePath(const bloodsim::Vec3& normal,
                       const char* floorPath, const char* wallPath,
                       const char* ceilingPath) {
    if (normal.z < -0.5f) {
        return ceilingPath;
    }
    if (normal.z < 0.5f) {
        return wallPath;
    }
    return floorPath;
}

float Dist2(const bloodsim::Vec3& a, const bloodsim::Vec3& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

} // namespace

std::size_t SpawnLandingEffects(const std::vector<bloodsim::Landing>& landings,
                                const char* floorPath, const char* wallPath,
                                const char* ceilingPath, int mode,
                                bool& spawnedThisBurst) {
    if (mode == 0 || landings.empty()) {
        return 0;
    }

    std::size_t spawned = 0;
    if (mode == 1) {
        if (spawnedThisBurst) {
            return 0;
        }
        bloodsim::Vec3 sum{};
        for (const auto& landing : landings) {
            sum = sum + landing.position;
        }
        const bloodsim::Vec3 centroid = sum * (1.0f / static_cast<float>(landings.size()));
        // The centroid can be in mid-air when droplets hit different surfaces.
        // Pick an actual landing nearest to it instead.
        const bloodsim::Landing* chosen = &landings.front();
        float best = Dist2(centroid, chosen->position);
        for (const auto& landing : landings) {
            const float d = Dist2(centroid, landing.position);
            if (d < best) {
                best = d;
                chosen = &landing;
            }
        }
        const char* path = ChoosePath(chosen->normal, floorPath, wallPath, ceilingPath);
        if (SpawnBloodDecal(path, chosen->position, chosen->normal)) {
            spawnedThisBurst = true;
            spawned = 1;
        }
    } else if (mode == 2) {
        for (const auto& landing : landings) {
            if (spawned >= kMaxLandingDecalsPerFrame) {
                break;
            }
            const char* path = ChoosePath(landing.normal, floorPath, wallPath, ceilingPath);
            if (SpawnBloodDecal(path, landing.position, landing.normal)) {
                ++spawned;
            }
        }
    }
    return spawned;
}

} // namespace cp2077_blood
