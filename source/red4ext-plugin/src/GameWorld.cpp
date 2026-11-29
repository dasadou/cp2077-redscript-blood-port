#include "GameWorld.h"
#include "GameApi.h"

#include <RED4ext/Scripting/Natives/Generated/Vector4.hpp>
#include <RED4ext/Scripting/Natives/physicsTraceResult.hpp>

#include <cmath>
#include <iterator>

namespace cp2077_blood {
namespace {

bool Finite(float v) {
    return std::isfinite(v);
}

bloodsim::Vec3 ToVec3(const RED4ext::Vector3& v) {
    return {v.X, v.Y, v.Z};
}

// GoreRunner probes these groups in his Lua; the game answers with the same
// groups for the spatial queries system. We keep the nearest hit.
const char* const kGroups[] = {"Static", "Terrain", "World"};

} // namespace

namespace {

bloodsim::Hit game_raycast_impl(bloodsim::Vec3 origin, bloodsim::Vec3 dir,
                                float maxDistance) {
    bloodsim::Hit best{};
    if (maxDistance <= 0.0f || !Finite(bloodsim::length(dir))) {
        return best;
    }

    const bloodsim::Vec3 end = origin + dir * maxDistance;
    RED4ext::Vector4 from{origin.x, origin.y, origin.z, 1.0f};
    RED4ext::Vector4 to{end.x, end.y, end.z, 1.0f};

    for (uint32_t g = 0; g < std::size(kGroups); ++g) {
        RED4ext::CName group(kGroups[g]);
        RED4ext::physics::TraceResult trace{};
        bool staticOnly  = false;
        bool dynamicOnly = false;
        bool hit         = false;

        RED4ext::StackArgs_t args;
        args.emplace_back(nullptr, &from);
        args.emplace_back(nullptr, &to);
        args.emplace_back(nullptr, &group);
        args.emplace_back(nullptr, &trace); // out
        args.emplace_back(nullptr, &staticOnly);
        args.emplace_back(nullptr, &dynamicOnly);

        if (!CallSystem("gameSpatialQueriesSystem", "SyncRaycastByCollisionGroup", &hit, args)
            || !hit || !Finite(trace.distance) || trace.distance < 0.0f
            || trace.distance > maxDistance) {
            continue;
        }

        const bloodsim::Vec3 n = ToVec3(trace.normal);
        if (bloodsim::length(n) < 1e-4f) {
            continue;
        }

        if (!best.hit || trace.distance < best.distance) {
            best.hit       = true;
            best.distance  = trace.distance;
            best.point     = ToVec3(trace.position);
            best.normal    = bloodsim::normalize(n);
            best.surfaceId = g + 1; // 1 = Static, 2 = Terrain, 3 = World
            best.proxyId       = trace.proxyID;
            best.actorIndex    = trace.actorIndex;
            best.shapeIndex    = trace.shapeIndex;
            best.proxyType     = static_cast<uint8_t>(trace.proxyType);
            best.simulationType = static_cast<uint8_t>(trace.simulationType);
            best.traceFlags    = trace.flags;
        }
    }
    return best;
}

} // namespace

bloodsim::Hit game_raycast(bloodsim::Vec3 origin, bloodsim::Vec3 dir,
                           float maxDistance, void*) {
    // During game shutdown the spatial queries system can be torn down before
    // our Running-exit callback runs. A fault there must not kill the process.
    __try {
        return game_raycast_impl(origin, dir, maxDistance);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return bloodsim::Hit{};
    }
}

} // namespace cp2077_blood
